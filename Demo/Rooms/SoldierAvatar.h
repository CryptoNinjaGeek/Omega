#pragma once

// The player's body in the Rooms demo: the soldier model, animated
// (standing, or walking at the pace the camera moves), turned the way the
// camera looks and holding his rifle up with the barrel pointing where
// the camera points.
//
// Other views (the mirror, doorways looking back) see all of him. The
// camera that owns him sees only what a first-person view would: his
// rifle, arms and body below the eyes, not his head.

#include <geometry/SkinnedModel.h>

#include <glm/glm.hpp>

#include <memory>

namespace omega {
namespace geometry {
class Scene;
}
namespace render {
class Camera;
}
}  // namespace omega

class SoldierAvatar {
 public:
  // nullptr when the soldier's files aren't there (see
  // prepare_soldier.sh) or fail to load. `eyeHeight` is how far the
  // camera sits above the floor; he is sized so his eyes are there.
  static std::unique_ptr<SoldierAvatar> create(
      omega::geometry::Scene &scene, std::shared_ptr<omega::render::Camera> owner,
      float eyeHeight);

  // Pose and place him at the camera (call each frame, after it moved).
  void update(float deltaTime);
  void setVisible(bool visible);
  bool isVisible() const { return visible_; }

 private:
  SoldierAvatar() = default;

  struct Bones {
    int spine[3], neck1, neck2, head;
    int upperarm[2], forearm[2], palm[2];  // [0] right, [1] left
    int rifle;                             // the rifle's root, under the right palm
    int grip;                              // its grip
  };

  // Poses him for the view's pitch; returns his eyes' point (model space).
  glm::vec3 pose(float pitch);
  void rotateAbout(std::vector<omega::geometry::BoneTransform> &pose,
                   std::vector<glm::mat4> &globals, int bone,
                   const glm::quat &rotation);

  std::shared_ptr<omega::render::Camera> owner_;
  std::shared_ptr<omega::geometry::SkinnedModel> model_;
  std::shared_ptr<omega::geometry::AnimationClip> walk_;
  Bones bones_{};
  float eyeHeight_{1.2f};
  float scale_{1.0f};

  glm::vec3 eyeRest_{0.0f};   // model space
  glm::vec3 neckRest_{0.0f};
  glm::mat4 gripToPalm_[2];   // palm relative to the rifle grip, as held
  glm::mat4 gripToRifle_{1.0f};

  bool visible_{true};
  bool warnedReach_[2]{false, false};
  bool hasLast_{false};
  glm::vec3 lastPosition_{0.0f};
  float walkTime_{0.0f};      // seconds into the walk clip
  float walkWeight_{0.0f};
  glm::vec2 anchor_{0.0f};    // model-space x/z kept under the camera
  bool hasAnchor_{false};
};
