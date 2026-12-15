#include <geometry/PlayerAvatar.h>
#include <geometry/Object.h>
#include <geometry/Scene.h>
#include <render/Camera.h>
#include <render/Material.h>
#include <render/Texture.h>
#include <utils/ObjectGenerator.h>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

using namespace omega::geometry;
using omega::utils::ObjectGenerator;


namespace {
// The figure is laid out for an eye 1.2 units above the floor and scaled
// to the requested eye height. Local axes: +x right, +y up, -z forward.
constexpr float kReferenceEyeHeight = 1.2f;
constexpr float kStrideLength = 0.75f;   // reference units per half cycle
constexpr float kMaxSwing = 0.5f;        // radians at full walking speed
constexpr float kFullSwingSpeed = 2.5f;  // reference units per second
}  // namespace

PlayerAvatar::PlayerAvatar(Scene& scene, std::shared_ptr<render::Camera> owner,
                           float eyeHeight, const Colors& colors,
                           std::shared_ptr<render::Texture> texture)
    : owner_(std::move(owner)),
      texture_(texture ? std::move(texture)
                       : render::Texture::createWhiteTexture()),
      eyeHeight_(eyeHeight) {
  using V = glm::vec3;
  for (float side : {-1.0f, 1.0f}) {
    const char* s = side < 0 ? "left" : "right";
    addPart(scene, std::string("avatar_leg_") + s, colors.trousers, Joint::Hip,
            side, V(0.08f * side, 0.62f, 0.0f), V(0.0f, -0.31f, 0.0f),
            V(0.13f, 0.62f, 0.15f));
    addPart(scene, std::string("avatar_arm_") + s, colors.tunic,
            Joint::Shoulder, side, V(0.235f * side, 1.0f, 0.0f),
            V(0.0f, -0.20f, 0.0f), V(0.10f, 0.42f, 0.11f));
    addPart(scene, std::string("avatar_hand_") + s, colors.skin,
            Joint::Shoulder, side, V(0.235f * side, 1.0f, 0.0f),
            V(0.0f, -0.45f, 0.0f), V(0.09f, 0.08f, 0.10f));
  }
  addPart(scene, "avatar_torso", colors.tunic, Joint::None, 0.0f,
          V(0.0f, 0.83f, 0.0f), V(0.0f), V(0.36f, 0.42f, 0.20f));
  addPart(scene, "avatar_head", colors.skin, Joint::Neck, 0.0f,
          V(0.0f, 1.04f, 0.0f), V(0.0f, 0.13f, 0.0f), V(0.22f, 0.26f, 0.22f));
  addPart(scene, "avatar_hair", colors.hair, Joint::Neck, 0.0f,
          V(0.0f, 1.04f, 0.0f), V(0.0f, 0.27f, 0.005f),
          V(0.235f, 0.05f, 0.235f));
  addPart(scene, "avatar_hair_back", colors.hair, Joint::Neck, 0.0f,
          V(0.0f, 1.04f, 0.0f), V(0.0f, 0.18f, 0.11f),
          V(0.235f, 0.16f, 0.03f));
  // A dark band across the face: shows which way the figure is looking.
  addPart(scene, "avatar_eyes", colors.eyes, Joint::Neck, 0.0f,
          V(0.0f, 1.04f, 0.0f), V(0.0f, 0.165f, -0.112f),
          V(0.15f, 0.035f, 0.01f));
}

void PlayerAvatar::addPart(Scene& scene, const std::string& name,
                           const glm::vec3& color, Joint joint, float side,
                           const glm::vec3& pivot, const glm::vec3& offset,
                           const glm::vec3& size) {
  render::Material material;
  material.color = glm::vec4(color, 1.0f);
  material.diffuse = color;
  material.shininess = 8.0f;

  omega::utils::input::ObjectGenerator in;
  in.position = glm::vec3(0.0f);
  in.shader = scene.defaultShader();
  in.textures = {texture_};
  in.material = material;
  in.size = 0.5f;  // a unit cube, scaled to `size` by the model matrix
  in.name = name;
  auto object = ObjectGenerator::box(in);
  if (!object) return;
  object->physics({.isActive = false});  // drawn only, never collides
  object->affectedByLights(scene.sceneLights());
  object->hideFrom(owner_.get());
  scene.add(object);
  parts_.push_back({object, joint, side, pivot, offset, size});
}

void PlayerAvatar::setVisible(bool visible) {
  visible_ = visible;
  for (auto& part : parts_) part.object->visible(visible);
}

void PlayerAvatar::update(float deltaTime) {
  if (!owner_ || parts_.empty()) return;

  const glm::vec3 eye = owner_->currentPosition();
  const glm::vec3 front = owner_->front();
  glm::vec3 forward(front.x, 0.0f, front.z);
  forward = glm::length(forward) > 1e-4f ? glm::normalize(forward)
                                         : glm::vec3(0.0f, 0.0f, -1.0f);
  const glm::vec3 up(0.0f, 1.0f, 0.0f);
  const glm::vec3 right = glm::normalize(glm::cross(forward, up));
  const float pitch = std::asin(std::clamp(front.y, -1.0f, 1.0f));
  const float scale = eyeHeight_ / kReferenceEyeHeight;

  // Walk cycle, driven by how far the feet actually moved.
  if (hasLast_ && deltaTime > 0.0f) {
    glm::vec3 moved = eye - lastPosition_;
    moved.y = 0.0f;
    const float distance = glm::length(moved) / scale;
    // A teleport through a doorway isn't a step.
    if (distance < 2.0f) {
      stridePhase_ += distance / kStrideLength * glm::pi<float>();
      const float target =
          std::min(1.0f, distance / deltaTime / kFullSwingSpeed);
      swingAmount_ += (target - swingAmount_) * std::min(1.0f, deltaTime * 8.0f);
    }
  }
  lastPosition_ = eye;
  hasLast_ = true;
  const float swing = kMaxSwing * swingAmount_ * std::sin(stridePhase_);

  // Feet on the floor below the eye, facing where the camera looks.
  glm::mat4 base(1.0f);
  base[0] = glm::vec4(right, 0.0f);
  base[1] = glm::vec4(up, 0.0f);
  base[2] = glm::vec4(-forward, 0.0f);
  base[3] = glm::vec4(eye - up * eyeHeight_, 1.0f);
  base = glm::scale(base, glm::vec3(scale));

  for (auto& part : parts_) {
    float angle = 0.0f;  // about the local x axis; + swings forward / up
    switch (part.joint) {
      case Joint::Hip: angle = -part.side * swing; break;
      case Joint::Shoulder: angle = part.side * swing * 0.8f; break;
      case Joint::Neck:
        angle = std::clamp(pitch, -glm::radians(45.0f), glm::radians(45.0f));
        break;
      case Joint::None: break;
    }
    glm::mat4 model = glm::translate(base, part.pivot);
    if (angle != 0.0f) {
      model = glm::rotate(model, angle, glm::vec3(1.0f, 0.0f, 0.0f));
    }
    model = glm::translate(model, part.offset);
    model = glm::scale(model, part.size);
    part.object->setModel(model);
  }
}
