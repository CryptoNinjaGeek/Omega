#pragma once

#include <system/Global.h>
#include <glm/glm.hpp>
#include <memory>
#include <string>
#include <vector>

namespace omega {
namespace render {
class Camera;
class Texture;
}  // namespace render
namespace geometry {

class Object;
class Scene;

/**
 * PlayerAvatar - a simple figure, built from boxes, that stands where a
 * first-person camera is. It's hidden from that camera's own view (it
 * would fill the screen) but is part of the scene everywhere else, so the
 * player sees themselves in mirrors, through doorways that look back at
 * them, and on screens fed by other cameras.
 *
 * Call update() once per frame after the camera has moved. The legs and
 * arms swing while the camera walks and the head follows its pitch.
 */
class OMEGA_EXPORT PlayerAvatar {
 public:
  struct Colors {
    glm::vec3 tunic{0.22f, 0.36f, 0.62f};
    glm::vec3 trousers{0.28f, 0.22f, 0.18f};
    glm::vec3 skin{0.88f, 0.70f, 0.56f};
    glm::vec3 hair{0.20f, 0.13f, 0.08f};
    glm::vec3 eyes{0.05f, 0.05f, 0.07f};
  };

  /**
   * Builds the figure and adds its parts to `scene`, using the scene's
   * shader and lights. `eyeHeight` is how far the camera sits above the
   * floor the figure stands on; the figure is proportioned to it.
   * `texture` is optional (plain white otherwise); the part colours tint it.
   */
  PlayerAvatar(Scene& scene, std::shared_ptr<render::Camera> owner,
               float eyeHeight, const Colors& colors,
               std::shared_ptr<render::Texture> texture = nullptr);
  PlayerAvatar(Scene& scene, std::shared_ptr<render::Camera> owner,
               float eyeHeight)
      : PlayerAvatar(scene, std::move(owner), eyeHeight, Colors{}) {}

  /// Place the figure at the camera (call each frame, after movement).
  void update(float deltaTime);

  void setVisible(bool visible);
  bool isVisible() const { return visible_; }

 private:
  enum class Joint { None, Hip, Shoulder, Neck };
  struct Part {
    std::shared_ptr<Object> object;
    Joint joint;
    float side;        // -1 left, +1 right, 0 centre (swing direction)
    glm::vec3 pivot;   // joint position, in units of the figure's height
    glm::vec3 offset;  // box centre relative to the pivot
    glm::vec3 size;
  };

  void addPart(Scene& scene, const std::string& name, const glm::vec3& color,
               Joint joint, float side, const glm::vec3& pivot,
               const glm::vec3& offset, const glm::vec3& size);

  std::shared_ptr<render::Camera> owner_;
  std::shared_ptr<render::Texture> texture_;
  float eyeHeight_;
  std::vector<Part> parts_;
  bool visible_{true};
  bool hasLast_{false};
  glm::vec3 lastPosition_{0.0f};
  float stridePhase_{0.0f};
  float swingAmount_{0.0f};
};

}  // namespace geometry
}  // namespace omega
