#pragma once

// Skeletal animation: a rigged model whose meshes are skinned on the GPU
// (SkinnedModel), animation clips sampled for its skeleton
// (AnimationClip), and the bone transforms both work in (BoneTransform).
//
// Typical use, each frame:
//   auto pose = model->restPose();                // bone locals
//   idle->blendInto(pose, 0.0f, 1.0f);
//   walk->blendInto(pose, walkTime, walkWeight);
//   auto globals = model->globals(pose);           // model space
//   ... adjust (IK, look-at), via setLocal + globals() again ...
//   model->setPose(globals);                        // to the GPU palettes
//
// Draw the parts with a shader that skins: `:/shaders/skinned.vs` (with
// core.fs) takes `uniform mat4 bones[64]` and per-vertex bone ids/weights
// at attribute locations 5 and 6.

#include <system/Global.h>
#include <geometry/Object.h>
#include <geometry/ObjectTree.h>
#include <utils/Loader.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace omega {
namespace render {
class Shader;
}
namespace geometry {

// A bone's transform relative to its parent, split so poses can blend.
struct OMEGA_EXPORT BoneTransform {
  glm::vec3 translation{0.0f};
  glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
  glm::vec3 scale{1.0f};

  glm::mat4 matrix() const;
  static BoneTransform fromMatrix(const glm::mat4 &m);
  static BoneTransform mix(const BoneTransform &a, const BoneTransform &b,
                           float t);
};

// One mesh of a SkinnedModel. Each vertex is weighted to up to four
// entries of this part's palette; render() uploads the palette.
class OMEGA_EXPORT SkinnedPart : public Object {
 public:
  static constexpr int kMaxBones = 64;

  SkinnedPart(unsigned int vao, unsigned int vbo, unsigned int count);
  void render(std::shared_ptr<render::Camera> camera) override;

  std::vector<glm::mat4> palette;
};

class OMEGA_EXPORT SkinnedModel {
 public:
  struct Bone {
    std::string name;
    int parent{-1};      // index into bones(), -1 at the top
    glm::mat4 rest{1.0f};  // rest (bind) pose, in model space
    BoneTransform restLocal;
  };
  struct Part {
    std::string name;  // the mesh's (or shell's) name
    std::shared_ptr<SkinnedPart> object;
    std::vector<int> bones;          // palette entry -> bone (-1: fixed)
    std::vector<glm::mat4> offsets;  // palette entry -> bind inverse
  };

  // Loads the rigged model at `path`. Of `options`, skipMeshes,
  // materialTextures and shells shape the parts; restPoseBelow and
  // restPoseNudges are applied by every setPose(). Parts get `shader`.
  static std::shared_ptr<SkinnedModel> load(
      const std::string &path, const utils::PosedModelOptions &options,
      std::shared_ptr<render::Shader> shader);

  const std::vector<Bone> &bones() const { return bones_; }
  int boneIndex(const std::string &name) const;  // -1 if none
  // The bone's bind (skinning rest) pose in model space, if a mesh is
  // skinned to it.
  const glm::mat4 *bind(int bone) const;
  // Whether `bone` is `ancestor` or below it.
  bool isBelow(int bone, int ancestor) const;
  const std::vector<Part> &parts() const { return parts_; }
  // Every part, as one node to add to a Scene.
  ObjectNodePtr node() const { return node_; }

  // Bone locals of the rest pose.
  std::vector<BoneTransform> restPose() const;
  // Model-space transforms of every bone, from locals.
  std::vector<glm::mat4> globals(const std::vector<BoneTransform> &locals) const;
  // The local that puts `bone` at `global`, given its parent's global.
  BoneTransform localFor(const std::vector<glm::mat4> &globals, int bone,
                         const glm::mat4 &global) const;

  // Poses every part (after restPoseBelow / restPoseNudges).
  void setPose(std::vector<glm::mat4> globals);
  // Places every part in the world.
  void setModelMatrix(const glm::mat4 &model);

 private:
  std::vector<Bone> bones_;
  std::map<std::string, int> boneIndex_;
  std::vector<Part> parts_;
  ObjectNodePtr node_;
  std::map<int, glm::mat4> binds_;
  // restPoseBelow: (bone, the bone it's carried by), and the nudges.
  std::vector<std::pair<int, int>> restBelow_;
  std::map<int, glm::vec3> nudges_;
};

// An animation for a SkinnedModel's skeleton, sampled at a fixed rate.
// Bones are matched by name, and moves are taken relative to the clip
// file's own rest pose, so a clip exported with another tool's copy of the
// same rig (different bone axes, extra helper nodes) still fits.
class OMEGA_EXPORT AnimationClip {
 public:
  static std::shared_ptr<AnimationClip> load(const std::string &path,
                                             const SkinnedModel &model,
                                             float framesPerSecond = 30.0f);

  float duration() const { return duration_; }  // seconds
  // Blends the clip at `time` (seconds, looping) into `pose` by `weight`
  // (1 replaces). Bones the clip doesn't move are left as they are.
  void blendInto(std::vector<BoneTransform> &pose, float time,
                 float weight) const;
  // Whether the clip moves `bone`.
  bool moves(int bone) const { return moves_.at(bone); }
  // Stop moving `bone` and everything below it (e.g. hands the clip poses
  // for a different grip).
  void exclude(const SkinnedModel &model, const std::string &bone);

 private:
  float duration_{0.0f};
  float frameTime_{1.0f / 30.0f};
  std::vector<bool> moves_;
  std::vector<std::vector<BoneTransform>> frames_;  // [frame][bone]
};

}  // namespace geometry
}  // namespace omega
