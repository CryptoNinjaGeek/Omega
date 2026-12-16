#include <geometry/SkinnedModel.h>

#include "../utils/MeshShell.h"

#include <render/Shader.h>
#include <render/Texture.h>
#include <system/FileSystem.h>
#include <system/Log.h>
#include <geometry/Vertex.h>

#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace omega::geometry {

namespace {

glm::mat4 toGlm(const aiMatrix4x4 &t) {
  // Assimp is row-major; glm's constructor takes columns.
  return glm::mat4(t.a1, t.b1, t.c1, t.d1, t.a2, t.b2, t.c2, t.d2,
                   t.a3, t.b3, t.c3, t.d3, t.a4, t.b4, t.c4, t.d4);
}
glm::vec3 toGlm(const aiVector3D &v) { return {v.x, v.y, v.z}; }
glm::quat toGlm(const aiQuaternion &q) { return {q.w, q.x, q.y, q.z}; }

// Reads a model file through the engine's file system (zip or disk).
const aiScene *readScene(Assimp::Importer &importer, const std::string &path,
                         unsigned int flags) {
  auto bytes = fs::instance()->data(path);
  if (bytes.size() == 0) {
    OMEGA_LOG_ERROR("skinned", "Cannot read {}", path);
    return nullptr;
  }
  const auto ext = fs::instance()->extension(path);
  const aiScene *scene =
      importer.ReadFileFromMemory(bytes.data(), bytes.size(), flags, ext.c_str());
  if (!scene || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) || !scene->mRootNode) {
    OMEGA_LOG_ERROR("skinned", "ASSIMP error in {}: {}", path,
                    importer.GetErrorString());
    return nullptr;
  }
  return scene;
}

// Bone name -> bind pose (inverse offset), first mesh that has it.
std::map<std::string, glm::mat4> bindsOf(const aiScene *scene) {
  std::map<std::string, glm::mat4> binds;
  for (unsigned int m = 0; m < scene->mNumMeshes; ++m) {
    const aiMesh *mesh = scene->mMeshes[m];
    for (unsigned int b = 0; b < mesh->mNumBones; ++b)
      binds.try_emplace(mesh->mBones[b]->mName.C_Str(),
                        glm::inverse(toGlm(mesh->mBones[b]->mOffsetMatrix)));
  }
  return binds;
}

// Some exporters leave a mesh's node transform inside its offset matrices
// (a weapon parented away from its rig, say), which puts the mesh that far
// off. Tell that from the normal case by which reading puts each bone's
// vertices nearer the bone.
bool offsetsIncludeNodeTransform(const aiMesh *mesh, const glm::mat4 &meshGlobal) {
  if (mesh->mNumBones == 0 || meshGlobal == glm::mat4(1.0f)) return false;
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
  return undone < 0.5 * asIs;
}

// Up to four (palette entry, weight) influences of a vertex.
struct Influences {
  std::array<int, 4> ids{0, 0, 0, 0};
  std::array<float, 4> weights{0.0f, 0.0f, 0.0f, 0.0f};

  void add(int id, float weight) {
    for (int k = 0; k < 4; ++k)
      if (weights[k] > 0.0f && ids[k] == id) { weights[k] += weight; return; }
    // Replace the lightest if this one weighs more.
    int lightest = 0;
    for (int k = 1; k < 4; ++k)
      if (weights[k] < weights[lightest]) lightest = k;
    if (weight > weights[lightest]) { ids[lightest] = id; weights[lightest] = weight; }
  }
  void normalize(int fallback) {
    const float sum = weights[0] + weights[1] + weights[2] + weights[3];
    if (sum < 1e-6f) { ids = {fallback, 0, 0, 0}; weights = {1.0f, 0.0f, 0.0f, 0.0f}; return; }
    for (float &w : weights) w /= sum;
  }
};

struct SkinVertex {
  std::array<int, 4> ids;
  std::array<float, 4> weights;
};

std::shared_ptr<SkinnedPart> upload(const std::string &name,
                                    const std::vector<Vertex> &vertices,
                                    const std::vector<SkinVertex> &skin,
                                    const std::vector<unsigned int> &indices) {
  if (vertices.empty() || indices.empty()) return nullptr;
  unsigned int vao = 0, vbo = 0, skinVbo = 0, ebo = 0;
  glGenVertexArrays(1, &vao);
  glGenBuffers(1, &vbo);
  glGenBuffers(1, &skinVbo);
  glGenBuffers(1, &ebo);
  glBindVertexArray(vao);

  glBindBuffer(GL_ARRAY_BUFFER, vbo);
  glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(Vertex), vertices.data(),
               GL_STATIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void *)0);
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                        (void *)offsetof(Vertex, normal));
  glEnableVertexAttribArray(2);
  glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                        (void *)offsetof(Vertex, uv));
  glEnableVertexAttribArray(3);
  glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                        (void *)offsetof(Vertex, tangent));
  glEnableVertexAttribArray(4);
  glVertexAttribPointer(4, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                        (void *)offsetof(Vertex, bitangent));

  glBindBuffer(GL_ARRAY_BUFFER, skinVbo);
  glBufferData(GL_ARRAY_BUFFER, skin.size() * sizeof(SkinVertex), skin.data(),
               GL_STATIC_DRAW);
  glEnableVertexAttribArray(5);
  glVertexAttribIPointer(5, 4, GL_INT, sizeof(SkinVertex),
                         (void *)offsetof(SkinVertex, ids));
  glEnableVertexAttribArray(6);
  glVertexAttribPointer(6, 4, GL_FLOAT, GL_FALSE, sizeof(SkinVertex),
                        (void *)offsetof(SkinVertex, weights));

  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int),
               indices.data(), GL_STATIC_DRAW);
  glBindVertexArray(0);

  auto part = std::make_shared<SkinnedPart>(vao, vbo,
                                            static_cast<unsigned int>(indices.size()));
  part->setName(name);
  // A skinned part moves away from its rest shape, so it has no fixed
  // bounding sphere: never frustum-culled.
  part->physics({.isActive = false});
  return part;
}

template <class Key>
auto sampleKeys(const Key *keys, unsigned int count, double tick) {
  using Value = decltype(keys[0].mValue);
  if (count == 0) return Value();
  if (count == 1 || tick <= keys[0].mTime) return keys[0].mValue;
  if (tick >= keys[count - 1].mTime) return keys[count - 1].mValue;
  unsigned int i = 0;
  while (i + 1 < count && keys[i + 1].mTime <= tick) ++i;
  const double span = keys[i + 1].mTime - keys[i].mTime;
  const float t = span > 0.0 ? static_cast<float>((tick - keys[i].mTime) / span) : 0.0f;
  if constexpr (std::is_same_v<Value, aiQuaternion>) {
    aiQuaternion out;
    aiQuaternion::Interpolate(out, keys[i].mValue, keys[i + 1].mValue, t);
    return out.Normalize();
  } else {
    return keys[i].mValue + (keys[i + 1].mValue - keys[i].mValue) * t;
  }
}

}  // namespace

// --- BoneTransform ---------------------------------------------------------

glm::mat4 BoneTransform::matrix() const {
  return glm::translate(glm::mat4(1.0f), translation) * glm::mat4_cast(rotation) *
         glm::scale(glm::mat4(1.0f), scale);
}

BoneTransform BoneTransform::fromMatrix(const glm::mat4 &m) {
  BoneTransform t;
  t.translation = glm::vec3(m[3]);
  glm::vec3 x(m[0]), y(m[1]), z(m[2]);
  t.scale = {glm::length(x), glm::length(y), glm::length(z)};
  if (glm::dot(glm::cross(x, y), z) < 0.0f) t.scale.x = -t.scale.x;
  const glm::mat3 r(x / t.scale.x, y / t.scale.y, z / t.scale.z);
  t.rotation = glm::normalize(glm::quat_cast(r));
  return t;
}

BoneTransform BoneTransform::mix(const BoneTransform &a, const BoneTransform &b,
                                 float t) {
  BoneTransform r;
  r.translation = glm::mix(a.translation, b.translation, t);
  r.scale = glm::mix(a.scale, b.scale, t);
  glm::quat qb = b.rotation;
  if (glm::dot(a.rotation, qb) < 0.0f) qb = -qb;
  r.rotation = glm::normalize(glm::slerp(a.rotation, qb, t));
  return r;
}

// --- SkinnedPart -------------------------------------------------------------

SkinnedPart::SkinnedPart(unsigned int vao, unsigned int vbo, unsigned int count)
    : Object(vao, vbo, count, ObjectType::Elements) {}

void SkinnedPart::render(std::shared_ptr<render::Camera> camera) {
  if (!visible()) return;
  if (auto s = shader(); s && !palette.empty())
    s->setMat4Array("bones", palette.data(),
                    std::min<int>(static_cast<int>(palette.size()), kMaxBones));
  Object::render(camera);
}

// --- SkinnedModel ----------------------------------------------------------

std::shared_ptr<SkinnedModel> SkinnedModel::load(
    const std::string &path, const utils::PosedModelOptions &options,
    std::shared_ptr<render::Shader> shader) {
  Assimp::Importer importer;
  const aiScene *scene = readScene(
      importer, path,
      aiProcess_Triangulate | aiProcess_GenSmoothNormals |
          aiProcess_CalcTangentSpace | aiProcess_LimitBoneWeights);
  if (!scene) return nullptr;

  auto model = std::shared_ptr<SkinnedModel>(new SkinnedModel());

  // Every node is a bone, parents first. A mesh node can share its name
  // with a bone ("Head" the mesh, "Head" the bone): by name, the node
  // without meshes wins.
  std::vector<std::pair<const aiNode *, int>> nodeIndex;
  std::map<std::string, bool> namedByMeshNode;
  std::function<void(const aiNode *, int)> addNode = [&](const aiNode *node, int parent) {
    Bone bone;
    bone.name = node->mName.C_Str();
    bone.parent = parent;
    const glm::mat4 local = toGlm(node->mTransformation);
    bone.restLocal = BoneTransform::fromMatrix(local);
    bone.rest = parent < 0 ? local : model->bones_[parent].rest * local;
    const int index = static_cast<int>(model->bones_.size());
    model->bones_.push_back(bone);
    nodeIndex.emplace_back(node, index);
    const bool holdsMeshes = node->mNumMeshes > 0;
    if (!model->boneIndex_.contains(bone.name) ||
        (namedByMeshNode[bone.name] && !holdsMeshes)) {
      model->boneIndex_[bone.name] = index;
      namedByMeshNode[bone.name] = holdsMeshes;
    }
    for (unsigned int i = 0; i < node->mNumChildren; ++i)
      addNode(node->mChildren[i], index);
  };
  addNode(scene->mRootNode, -1);

  for (const auto &[name, bind] : bindsOf(scene))
    if (int b = model->boneIndex(name); b >= 0) model->binds_[b] = bind;

  for (const auto &name : options.restPoseBelow) {
    const int root = model->boneIndex(name);
    if (root < 0 || !model->binds_.contains(root)) {
      OMEGA_LOG_WARN("skinned", "restPoseBelow: no bone '{}' in {}", name, path);
      continue;
    }
    for (int b = root + 1; b < static_cast<int>(model->bones_.size()); ++b)
      if (model->isBelow(b, root) && model->binds_.contains(b))
        model->restBelow_.emplace_back(b, root);
  }
  for (const auto &[name, nudge] : options.restPoseNudges)
    if (int b = model->boneIndex(name); b >= 0) model->nudges_[b] = nudge;

  // Replacement textures, each loaded once however many meshes share it.
  std::map<std::string, std::shared_ptr<render::Texture>> textureCache;
  auto texture = [&](const std::string &file) -> std::shared_ptr<render::Texture> {
    if (file.empty()) return nullptr;
    auto &slot = textureCache[file];
    if (!slot) {
      slot = std::make_shared<render::Texture>();
      slot->load(file);
    }
    return slot;
  };

  model->node_ = std::make_shared<ObjectNode>();
  model->node_->mat = glm::mat4(1.0f);

  for (const auto &[node, nodeBone] : nodeIndex) {
    for (unsigned int i = 0; i < node->mNumMeshes; ++i) {
      const aiMesh *mesh = scene->mMeshes[node->mMeshes[i]];
      const std::string meshName = mesh->mName.C_Str();
      if (options.skipMeshes.contains(meshName) ||
          options.skipMeshes.contains(node->mName.C_Str()))
        continue;

      const glm::mat4 &meshGlobal = model->bones_[nodeBone].rest;
      const bool compensate = offsetsIncludeNodeTransform(mesh, meshGlobal);
      if (compensate)
        OMEGA_LOG_INFO("skinned", "Mesh '{}': skin binding includes its node "
                       "transform; compensating", meshName);
      const glm::mat4 undo = compensate ? glm::inverse(meshGlobal) : glm::mat4(1.0f);

      // The palette: entry 0 is the mesh's own node (for vertices no bone
      // weighs), then one entry per bone.
      Part part;
      part.bones.push_back(nodeBone);
      part.offsets.push_back(glm::mat4(1.0f));
      std::vector<Influences> influence(mesh->mNumVertices);
      for (unsigned int b = 0; b < mesh->mNumBones; ++b) {
        const aiBone *bone = mesh->mBones[b];
        const int index = model->boneIndex(bone->mName.C_Str());
        if (index < 0) continue;
        const int entry = static_cast<int>(part.bones.size());
        part.bones.push_back(index);
        part.offsets.push_back(toGlm(bone->mOffsetMatrix) * undo);
        for (unsigned int k = 0; k < bone->mNumWeights; ++k) {
          const aiVertexWeight &w = bone->mWeights[k];
          if (w.mVertexId < mesh->mNumVertices)
            influence[w.mVertexId].add(entry, w.mWeight);
        }
      }
      if (part.bones.size() > static_cast<size_t>(SkinnedPart::kMaxBones)) {
        OMEGA_LOG_ERROR("skinned", "Mesh '{}' uses {} bones; at most {} fit",
                        meshName, part.bones.size(), SkinnedPart::kMaxBones);
        continue;
      }
      for (auto &inf : influence) inf.normalize(0);

      auto addPart = [&](Part p, const std::string &name, std::vector<Vertex> vertices,
                         std::vector<SkinVertex> skin, std::vector<unsigned int> indices) {
        p.name = name;
        p.object = upload(name, vertices, skin, indices);
        if (!p.object) return static_cast<SkinnedPart *>(nullptr);
        p.object->palette.assign(p.bones.size(), glm::mat4(1.0f));
        p.object->setShader(shader);
        model->parts_.push_back(p);
        model->node_->meshes.push_back(p.object);
        return p.object.get();
      };

      // Shells built from this mesh, skinned like the surface they cover.
      for (const auto &spec : options.shells) {
        if (spec.sourceMesh != meshName) continue;
        const auto shell = utils::detail::buildShellGeometry(mesh, spec);
        if (shell.indices.empty()) {
          OMEGA_LOG_WARN("skinned", "Shell '{}' kept no triangles", spec.name);
          continue;
        }
        std::vector<Vertex> vertices;
        std::vector<SkinVertex> skin;
        for (const auto &s : shell.vertices) {
          Vertex v{};
          v.position = s.position;
          v.normal = s.normal;
          v.uv = glm::vec2(0.5f);
          vertices.push_back(v);
          Influences mixed;
          const auto &a = influence[s.a], &b = influence[s.b];
          for (int k = 0; k < 4; ++k) {
            if (a.weights[k] > 0.0f) mixed.add(a.ids[k], a.weights[k] * (1.0f - s.t));
            if (b.weights[k] > 0.0f) mixed.add(b.ids[k], b.weights[k] * s.t);
          }
          mixed.normalize(0);
          skin.push_back({mixed.ids, mixed.weights});
        }
        if (auto *object = addPart(part, spec.name, vertices, skin, shell.indices)) {
          object->setTextures({render::Texture::defaultWhite()});
          render::Material m;
          m.color = glm::vec4(spec.color, 1.0f);
          m.diffuse = spec.color;
          object->setMaterial(m);
        }
      }

      std::vector<Vertex> vertices(mesh->mNumVertices);
      std::vector<SkinVertex> skin(mesh->mNumVertices);
      for (unsigned int v = 0; v < mesh->mNumVertices; ++v) {
        Vertex &out = vertices[v];
        out = Vertex{};
        out.position = toGlm(mesh->mVertices[v]);
        if (mesh->mNormals) out.normal = toGlm(mesh->mNormals[v]);
        if (mesh->mTextureCoords[0]) {
          out.uv = {mesh->mTextureCoords[0][v].x, mesh->mTextureCoords[0][v].y};
          if (mesh->mTangents) out.tangent = toGlm(mesh->mTangents[v]);
          if (mesh->mBitangents) out.bitangent = toGlm(mesh->mBitangents[v]);
        }
        skin[v] = {influence[v].ids, influence[v].weights};
      }
      std::vector<unsigned int> indices;
      indices.reserve(mesh->mNumFaces * 3);
      for (unsigned int f = 0; f < mesh->mNumFaces; ++f)
        if (mesh->mFaces[f].mNumIndices == 3)
          for (int k = 0; k < 3; ++k) indices.push_back(mesh->mFaces[f].mIndices[k]);

      auto *object = addPart(part, meshName.empty() ? node->mName.C_Str() : meshName,
                             vertices, skin, indices);
      if (!object) continue;

      aiString materialName;
      const aiMaterial *material = scene->mMaterials[mesh->mMaterialIndex];
      material->Get(AI_MATKEY_NAME, materialName);
      render::Material m;
      if (auto found = options.materialTextures.find(materialName.C_Str());
          found != options.materialTextures.end()) {
        std::vector<std::shared_ptr<render::Texture>> textures{
            texture(found->second.diffuse)};
        if (auto specular = texture(found->second.specular)) textures.push_back(specular);
        object->setTextures(textures);
        m.color = glm::vec4(1.0f);  // untinted: the texture is the colour
        m.diffuse = glm::vec3(1.0f);
      } else {
        aiColor4D color(1.0f, 1.0f, 1.0f, 1.0f);
        aiGetMaterialColor(material, AI_MATKEY_COLOR_DIFFUSE, &color);
        object->setTextures({render::Texture::defaultWhite()});
        m.color = glm::vec4(color.r, color.g, color.b, 1.0f);
        m.diffuse = glm::vec3(color.r, color.g, color.b);
      }
      object->setMaterial(m);
    }
  }

  model->setPose([&] {
    std::vector<glm::mat4> rest;
    for (const auto &bone : model->bones_) rest.push_back(bone.rest);
    return rest;
  }());
  OMEGA_LOG_INFO("skinned", "Loaded {}: {} bones, {} parts", path,
                 model->bones_.size(), model->parts_.size());
  return model;
}

int SkinnedModel::boneIndex(const std::string &name) const {
  auto it = boneIndex_.find(name);
  return it == boneIndex_.end() ? -1 : it->second;
}

const glm::mat4 *SkinnedModel::bind(int bone) const {
  auto it = binds_.find(bone);
  return it == binds_.end() ? nullptr : &it->second;
}

bool SkinnedModel::isBelow(int bone, int ancestor) const {
  for (int b = bone; b >= 0; b = bones_[b].parent)
    if (b == ancestor) return true;
  return false;
}

std::vector<BoneTransform> SkinnedModel::restPose() const {
  std::vector<BoneTransform> pose;
  pose.reserve(bones_.size());
  for (const auto &bone : bones_) pose.push_back(bone.restLocal);
  return pose;
}

std::vector<glm::mat4> SkinnedModel::globals(
    const std::vector<BoneTransform> &locals) const {
  std::vector<glm::mat4> g(bones_.size());
  for (size_t i = 0; i < bones_.size(); ++i) {
    const glm::mat4 local = locals[i].matrix();
    g[i] = bones_[i].parent < 0 ? local : g[bones_[i].parent] * local;
  }
  return g;
}

BoneTransform SkinnedModel::localFor(const std::vector<glm::mat4> &globals, int bone,
                                     const glm::mat4 &global) const {
  const int parent = bones_[bone].parent;
  return BoneTransform::fromMatrix(parent < 0 ? global
                                              : glm::inverse(globals[parent]) * global);
}

void SkinnedModel::setPose(std::vector<glm::mat4> globals) {
  for (const auto &[bone, root] : restBelow_) {
    const glm::mat4 carry = globals[root] * glm::inverse(binds_.at(root));
    glm::mat4 rest = binds_.at(bone);
    if (auto nudge = nudges_.find(bone); nudge != nudges_.end())
      rest = glm::translate(glm::mat4(1.0f), nudge->second) * rest;
    globals[bone] = carry * rest;
  }
  for (auto &part : parts_) {
    auto &palette = part.object->palette;
    for (size_t k = 0; k < part.bones.size(); ++k)
      palette[k] = globals[part.bones[k]] * part.offsets[k];
  }
}

void SkinnedModel::setModelMatrix(const glm::mat4 &model) {
  for (auto &part : parts_) part.object->setModel(model);
}

// --- AnimationClip -----------------------------------------------------------

std::shared_ptr<AnimationClip> AnimationClip::load(const std::string &path,
                                                   const SkinnedModel &model,
                                                   float framesPerSecond) {
  Assimp::Importer importer;
  const aiScene *scene = readScene(importer, path, 0);
  if (!scene) return nullptr;
  if (scene->mNumAnimations == 0) {
    OMEGA_LOG_ERROR("skinned", "{} has no animation", path);
    return nullptr;
  }
  const aiAnimation *animation = scene->mAnimations[0];
  const double ticksPerSecond =
      animation->mTicksPerSecond > 0.0 ? animation->mTicksPerSecond : 24.0;

  std::map<std::string, const aiNodeAnim *> channels;
  for (unsigned int c = 0; c < animation->mNumChannels; ++c)
    channels[animation->mChannels[c]->mNodeName.C_Str()] = animation->mChannels[c];
  const auto clipBinds = bindsOf(scene);

  // The clip's own model-space transform of every node at `tick`, by name
  // (the node without meshes wins a shared name).
  auto clipGlobals = [&](double tick) {
    std::map<std::string, glm::mat4> byName;
    std::map<std::string, bool> fromMesh;
    std::function<void(const aiNode *, const glm::mat4 &)> walk =
        [&](const aiNode *node, const glm::mat4 &parent) {
          glm::mat4 local = toGlm(node->mTransformation);
          if (auto it = channels.find(node->mName.C_Str()); it != channels.end()) {
            const aiNodeAnim *ch = it->second;
            BoneTransform t;
            if (ch->mNumPositionKeys)
              t.translation = toGlm(sampleKeys(ch->mPositionKeys, ch->mNumPositionKeys, tick));
            if (ch->mNumRotationKeys)
              t.rotation = toGlm(sampleKeys(ch->mRotationKeys, ch->mNumRotationKeys, tick));
            if (ch->mNumScalingKeys)
              t.scale = toGlm(sampleKeys(ch->mScalingKeys, ch->mNumScalingKeys, tick));
            local = t.matrix();
          }
          const glm::mat4 global = parent * local;
          const std::string name = node->mName.C_Str();
          const bool holdsMeshes = node->mNumMeshes > 0;
          if (!byName.contains(name) || (fromMesh[name] && !holdsMeshes)) {
            byName[name] = global;
            fromMesh[name] = holdsMeshes;
          }
          for (unsigned int i = 0; i < node->mNumChildren; ++i)
            walk(node->mChildren[i], global);
        };
    walk(scene->mRootNode, glm::mat4(1.0f));
    return byName;
  };

  // A bone follows the clip when both rigs bind it: the clip's skinning
  // transform (its global over its bind) is applied to our bind.
  const auto &bones = model.bones();
  auto clip = std::shared_ptr<AnimationClip>(new AnimationClip());
  clip->moves_.assign(bones.size(), false);
  std::vector<glm::mat4> retarget(bones.size(), glm::mat4(1.0f));  // bind fix
  int moved = 0;
  for (size_t b = 0; b < bones.size(); ++b) {
    const glm::mat4 *ours = model.bind(static_cast<int>(b));
    auto theirs = clipBinds.find(bones[b].name);
    if (!ours || theirs == clipBinds.end()) continue;
    if (model.boneIndex(bones[b].name) != static_cast<int>(b)) continue;
    clip->moves_[b] = true;
    retarget[b] = glm::inverse(theirs->second) * *ours;
    ++moved;
  }

  clip->duration_ = static_cast<float>(animation->mDuration / ticksPerSecond);
  clip->frameTime_ = 1.0f / framesPerSecond;
  const int frames = std::max(1, static_cast<int>(std::lround(clip->duration_ * framesPerSecond)));
  const auto rest = model.restPose();
  for (int f = 0; f < frames; ++f) {
    const auto g = clipGlobals(f * clip->frameTime_ * ticksPerSecond);
    std::vector<glm::mat4> global(bones.size());
    std::vector<BoneTransform> locals(bones.size());
    for (size_t b = 0; b < bones.size(); ++b) {
      const int parent = bones[b].parent;
      const glm::mat4 parentGlobal = parent < 0 ? glm::mat4(1.0f) : global[parent];
      auto it = clip->moves_[b] ? g.find(bones[b].name) : g.end();
      if (it != g.end()) {
        global[b] = it->second * retarget[b];
        locals[b] = BoneTransform::fromMatrix(glm::inverse(parentGlobal) * global[b]);
      } else {
        locals[b] = rest[b];
        global[b] = parentGlobal * rest[b].matrix();
      }
    }
    clip->frames_.push_back(std::move(locals));
  }
  OMEGA_LOG_INFO("skinned", "Loaded clip {}: {:.2f} s, {} frames, moves {} of {} bones",
                 path, clip->duration_, frames, moved, bones.size());
  return clip;
}

void AnimationClip::exclude(const SkinnedModel &model, const std::string &bone) {
  const int root = model.boneIndex(bone);
  if (root < 0) {
    OMEGA_LOG_WARN("skinned", "exclude: no bone '{}'", bone);
    return;
  }
  for (size_t b = 0; b < moves_.size(); ++b)
    if (model.isBelow(static_cast<int>(b), root)) moves_[b] = false;
}

void AnimationClip::blendInto(std::vector<BoneTransform> &pose, float time,
                              float weight) const {
  if (weight <= 0.0f || frames_.empty()) return;
  weight = std::min(weight, 1.0f);
  const int count = static_cast<int>(frames_.size());
  float position = duration_ > 0.0f ? std::fmod(time, duration_) : 0.0f;
  if (position < 0.0f) position += duration_;
  position /= frameTime_;
  const int i0 = static_cast<int>(position) % count;
  const int i1 = (i0 + 1) % count;
  const float t = position - std::floor(position);
  for (size_t b = 0; b < pose.size() && b < moves_.size(); ++b) {
    if (!moves_[b]) continue;
    const BoneTransform sample = BoneTransform::mix(frames_[i0][b], frames_[i1][b], t);
    pose[b] = weight >= 1.0f ? sample : BoneTransform::mix(pose[b], sample, weight);
  }
}

}  // namespace omega::geometry
