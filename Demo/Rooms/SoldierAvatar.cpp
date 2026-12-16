#include "SoldierAvatar.h"

#include <geometry/Scene.h>
#include <render/Camera.h>
#include <render/Shader.h>
#include <system/FileSystem.h>
#include <system/Log.h>
#include <utils/Loader.h>
#include <utils/TwoBoneIK.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <set>
#include <string>

using namespace omega;
using namespace omega::geometry;

namespace {

const std::string kDir = ":/models/soldier/";

// How he holds the rifle, in the model's space (centimetres, facing +z,
// y up, his right is -x), for a level aim. The grip sits low in front of
// his chest, right of his eyes, so from them the barrel runs out ahead
// below the line of sight, turned in a little towards where he looks. He
// turns his shoulders (left one forward), as one does holding a rifle, so
// his left hand reaches the handguard, a little nearer the body than in
// the file's pose.
const glm::vec3 kGripFromEye{-24.0f, -37.0f, 11.0f};
constexpr float kRifleTurnIn = 5.5f;    // degrees
constexpr float kShoulderTurn = 36.0f;  // degrees
constexpr float kLeftHandBack = 16.0f;  // cm along the barrel
constexpr float kMaxAimPitch = 55.0f;   // degrees, up or down
constexpr float kMaxHeadPitch = 40.0f;

// The walk clip covers this many metres per loop at the model's own size.
constexpr float kStrideMetres = 1.8f;
constexpr float kFullWalkSpeed = 0.8f;  // m/s at which the walk fully blends in

// Parts the owner's own view leaves out (the camera is inside his head).
const std::set<std::string> kHeadParts{
    "MS_Head", "soldier_helmet", "MS_Eye_L", "MS_Eye_R",
    "MS_TeethGums_Bottom", "MS_TeethGums_Top", "MS_Tongue"};

utils::PosedModelOptions soldierOptions() {
  utils::PosedModelOptions options;
  // The slung rifle copy is replaced by the one in his hands; the eye
  // shells are transparent, which the core shader can't draw.
  options.skipMeshes = {"MS_FNSCAR_HARNESSED", "MS_OuterEye_L", "MS_OuterEye_R"};
  // The face rig was saved with a grin; keep it at rest, and since even
  // that shows teeth, close the lips and let the smile drop (cm, in the
  // rest pose: y up, z out of the face; his right is -x).
  options.restPoseBelow = {"MS_Head"};
  for (const char *side : {"R", "L"}) {
    const std::string s = side;
    const float in = s == "R" ? 1.0f : -1.0f;  // towards the middle
    options.restPoseNudges["MS_" + s + "Lips_Bottom_Mid"] = {0.0f, 1.0f, 0.15f};
    options.restPoseNudges["MS_" + s + "Lips_Top_Mid"] = {0.0f, -0.25f, 0.0f};
    options.restPoseNudges["MS_" + s + "Mouth_Corner"] = {0.3f * in, -0.35f, 0.0f};
    options.restPoseNudges["MS_" + s + "Cheek_Nasolabial"] = {0.0f, -0.3f, 0.0f};
    options.restPoseNudges["MS_" + s + "Cheek_MID"] = {0.0f, -0.2f, 0.0f};
    options.restPoseNudges["MS_" + s + "Cheek_IN"] = {0.0f, -0.2f, 0.0f};
    // A slight frown and narrower eyes.
    options.restPoseNudges["MS_" + s + "EyeBrow_IN"] = {0.1f * in, -0.3f, 0.0f};
    options.restPoseNudges["MS_" + s + "Eyelid_Top"] = {0.0f, -0.15f, 0.0f};
  }
  options.restPoseNudges["MS_Lips_Bottom_Center"] = {0.0f, 1.1f, 0.15f};
  options.restPoseNudges["MS_Lips_Top_Center"] = {0.0f, -0.25f, 0.0f};
  // The pack has no headgear: grow a high-cut helmet from his scalp, cut
  // above the brow and ears and lower at the back (rest pose, cm: brows at
  // y 178, ears below 176, forehead at z 19, back of the head at z -2).
  options.shells = {{.sourceMesh = "MS_Head",
                     .name = "soldier_helmet",
                     .plane = glm::vec4(0.0f, 1.0f, -0.25f, -174.9f),
                     .thickness = 2.0f,
                     .color = glm::vec3(0.24f, 0.26f, 0.2f)}};
  auto textures = [](const std::string &part) {
    return utils::MaterialTextures{kDir + part + "_diffuse.jpg",
                                   kDir + part + "_specular.jpg"};
  };
  options.materialTextures = {
      {"MS_Skin_MAT", textures("skin")},
      {"MS_Clothing_MAT", textures("clothing")},
      {"Accessories_MAT", textures("accessories")},
      {"FNSCAR_MAT", textures("scar")},
      {"BERETTA_MAT", textures("px4")},
  };
  return options;
}

glm::vec3 positionOf(const glm::mat4 &m) { return glm::vec3(m[3]); }

}  // namespace

std::unique_ptr<SoldierAvatar> SoldierAvatar::create(
    Scene &scene, std::shared_ptr<render::Camera> owner, float eyeHeight) {
  const std::string file = kDir + "MS_StandingPose.FBX";
  if (fs::instance()->data(file).size() == 0) {  // zip or disk
    OMEGA_LOG_INFO("rooms-demo",
                   "No soldier: run Demo/Rooms/prepare_soldier.sh to add him");
    return nullptr;
  }

  auto shader = render::Shader::fromFile(4, 2, ":/shaders/skinned.vs",
                                         ":/shaders/core.fs");
  if (!shader || !shader->isValid()) {
    OMEGA_LOG_ERROR("rooms-demo", "Skinning shader failed to build");
    return nullptr;
  }
  // The scene's lighting settings live in its own shader.
  if (auto core = scene.defaultShader())
    for (const char *name : {"ambient", "fogColor", "fogDensity", "texture1"})
      shader->copyUniform(*core, name);

  auto model = SkinnedModel::load(file, soldierOptions(), shader);
  if (!model) return nullptr;

  std::unique_ptr<SoldierAvatar> avatar(new SoldierAvatar());
  avatar->owner_ = std::move(owner);
  avatar->model_ = model;
  avatar->eyeHeight_ = eyeHeight;

  auto bone = [&](const char *name) {
    const int index = model->boneIndex(name);
    if (index < 0) OMEGA_LOG_ERROR("rooms-demo", "Soldier has no bone {}", name);
    return index;
  };
  Bones &b = avatar->bones_;
  b = {.spine = {bone("MS_Spine2"), bone("MS_Spine3"), bone("MS_Spine4")},
       .neck1 = bone("MS_Neck1"),
       .neck2 = bone("MS_Neck2"),
       .head = bone("MS_Head"),
       .upperarm = {bone("MS_RUpperarm"), bone("MS_LUpperarm")},
       .forearm = {bone("MS_RForearm1"), bone("MS_LForearm1")},
       .palm = {bone("MS_RPalm"), bone("MS_LPalm")},
       .rifle = bone("Fnscar_Armed_Global_Ctrl"),
       .grip = bone("Fnscar_Grip_Root_jnt_NOTSKINNED_DUMMY_NODE001")};
  for (int index : {b.spine[0], b.spine[1], b.spine[2], b.neck1, b.neck2, b.head,
                    b.upperarm[0], b.upperarm[1], b.forearm[0], b.forearm[1],
                    b.palm[0], b.palm[1], b.rifle, b.grip})
    if (index < 0) return nullptr;

  // The file's pose has his hands on the rifle: keep how they hold it.
  const auto &bones = model->bones();
  const glm::mat4 grip = bones[b.grip].rest;
  for (int side = 0; side < 2; ++side)
    avatar->gripToPalm_[side] = glm::inverse(grip) * bones[b.palm[side]].rest;
  avatar->gripToRifle_ = glm::inverse(grip) * bones[b.rifle].rest;
  avatar->eyeRest_ = 0.5f * (positionOf(bones[bone("MS_LEye")].rest) +
                             positionOf(bones[bone("MS_REye")].rest));
  avatar->neckRest_ = positionOf(bones[b.neck1].rest);
  avatar->scale_ = eyeHeight / avatar->eyeRest_.y;

  avatar->walk_ = AnimationClip::load(kDir + "WalkAnimation.FBX", *model);
  if (avatar->walk_) {
    // The walk carries a rifle its own way: the arms (and fingers) keep
    // this file's grip and are bent to the rifle below.
    avatar->walk_->exclude(*model, "MS_RUpperarm");
    avatar->walk_->exclude(*model, "MS_LUpperarm");
  } else {
    OMEGA_LOG_WARN("rooms-demo", "No walk animation; the soldier will glide");
  }

  for (const auto &part : model->parts())
    if (kHeadParts.contains(part.name)) part.object->hideFrom(avatar->owner_.get());

  scene.add(model->node());
  scene.prepare(model->node());
  avatar->update(0.0f);
  OMEGA_LOG_INFO("rooms-demo", "The player is a soldier ({} parts, {:.2f} m tall)",
                 model->parts().size(), avatar->scale_ * 187.0f);
  return avatar;
}

void SoldierAvatar::setVisible(bool visible) {
  visible_ = visible;
  for (const auto &part : model_->parts()) part.object->visible(visible);
}

void SoldierAvatar::rotateAbout(std::vector<BoneTransform> &pose,
                                std::vector<glm::mat4> &globals, int bone,
                                const glm::quat &rotation) {
  const glm::vec3 p = positionOf(globals[bone]);
  const glm::mat4 turned = glm::translate(glm::mat4(1.0f), p) *
                           glm::mat4_cast(rotation) *
                           glm::translate(glm::mat4(1.0f), -p) * globals[bone];
  pose[bone] = model_->localFor(globals, bone, turned);
  globals = model_->globals(pose);
}

glm::vec3 SoldierAvatar::pose(float pitch) {
  auto pose = model_->restPose();
  if (walk_) walk_->blendInto(pose, walkTime_, walkWeight_);
  auto g = model_->globals(pose);

  // Where the rifle goes: below his eyes, which ride on his neck (so it
  // bobs a little as he walks), tipped up or down with the view.
  const glm::vec3 eye = positionOf(g[bones_.neck1]) + (eyeRest_ - neckRest_);
  const float aim = glm::radians(std::clamp(pitch, -kMaxAimPitch, kMaxAimPitch));
  const glm::quat tilt = glm::angleAxis(-aim, glm::vec3(1.0f, 0.0f, 0.0f));
  glm::mat4 grip = glm::mat4_cast(
      tilt * glm::angleAxis(glm::radians(kRifleTurnIn), glm::vec3(0.0f, 1.0f, 0.0f)));
  // The grip's axes: x down the barrel, y up, z to his right.
  grip = grip * glm::mat4(glm::vec4(0, 0, 1, 0), glm::vec4(0, 1, 0, 0),
                          glm::vec4(-1, 0, 0, 0), glm::vec4(0, 0, 0, 1));
  grip[3] = glm::vec4(eye + tilt * kGripFromEye, 1.0f);

  // Turn the shoulders (spread over the spine), and the neck back so he
  // still looks ahead; then nod with the view.
  const glm::vec3 up(0.0f, 1.0f, 0.0f), right(1.0f, 0.0f, 0.0f);
  const float turn = glm::radians(kShoulderTurn);
  for (int s : bones_.spine)
    rotateAbout(pose, g, s, glm::angleAxis(-turn / 3.0f, up));
  rotateAbout(pose, g, bones_.neck1, glm::angleAxis(turn, up));
  const float nod = glm::radians(std::clamp(pitch, -kMaxHeadPitch, kMaxHeadPitch));
  rotateAbout(pose, g, bones_.neck2, glm::angleAxis(-0.4f * nod, right));
  rotateAbout(pose, g, bones_.head, glm::angleAxis(-0.6f * nod, right));

  // Bend each arm so its hand lands where it holds the rifle.
  for (int side = 0; side < 2; ++side) {
    glm::mat4 hand = grip;
    if (side == 1)
      hand = glm::translate(hand, glm::vec3(-kLeftHandBack, 0.0f, 0.0f));
    hand = hand * gripToPalm_[side];

    const glm::vec3 shoulder = positionOf(g[bones_.upperarm[side]]);
    const float outward = side == 0 ? -1.0f : 1.0f;
    const glm::vec3 pole = shoulder + glm::vec3(30.0f * outward, -40.0f, -10.0f);
    const auto ik = utils::solveTwoBoneIK(
        shoulder, positionOf(g[bones_.forearm[side]]), positionOf(g[bones_.palm[side]]),
        positionOf(hand), pole);
    if (!ik.reached && !warnedReach_[side]) {
      OMEGA_LOG_WARN("rooms-demo", "Soldier's {} hand can't reach the rifle",
                     side == 0 ? "right" : "left");
      warnedReach_[side] = true;
    }
    rotateAbout(pose, g, bones_.upperarm[side], ik.root);
    rotateAbout(pose, g, bones_.forearm[side], ik.middle);
    glm::mat4 palm = hand;
    palm[3] = g[bones_.palm[side]][3];  // where the arm actually reached
    pose[bones_.palm[side]] = model_->localFor(g, bones_.palm[side], palm);
    g = model_->globals(pose);
  }

  // The rifle sits where it was aimed, whether or not the hands got there.
  pose[bones_.rifle] = model_->localFor(g, bones_.rifle, grip * gripToRifle_);
  g = model_->globals(pose);
  model_->setPose(g);
  return eye;
}

void SoldierAvatar::update(float deltaTime) {
  if (!owner_ || !model_) return;

  const glm::vec3 eye = owner_->currentPosition();
  const glm::vec3 front = owner_->front();
  glm::vec3 forward(front.x, 0.0f, front.z);
  forward = glm::length(forward) > 1e-4f ? glm::normalize(forward)
                                         : glm::vec3(0.0f, 0.0f, -1.0f);
  const float pitch = glm::degrees(std::asin(std::clamp(front.y, -1.0f, 1.0f)));

  // Walk at the pace the camera moves; backwards when it backs up.
  if (hasLast_ && deltaTime > 0.0f) {
    glm::vec3 moved = eye - lastPosition_;
    moved.y = 0.0f;
    const float distance = glm::length(moved);
    if (distance < 2.0f) {  // a step through a doorway isn't a teleport
      const float speed = distance / deltaTime;
      const float target = std::min(1.0f, speed / kFullWalkSpeed);
      walkWeight_ += (target - walkWeight_) * std::min(1.0f, deltaTime * 6.0f);
      if (walk_ && distance > 1e-5f) {
        const float direction = glm::dot(moved / distance, forward) < -0.3f ? -1.0f : 1.0f;
        const float loopsPerSecond = speed / (kStrideMetres * scale_);
        walkTime_ += direction * deltaTime * loopsPerSecond * walk_->duration();
      }
    }
  }
  lastPosition_ = eye;
  hasLast_ = true;

  const glm::vec3 eyes = pose(pitch);

  // Keep the point between his eyes under the camera. It's low-passed so
  // the walk's sway rocks his body, not his feet, while still following
  // the walk's lean.
  const glm::vec2 target(eyes.x, eyes.z);
  if (!hasAnchor_ || deltaTime <= 0.0f) {
    anchor_ = target;
    hasAnchor_ = true;
  } else {
    anchor_ += (target - anchor_) * std::min(1.0f, deltaTime * 2.0f);
  }

  const glm::vec3 up(0.0f, 1.0f, 0.0f);
  glm::mat4 world(1.0f);
  world[0] = glm::vec4(glm::cross(up, forward), 0.0f);  // his left (+x)
  world[1] = glm::vec4(up, 0.0f);
  world[2] = glm::vec4(forward, 0.0f);                  // he faces +z
  world[3] = glm::vec4(eye - up * eyeHeight_, 1.0f);    // feet on the floor
  world = glm::scale(world, glm::vec3(scale_));
  world = glm::translate(world, -glm::vec3(anchor_.x, 0.0f, anchor_.y));
  model_->setModelMatrix(world);
}
