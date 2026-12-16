#include <utils/Loader.h>
#include <system/FileSystem.h>
#include <geometry/Object.h>
#include <utils/ObjectGenerator.h>
#include <render/Texture.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <stb_image.h>

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <assimp/texture.h>
#include <assimp/material.h>

#include <array>
#include <string>
#include <sstream>
#include <system/Log.h>

using namespace omega::utils;
using namespace omega::render;
using namespace omega::geometry;
using namespace std;

namespace {

// Directory (with trailing '/') of the model being imported, so material
// texture paths can be resolved against it. Set by the loadModel* entry
// points; processNode/processMesh run synchronously inside them.
thread_local std::string g_modelDir;

std::string directoryOf(const std::string &path) {
  const auto slash = path.find_last_of('/');
  return slash == std::string::npos ? std::string{} : path.substr(0, slash + 1);
}

// Model formats (glTF, FBX, ...) store texture paths relative to the model
// file, e.g. `Textures/colormap.png` inside `:/models/animals/`. Prefer that
// location; fall back to the raw path so absolute or cwd-relative references
// keep working. Lookups are cached because every mesh of a model usually
// points at the same texture.
std::string resolveTexturePath(const std::string &texPath) {
  if (g_modelDir.empty() || texPath.empty() || texPath.front() == '/' ||
      texPath.front() == '*' /* embedded texture */ || texPath.starts_with(":/"))
    return texPath;

  const std::string candidate = g_modelDir + texPath;
  static std::map<std::string, bool> exists;
  auto it = exists.find(candidate);
  if (it == exists.end())
    it = exists.emplace(candidate, omega::fs::instance()->data(candidate).size() > 0).first;
  return it->second ? candidate : texPath;
}

}  // namespace

auto Loader::loadModel(std::string path) -> ObjectNodePtr {
  g_modelDir = directoryOf(path);
  auto bytes = fs::instance()->data(path);
  auto ext = fs::instance()->extension(path);
  auto tree = std::make_shared<ObjectNode>();

  if (bytes.size()==0) {
	OMEGA_LOG_ERROR("loader", "Error loading file => {}", path);
	return nullptr;
  }

  Assimp::Importer importer;
  const aiScene *scene = importer.ReadFileFromMemory(
	  bytes.data(), bytes.size(),
	  aiProcess_Triangulate | aiProcess_GenSmoothNormals |
		  aiProcess_CalcTangentSpace, ext.c_str());
// check for errors
  if (!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE ||
	  !scene->mRootNode)  // if is Not Zero
  {
	OMEGA_LOG_ERROR("loader", "ASSIMP error: {}", importer.GetErrorString());
	return nullptr;
  }

// process ASSIMP's root node recursively
  tree = processNode(scene->mRootNode, scene);

  return tree;
}

auto Loader::loadModelPreTransformed(std::string path) -> ObjectNodePtr {
  g_modelDir = directoryOf(path);
  auto bytes = fs::instance()->data(path);
  auto ext = fs::instance()->extension(path);

  if (bytes.size() == 0) {
	OMEGA_LOG_ERROR("loader", "Error loading file => {}", path);
	return nullptr;
  }

  Assimp::Importer importer;
  // aiProcess_PreTransformVertices bakes each node's cumulative transform
  // into its vertex positions and promotes every mesh to the (single) root
  // node. Combined with Triangulate + normal/tangent generation this gives
  // us a flat, render-ready tree suitable for the NPC system.
  const aiScene *scene = importer.ReadFileFromMemory(
	  bytes.data(), bytes.size(),
	  aiProcess_Triangulate | aiProcess_GenSmoothNormals |
		  aiProcess_CalcTangentSpace | aiProcess_PreTransformVertices,
	  ext.c_str());

  if (!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE ||
	  !scene->mRootNode) {
	OMEGA_LOG_ERROR("loader", "ASSIMP error (pre-xform): {}",
					importer.GetErrorString());
	return nullptr;
  }

  return processNode(scene->mRootNode, scene);
}

namespace {

glm::mat4 toGlm(const aiMatrix4x4 &t) {
  // Assimp is row-major; glm's constructor takes columns (see processNode).
  return glm::mat4(t.a1, t.b1, t.c1, t.d1, t.a2, t.b2, t.c2, t.d2,
                   t.a3, t.b3, t.c3, t.d3, t.a4, t.b4, t.c4, t.d4);
}

glm::vec3 toGlm(const aiVector3D &v) { return {v.x, v.y, v.z}; }

// Every node's transform relative to the model's root, by name (bones refer
// to their nodes by name) and by node (for the meshes a node holds). A mesh
// node can share its name with a bone ("Head" the mesh, "Head" the bone);
// by name, the node without meshes wins.
void collectGlobals(const aiNode *node, const glm::mat4 &parent,
                    std::map<std::string, glm::mat4> &byName,
                    std::map<const aiNode *, glm::mat4> &byNode,
                    std::set<std::string> &fromMeshNode) {
  const glm::mat4 global = parent * toGlm(node->mTransformation);
  const std::string name = node->mName.C_Str();
  const bool holdsMeshes = node->mNumMeshes > 0;
  if (!byName.contains(name) || (fromMeshNode.contains(name) && !holdsMeshes)) {
    byName[name] = global;
    if (holdsMeshes) fromMeshNode.insert(name); else fromMeshNode.erase(name);
  }
  byNode[node] = global;
  for (unsigned int i = 0; i < node->mNumChildren; ++i)
    collectGlobals(node->mChildren[i], global, byName, byNode, fromMeshNode);
}

// The node called `name`, preferring one without meshes (see above).
const aiNode *findBoneNode(const aiNode *node, const std::string &name) {
  const aiNode *meshNode = nullptr;
  std::vector<const aiNode *> pending{node};
  while (!pending.empty()) {
    const aiNode *n = pending.back();
    pending.pop_back();
    if (name == n->mName.C_Str()) {
      if (n->mNumMeshes == 0) return n;
      if (!meshNode) meshNode = n;
    }
    for (unsigned int i = 0; i < n->mNumChildren; ++i)
      pending.push_back(n->mChildren[i]);
  }
  return meshNode;
}

// Each bone's rest (bind) pose, relative to the model's root: the inverse
// of its offset matrix.
std::map<std::string, glm::mat4> bindPoses(const aiScene *scene) {
  std::map<std::string, glm::mat4> binds;
  for (unsigned int m = 0; m < scene->mNumMeshes; ++m) {
    const aiMesh *mesh = scene->mMeshes[m];
    for (unsigned int b = 0; b < mesh->mNumBones; ++b)
      binds.try_emplace(mesh->mBones[b]->mName.C_Str(),
                        glm::inverse(toGlm(mesh->mBones[b]->mOffsetMatrix)));
  }
  return binds;
}

// Puts the bones below `node` back in their rest pose (moved by any
// nudge), carried along rigidly by `node` itself.
void restBelow(const aiNode *node, const glm::mat4 &carry,
               const std::map<std::string, glm::mat4> &binds,
               const std::map<std::string, glm::vec3> &nudges,
               std::map<std::string, glm::mat4> &globals) {
  for (unsigned int i = 0; i < node->mNumChildren; ++i) {
    const aiNode *child = node->mChildren[i];
    const std::string name = child->mName.C_Str();
    if (auto it = binds.find(name); it != binds.end()) {
      glm::mat4 rest = it->second;
      if (auto nudge = nudges.find(name); nudge != nudges.end())
        rest = glm::translate(glm::mat4(1.0f), nudge->second) * rest;
      globals[name] = carry * rest;
    }
    restBelow(child, carry, binds, nudges, globals);
  }
}

// The per-vertex skinning matrix of a mesh in the skeleton's current pose
// (linear blend skinning); a vertex no bone weighs follows the mesh's node.
std::vector<glm::mat4> skinMatrices(const aiMesh *mesh,
                                    const glm::mat4 &meshGlobal,
                                    const std::map<std::string, glm::mat4> &globals) {
  // Offset matrices normally map the rest pose of the model's root space
  // into each bone's space. Some exporters instead leave the mesh's own
  // node transform in them (a weapon parented away from its rig, say),
  // which puts the mesh that far off. Tell the two apart by which one puts
  // each bone's vertices nearer the bone.
  bool dropNodeTransform = false;
  if (mesh->mNumBones > 0 && meshGlobal != glm::mat4(1.0f)) {
    const glm::mat4 undo = glm::inverse(meshGlobal);
    double asIs = 0.0, undone = 0.0;
    for (unsigned int b = 0; b < mesh->mNumBones; ++b) {
      const aiBone *bone = mesh->mBones[b];
      const glm::mat4 offset = toGlm(bone->mOffsetMatrix);
      for (unsigned int k = 0; k < bone->mNumWeights; k += 7) {  // a sample
        const aiVertexWeight &w = bone->mWeights[k];
        if (w.mVertexId >= mesh->mNumVertices) continue;
        const glm::vec4 v(toGlm(mesh->mVertices[w.mVertexId]), 1.0f);
        asIs += w.mWeight * glm::length(glm::vec3(offset * v));
        undone += w.mWeight * glm::length(glm::vec3(offset * undo * v));
      }
    }
    dropNodeTransform = undone < 0.5 * asIs;
    if (dropNodeTransform)
      OMEGA_LOG_INFO("loader", "Mesh '{}': skin binding includes its node "
                     "transform; compensating", mesh->mName.C_Str());
  }

  std::vector<glm::mat4> blend(mesh->mNumVertices, glm::mat4(0.0f));
  std::vector<float> weight(mesh->mNumVertices, 0.0f);
  for (unsigned int b = 0; b < mesh->mNumBones; ++b) {
    const aiBone *bone = mesh->mBones[b];
    const auto it = globals.find(bone->mName.C_Str());
    if (it == globals.end()) continue;
    glm::mat4 skin = it->second * toGlm(bone->mOffsetMatrix);
    if (dropNodeTransform) skin = skin * glm::inverse(meshGlobal);
    for (unsigned int k = 0; k < bone->mNumWeights; ++k) {
      const aiVertexWeight &w = bone->mWeights[k];
      if (w.mVertexId >= mesh->mNumVertices) continue;
      blend[w.mVertexId] += skin * w.mWeight;
      weight[w.mVertexId] += w.mWeight;
    }
  }
  for (unsigned int i = 0; i < mesh->mNumVertices; ++i)
    blend[i] = weight[i] > 1e-4f ? blend[i] * (1.0f / weight[i]) : meshGlobal;
  return blend;
}

glm::vec3 transformPoint(const glm::mat4 &m, const glm::vec3 &p) {
  return glm::vec3(m * glm::vec4(p, 1.0f));
}

glm::vec3 transformDirection(const glm::mat3 &m, const glm::vec3 &d) {
  const glm::vec3 r = m * d;
  const float len = glm::length(r);
  return len > 1e-8f ? r / len : r;
}

// Moves a mesh's vertices into the pose (in the model's root space, so
// every mesh can share one node).
void poseMesh(aiMesh *mesh, const std::vector<glm::mat4> &skin) {
  auto store = [](aiVector3D &dst, const glm::vec3 &v) {
    dst = aiVector3D(v.x, v.y, v.z);
  };
  for (unsigned int i = 0; i < mesh->mNumVertices; ++i) {
    const glm::mat4 &m = skin[i];
    store(mesh->mVertices[i], transformPoint(m, toGlm(mesh->mVertices[i])));
    if (mesh->mNormals) {
      const glm::mat3 n = glm::transpose(glm::inverse(glm::mat3(m)));
      store(mesh->mNormals[i], transformDirection(n, toGlm(mesh->mNormals[i])));
    }
    if (mesh->mTangents)
      store(mesh->mTangents[i],
            transformDirection(glm::mat3(m), toGlm(mesh->mTangents[i])));
    if (mesh->mBitangents)
      store(mesh->mBitangents[i],
            transformDirection(glm::mat3(m), toGlm(mesh->mBitangents[i])));
  }
}

// Builds a MeshShell from `mesh` while it is still in its rest pose.
// Triangles crossing the plane are clipped to it, so the edge is clean.
std::shared_ptr<Object> buildShell(const aiMesh *mesh,
                                   const std::vector<glm::mat4> &skin,
                                   const MeshShell &spec) {
  if (!mesh->mNormals) return nullptr;

  // A point of the shell's source surface: rest position and normal, and
  // the skinning matrix that poses it.
  struct Sample {
    glm::vec3 position, normal;
    glm::mat4 skin;
  };
  std::vector<Sample> samples;
  std::vector<float> distance;  // to the plane, + = kept
  std::map<unsigned int, unsigned int> fromVertex;
  std::map<std::pair<unsigned int, unsigned int>, unsigned int> fromEdge;

  auto vertexSample = [&](unsigned int i) {
    if (auto it = fromVertex.find(i); it != fromVertex.end()) return it->second;
    const glm::vec3 p = toGlm(mesh->mVertices[i]);
    samples.push_back({p, glm::normalize(toGlm(mesh->mNormals[i])), skin[i]});
    distance.push_back(glm::dot(glm::vec3(spec.plane), p) + spec.plane.w);
    return fromVertex[i] = static_cast<unsigned int>(samples.size() - 1);
  };
  // Where the plane crosses the edge between two mesh vertices; shared by
  // the two triangles on that edge so the clipped surface stays closed.
  auto edgeSample = [&](unsigned int a, unsigned int b) {
    const auto key = std::make_pair(std::min(a, b), std::max(a, b));
    if (auto it = fromEdge.find(key); it != fromEdge.end()) return it->second;
    const Sample sa = samples[vertexSample(key.first)];
    const Sample sb = samples[vertexSample(key.second)];
    const float da = distance[fromVertex[key.first]];
    const float db = distance[fromVertex[key.second]];
    const float t = da / (da - db);
    samples.push_back({glm::mix(sa.position, sb.position, t),
                       glm::normalize(glm::mix(sa.normal, sb.normal, t)),
                       sa.skin * (1.0f - t) + sb.skin * t});
    distance.push_back(0.0f);
    return fromEdge[key] = static_cast<unsigned int>(samples.size() - 1);
  };

  // The kept surface, as triangles of samples (winding kept).
  std::vector<std::array<unsigned int, 3>> triangles;
  for (unsigned int f = 0; f < mesh->mNumFaces; ++f) {
    const aiFace &face = mesh->mFaces[f];
    if (face.mNumIndices != 3) continue;
    const unsigned int *t = face.mIndices;
    bool in[3];
    int kept = 0;
    for (int k = 0; k < 3; ++k) {
      in[k] = distance[vertexSample(t[k])] > 0.0f;
      kept += in[k];
    }
    if (kept == 0) continue;
    // Walk the triangle's edges, keeping inside corners and crossings.
    std::vector<unsigned int> polygon;
    for (int k = 0; k < 3; ++k) {
      const int n = (k + 1) % 3;
      if (in[k]) polygon.push_back(vertexSample(t[k]));
      if (in[k] != in[n]) polygon.push_back(edgeSample(t[k], t[n]));
    }
    for (size_t k = 1; k + 1 < polygon.size(); ++k)
      triangles.push_back({polygon[0], polygon[k], polygon[k + 1]});
  }
  if (triangles.empty()) return nullptr;

  std::vector<Vertex> vertices;
  std::vector<unsigned int> indices;
  std::map<unsigned int, unsigned int> outer, inner;  // sample -> vertex
  auto add = [&](unsigned int s, bool out) {
    auto &table = out ? outer : inner;
    if (auto it = table.find(s); it != table.end()) return it->second;
    const Sample &sample = samples[s];
    const glm::vec3 rest =
        sample.position + (out ? spec.thickness : 0.0f) * sample.normal;
    Vertex v{};
    v.position = transformPoint(sample.skin, rest);
    v.normal = transformDirection(
        glm::transpose(glm::inverse(glm::mat3(sample.skin))), sample.normal);
    v.uv = glm::vec2(0.5f);
    vertices.push_back(v);
    return table[s] = static_cast<unsigned int>(vertices.size() - 1);
  };

  // The surface pushed out; count edges to find the rim.
  std::map<std::pair<unsigned int, unsigned int>, int> edgeUse;
  for (const auto &tri : triangles) {
    for (int k = 0; k < 3; ++k) {
      indices.push_back(add(tri[k], true));
      const unsigned int a = tri[k], b = tri[(k + 1) % 3];
      edgeUse[{std::min(a, b), std::max(a, b)}]++;
    }
  }

  glm::vec3 centre(0.0f);
  for (const auto &v : vertices) centre += v.position;
  centre /= static_cast<float>(vertices.size());

  // Close the rim with a band from the shell down to the source surface,
  // facing away from the shell (back faces are culled).
  for (const auto &tri : triangles) {
    for (int k = 0; k < 3; ++k) {
      const unsigned int a = tri[k], b = tri[(k + 1) % 3];
      if (edgeUse[{std::min(a, b), std::max(a, b)}] != 1) continue;
      const unsigned int oa = add(a, true), ob = add(b, true);
      const unsigned int ia = add(a, false), ib = add(b, false);
      const glm::vec3 pa = vertices[oa].position, pb = vertices[ob].position,
                      qa = vertices[ia].position;
      glm::vec3 n = glm::cross(pb - pa, qa - pa);
      const bool flip = glm::dot(n, 0.5f * (pa + pb) - centre) < 0.0f;
      if (glm::length(n) > 1e-8f) n = glm::normalize(flip ? -n : n);
      for (unsigned int i : flip ? std::initializer_list<unsigned int>{oa, ib, ob, oa, ia, ib}
                                 : std::initializer_list<unsigned int>{oa, ob, ib, oa, ib, ia})
        indices.push_back(i);
      // The band's lower corners carry its normal, for flat-ish shading.
      for (unsigned int i : {ia, ib}) vertices[i].normal = n;
    }
  }

  auto object = omega::utils::ObjectGenerator::mesh(
      {.vertices = vertices, .indices = indices, .name = spec.name});
  if (object) {
    object->setTextures({omega::render::Texture::defaultWhite()});
    omega::render::Material m;
    m.color = glm::vec4(spec.color, 1.0f);
    m.diffuse = spec.color;
    object->setMaterial(m);
  }
  return object;
}

}  // namespace

auto Loader::loadModelPosed(std::string path, const PosedModelOptions &options)
    -> ObjectNodePtr {
  g_modelDir = directoryOf(path);
  auto bytes = fs::instance()->data(path);
  auto ext = fs::instance()->extension(path);

  if (bytes.size() == 0) {
	OMEGA_LOG_ERROR("loader", "Error loading file => {}", path);
	return nullptr;
  }

  Assimp::Importer importer;
  if (!importer.ReadFileFromMemory(bytes.data(), bytes.size(),
                                   aiProcess_Triangulate |
                                       aiProcess_GenSmoothNormals |
                                       aiProcess_CalcTangentSpace,
                                   ext.c_str())) {
	OMEGA_LOG_ERROR("loader", "ASSIMP error (posed): {}",
					importer.GetErrorString());
	return nullptr;
  }
  // Take ownership: the vertices are rewritten in place below.
  std::unique_ptr<aiScene> scene(importer.GetOrphanedScene());
  if (!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE || !scene->mRootNode) {
	OMEGA_LOG_ERROR("loader", "ASSIMP error (posed): incomplete scene {}", path);
	return nullptr;
  }

  std::map<std::string, glm::mat4> globals;
  std::map<const aiNode *, glm::mat4> nodeGlobals;
  std::set<std::string> namedByMeshNode;
  collectGlobals(scene->mRootNode, glm::mat4(1.0f), globals, nodeGlobals,
                 namedByMeshNode);

  if (!options.restPoseBelow.empty()) {
	const auto binds = bindPoses(scene.get());
	for (const auto &name : options.restPoseBelow) {
	  const aiNode *node = findBoneNode(scene->mRootNode, name);
	  const auto bind = binds.find(name);
	  if (!node || bind == binds.end()) {
		OMEGA_LOG_WARN("loader", "restPoseBelow: no bone '{}' in {}", name, path);
		continue;
	  }
	  restBelow(node, globals[name] * glm::inverse(bind->second), binds,
				options.restPoseNudges, globals);
	}
  }

  // Replacement textures, each loaded once however many meshes share it.
  std::map<std::string, std::shared_ptr<Texture>> textureCache;
  auto texture = [&](const std::string &file) -> std::shared_ptr<Texture> {
	if (file.empty()) return nullptr;
	auto &slot = textureCache[file];
	if (!slot) {
	  slot = std::make_shared<Texture>();
	  slot->load(resolveTexturePath(file));
	}
	return slot;
  };

  auto root = std::make_shared<ObjectNode>();
  std::vector<const aiNode *> pending{scene->mRootNode};
  while (!pending.empty()) {
	const aiNode *node = pending.back();
	pending.pop_back();
	for (unsigned int i = 0; i < node->mNumChildren; ++i)
	  pending.push_back(node->mChildren[i]);

	for (unsigned int i = 0; i < node->mNumMeshes; ++i) {
	  aiMesh *mesh = scene->mMeshes[node->mMeshes[i]];
	  const std::string meshName = mesh->mName.C_Str();
	  if (options.skipMeshes.contains(meshName) ||
		  options.skipMeshes.contains(node->mName.C_Str()))
		continue;

	  const auto skin = skinMatrices(mesh, nodeGlobals[node], globals);
	  for (const auto &spec : options.shells) {
		if (spec.sourceMesh != meshName) continue;
		if (auto shell = buildShell(mesh, skin, spec))
		  root->meshes.push_back(shell);
		else
		  OMEGA_LOG_WARN("loader", "Shell '{}' kept no triangles", spec.name);
	  }
	  poseMesh(mesh, skin);

	  std::vector<std::shared_ptr<Texture>> override;
	  aiString materialName;
	  scene->mMaterials[mesh->mMaterialIndex]->Get(AI_MATKEY_NAME, materialName);
	  const auto found = options.materialTextures.find(materialName.C_Str());
	  if (found != options.materialTextures.end()) {
		override.push_back(texture(found->second.diffuse));
		if (auto specular = texture(found->second.specular))
		  override.push_back(specular);
	  }

	  auto object = processMesh(meshName.empty() ? node->mName.C_Str() : meshName,
								mesh, scene.get(),
								override.empty() ? nullptr : &override);
	  if (object) root->meshes.push_back(object);
	}
  }
  return root;
}

auto Loader::processNode(aiNode *node, const aiScene *scene) -> ObjectNodePtr {
  auto tree = std::make_shared<ObjectNode>();

  // Convert the node's transform from Assimp (row-major: aN, bN, cN, dN are
  // row 1..4 of column N) to glm (column-major, constructor takes columns in
  // order). The naive per-element layout is:
  //   col 0 = (a1, b1, c1, d1)   col 1 = (a2, b2, c2, d2)
  //   col 2 = (a3, b3, c3, d3)   col 3 = (a4, b4, c4, d4)
  //
  // Historical note: the original open-coded constructor here had `c3`
  // spelled in place of `c1` on column 0, which produced a shear that baked
  // x into z for every loaded mesh. The NPC system sees that shear as the
  // silhouette appearing to warp whenever the animal rotates. Keep the
  // explicit column-wise form below so that bug cannot come back.
  const auto& t = node->mTransformation;
  glm::mat4x4 mat(t.a1, t.b1, t.c1, t.d1,   // column 0
                  t.a2, t.b2, t.c2, t.d2,   // column 1
                  t.a3, t.b3, t.c3, t.d3,   // column 2
                  t.a4, t.b4, t.c4, t.d4);  // column 3

  tree->mat = mat;

  for (unsigned int i = 0; i < node->mNumMeshes; i++) {
	// the node object only contains indices to index the actual objects in
	// the scene. the scene contains all the data, node is just to keep
	// stuff organized (like relations between nodes).
	aiMesh *mesh = scene->mMeshes[node->mMeshes[i]];
	auto object = processMesh(node->mName.C_Str(), mesh, scene);
	if (object)
	  tree->meshes.push_back(object);
  }
  // after we've processed all of the meshes (if any) we then recursively
  // process each of the children nodes
  for (unsigned int i = 0; i < node->mNumChildren; i++) {
	auto child = processNode(node->mChildren[i], scene);
	tree->children.push_back(child);
  }
  return tree;
}

shared_ptr<Object> Loader::processMesh(
    std::string name, aiMesh *mesh, const aiScene *scene,
    const std::vector<std::shared_ptr<Texture>> *textureOverride) {

  float minx, miny, minz, maxx, maxy, maxz;
  // data to fill
  vector<Vertex> vertices;
  vector<unsigned int> indices;
  map<string, shared_ptr<Texture>> textures;

  // walk through each of the mesh's vertices
  for (unsigned int i = 0; i < mesh->mNumVertices; i++) {
	Vertex vertex;
	glm::vec3 vector;  // we declare a placeholder vector since assimp uses
	// its own vector class that doesn't directly convert
	// to glm's vec3 class so we transfer the data to
	// this placeholder glm::vec3 first.
	// positions
	vector.x = mesh->mVertices[i].x;
	vector.y = mesh->mVertices[i].y;
	vector.z = mesh->mVertices[i].z;
	vertex.position = vector;

	if (i==0) {
	  minx = maxx = vector.x;
	  miny = maxy = vector.y;
	  minz = maxz = vector.z;
	} else {
	  minx = min(minx, vector.x);
	  miny = min(miny, vector.y);
	  minz = min(minz, vector.z);
	  maxx = max(maxx, vector.x);
	  maxy = max(maxy, vector.y);
	  maxz = max(maxz, vector.z);
	}

	// normals
	if (mesh->HasNormals()) {
	  vector.x = mesh->mNormals[i].x;
	  vector.y = mesh->mNormals[i].y;
	  vector.z = mesh->mNormals[i].z;
	  vertex.normal = vector;
	}
	// texture coordinates
	if (mesh->mTextureCoords[0])  // does the mesh contain texture
	  // coordinates?
	{
	  glm::vec2 vec;
	  // a vertex can contain up to 8 different texture coordinates. We thus
	  // make the assumption that we won't use models where a vertex can
	  // have multiple texture coordinates so we always take the first set
	  // (0).
	  vec.x = mesh->mTextureCoords[0][i].x;
	  vec.y = mesh->mTextureCoords[0][i].y;
	  vertex.uv = vec;
	  // tangent
	  vector.x = mesh->mTangents[i].x;
	  vector.y = mesh->mTangents[i].y;
	  vector.z = mesh->mTangents[i].z;
	  vertex.tangent = vector;
	  // bitangent
	  vector.x = mesh->mBitangents[i].x;
	  vector.y = mesh->mBitangents[i].y;
	  vector.z = mesh->mBitangents[i].z;
	  vertex.bitangent = vector;
	} else
	  vertex.uv = glm::vec2(0.0f, 0.0f);

	vertices.push_back(vertex);
  }
  // now wak through each of the mesh's faces (a face is a mesh its
  // triangle) and retrieve the corresponding vertex indices.
  for (unsigned int i = 0; i < mesh->mNumFaces; i++) {
	aiFace face = mesh->mFaces[i];
	// retrieve all indices of the face and store them in the indices vector
	for (unsigned int j = 0; j < face.mNumIndices; j++)
	  indices.push_back(face.mIndices[j]);
  }

  if (textureOverride) {
	auto object = utils::ObjectGenerator::mesh(
		{.vertices = vertices, .indices = indices, .name = name});
	if (object) {
	  object->setTextures(*textureOverride);
	  render::Material m;  // untinted: the texture is the colour
	  m.color = glm::vec4(1.0f);
	  m.diffuse = glm::vec3(1.0f);
	  object->setMaterial(m);
	}
	return object;
  }

  // process materials
  aiMaterial *material = scene->mMaterials[mesh->mMaterialIndex];
  // we assume a convention for sampler names in the shaders. Each diffuse
  // texture should be named as 'texture_diffuseN' where N is a sequential
  // number ranging from 1 to MAX_SAMPLER_NUMBER. Same applies to other
  // texture as the following list summarizes: diffuse: texture_diffuseN
  // specular: texture_specularN
  // normal: texture_normalN

  // 1. diffuse maps
  auto diffuseMaps = loadMaterialTextures(material, aiTextureType_DIFFUSE,
										  "texture_diffuse");
  const bool hasDiffuseTexture = !diffuseMaps.empty();
  textures.merge(diffuseMaps);
  // 2. specular maps
  auto specularMaps = loadMaterialTextures(material, aiTextureType_SPECULAR,
										   "texture_specular");
  textures.merge(specularMaps);
  // 3. normal maps
  auto normalMaps =
	  loadMaterialTextures(material, aiTextureType_HEIGHT, "texture_normal");
  textures.merge(normalMaps);
  // 4. height maps
  auto heightMaps =
	  loadMaterialTextures(material, aiTextureType_AMBIENT, "texture_height");
  textures.merge(heightMaps);

  // Material colour — Blinn-Phong diffuse first, glTF PBR base-colour as a
  // fallback. Many of the assets we load through this path (notably Kenney's
  // animal GLBs) encode per-part tint as `baseColorFactor` with no diffuse
  // image, so without this read the mesh has nothing to sample and the
  // prop.fs / core.fs shaders collapse it to black. We keep alpha — the
  // Blinn-Phong shader path in Object::render treats alpha > 0.5 as "use
  // the explicit `material.color` tint" which is exactly what we want.
  aiColor4D matColor(1.0f, 1.0f, 1.0f, 1.0f);
  bool haveMaterialColor = false;
  if (aiGetMaterialColor(material, AI_MATKEY_COLOR_DIFFUSE, &matColor) ==
	  AI_SUCCESS) {
	haveMaterialColor = true;
  } else if (aiGetMaterialColor(material, AI_MATKEY_BASE_COLOR, &matColor) ==
			 AI_SUCCESS) {
	haveMaterialColor = true;
  }

  // return a mesh object created from the extracted mesh data
  auto object = utils::ObjectGenerator::mesh({.vertices = vertices,
												 .indices = indices,
												 .textures = textures,
												 .name = name});

  if (object && haveMaterialColor) {
	render::Material m;
	// Force alpha = 1.0 so the Object::render path routes through the
	// `material.color` branch of core.fs / prop.fs (both shaders use
	// `color.a > 0.5` as the selector between `color.rgb` and the
	// `diffuseColor` fallback).
	m.color = glm::vec4(matColor.r, matColor.g, matColor.b, 1.0f);
	m.diffuse = glm::vec3(matColor.r, matColor.g, matColor.b);
	m.opacity = matColor.a > 0.0f ? matColor.a : 1.0f;
	object->setMaterial(m);
  }

  // When the source material had no diffuse texture file, bind the cached
  // 1x1 white Texture at unit 0. Both core.fs and prop.fs sample
  // `material.diffuse` unconditionally; an unbound GL_TEXTURE0 returns
  // zeros on most drivers, which multiplies the tint to black. A white
  // fallback makes the colour tint the actual shade of the mesh and
  // leaves the textured path (trees, rocks) untouched.
  if (object && !hasDiffuseTexture) {
	const auto existing = object->getTextures();
	std::vector<std::shared_ptr<render::Texture>> withWhite;
	withWhite.reserve(existing.size() + 1);
	withWhite.push_back(render::Texture::defaultWhite());
	for (const auto& t : existing) withWhite.push_back(t);
	object->setTextures(withWhite);
  }

  return object;
}

std::map<std::string, std::shared_ptr<Texture>> Loader::loadMaterialTextures(aiMaterial *mat,
																			 aiTextureType type,
																			 std::string typeName) {
  std::map<std::string, std::shared_ptr<Texture>> textures;

  for (unsigned int i = 0; i < mat->GetTextureCount(type); i++) {
	std::shared_ptr<Texture> texture = std::make_shared<Texture>();
	aiString str;
	mat->GetTexture(type, i, &str);

	const std::string texPath = resolveTexturePath(str.C_Str());
	if (!texture->load(texPath))
	  continue;

	textures[texPath] = texture;
  }
  return textures;
}