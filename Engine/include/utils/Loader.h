#pragma once

#include <system/Global.h>
#include <render/Material.h>
#include <render/CubeTexture.h>
#include <geometry/ObjectTree.h>
#include <interface/Light.h>
#include <geometry/Vertex.h>
#include <optional>
#include <memory>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <assimp/material.h>

class aiNode;
class aiScene;
class aiMaterial;
class aiMesh;

namespace omega {
namespace geometry {
class Object;
}
namespace render {
class Texture;
}
namespace utils {

// Textures to use for one of a model's materials in place of the ones its
// file names (bought models often point at files on the artist's machine).
struct MaterialTextures {
  std::string diffuse;
  std::string specular;  // optional
};

// A shell grown from part of a skinned mesh: its triangles on the positive
// side of `plane`, pushed out along their normals by `thickness` and closed
// along the cut. It shares the source's skin weights, so it takes the same
// pose; e.g. a helmet or cap grown from a head. `plane` is in the mesh's
// rest (bind) pose, in the file's units: kept where dot(xyz, p) + w > 0.
struct MeshShell {
  std::string sourceMesh;
  std::string name;
  glm::vec4 plane{0.0f, 1.0f, 0.0f, 0.0f};
  float thickness{1.0f};
  glm::vec3 color{1.0f};
};

struct PosedModelOptions {
  // Meshes to leave out, by mesh or node name (e.g. a second copy of a
  // weapon, or a transparent eye shell the shaders can't draw).
  std::set<std::string> skipMeshes;
  // Replacement textures, by material name.
  std::map<std::string, MaterialTextures> materialTextures;
  // Bones below these nodes keep their rest (bind) pose and just follow the
  // node, e.g. "Head" to drop the facial expression a pose was saved with.
  std::set<std::string> restPoseBelow;
  // Moves for bones below a restPoseBelow node, in the rest pose's space
  // and the file's units (e.g. close a mouth by lifting the lower lip).
  std::map<std::string, glm::vec3> restPoseNudges;
  // Extra meshes grown from the model's own (see MeshShell).
  std::vector<MeshShell> shells;
};

class OMEGA_EXPORT Loader {
public:
  static auto loadModel(std::string path) -> ObjectNodePtr;

  // Variant that asks Assimp to pre-transform every vertex into model space
  // (`aiProcess_PreTransformVertices`). Collapses the node hierarchy into a
  // single root ObjectNode whose meshes already sit at their final model-
  // relative positions — necessary for multi-part models (e.g. Kenney's
  // animal packs) because Scene::render() does not walk ObjectNode->mat.
  //
  // Do not use this path for models you intend to animate per-bone or
  // per-node: pre-transform discards the bone/node keyframe mapping.
  static auto loadModelPreTransformed(std::string path) -> ObjectNodePtr;

  // For a rigged (skinned) model: skins every vertex once, on the CPU, into
  // the pose the skeleton is stored in, and returns a flat tree like
  // loadModelPreTransformed's. Use it to stand a character in a scene as a
  // static figure; pre-transforming alone would leave a skinned mesh in its
  // bind pose (often a T-pose). Positions are in the file's units.
  static auto loadModelPosed(std::string path,
                             const PosedModelOptions &options = {})
      -> ObjectNodePtr;

private:
  static auto processNode(aiNode *node, const aiScene *scene) -> ObjectNodePtr;
  // `textureOverride`, when given, replaces the material's own textures
  // (diffuse first, then specular) and its colour.
  static std::shared_ptr<geometry::Object> processMesh(
      std::string name, aiMesh *mesh, const aiScene *scene,
      const std::vector<std::shared_ptr<render::Texture>> *textureOverride =
          nullptr);
  static std::map<std::string, std::shared_ptr<render::Texture>> loadMaterialTextures(aiMaterial *mat,
																					  aiTextureType type,
																					  std::string typeName);

private:
};
}  // namespace utils
}  // namespace omega
