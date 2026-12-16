// Rooms demo — a maze of corridors on a derelict space station.
//
// A 9 x 9 maze of corridors around a cargo hold, in the "used future" look
// of the 1979 film's freighter (textures from `generate_textures.py`). Two
// airlocks on opposite corners are a pair of doorway portals: walk into one
// and you come out of the other. The entry corridor has a monitor showing a
// camera in the cargo hold, and a washroom in a dead end has a mirror.
// You carry a flashlight (F). A soldier stands guard in the middle of the
// cargo hold, if his (bought, not in git) model has been copied in with
// `prepare_soldier.sh`. The scene comes from `rooms_scene.json`, written by
// `generate_scene.py`.

#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#include <geometry/Object.h>
#include <geometry/PlayerAvatar.h>
#include <geometry/Portal.h>
#include <geometry/PortalRenderer.h>
#include <geometry/Scene.h>
#include <render/CameraFPS.h>
#include <render/SpotLight.h>
#include <render/ScriptedCapture.h>
#include <render/Window.h>
#include <system/FileSystem.h>
#include <system/Log.h>
#include <system/System.h>
#include <utils/Loader.h>
#include <utils/ObjectGenerator.h>
#include <utils/PortalSceneLoader.h>

#include <glm/gtc/matrix_transform.hpp>

using namespace omega::geometry;
using namespace omega::render;
using namespace omega::system;
using namespace omega::utils;
using namespace omega::input;
using namespace omega;

namespace {

void printHelpBanner(bool useStencilPortals, int recursionDepth) {
  std::cout << "\n=== Rooms Demo: Deck C ========================================\n"
            << "A maze of corridors on a derelict station, around cargo hold C.\n"
            << "The power is failing: lamps flicker, damaged panels spark, red\n"
            << "alarms pulse, and between them it is dark. Keep your light on.\n"
            << "  * You start in the entry corridor; its monitor shows a camera\n"
            << "    in the cargo hold straight ahead.\n"
            << "  * Airlock 1 (north-west corner) and Airlock 2 (south-east)\n"
            << "    are joined: walk into one, come out of the other.\n"
            << "  * Somewhere in a dead end is the crew washroom, with a mirror.\n"
            << "  * Small crates can be pushed about; stacks are fixed.\n"
            << "  * A soldier stands guard in the middle of the hold.\n"
            << "\n"
            << "Movement:   WASD / mouse look  |  ESC quit\n"
            << "Flashlight: F   on/off\n"
            << "Pipeline:   P   toggle stencil <-> FBO portals\n"
            << "Depth:      1/2/3/4  max portal recursion (current: "
            << recursionDepth << ")\n"
            << "Body:       B   show/hide your body in the mirror & doorways\n"
            << "Portals:    R   toggle portal rendering entirely\n"
            << "Help:       H or F1   reprint this banner\n"
            << "\n"
            << "Starting pipeline: " << (useStencilPortals ? "stencil" : "FBO")
            << "\n"
            << "================================================================\n"
            << std::endl;
}

std::filesystem::path currentExecutableDir() {
  std::filesystem::path exePath;
#ifdef __APPLE__
  uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::vector<char> path(size);
  _NSGetExecutablePath(path.data(), &size);
  exePath = std::filesystem::canonical(path.data()).parent_path();
#else
  exePath = std::filesystem::canonical("/proc/self/exe").parent_path();
#endif
  return exePath;
}

std::filesystem::path findSceneFile(const std::filesystem::path &exeDir,
                                    const std::string &explicitPath) {
  if (!explicitPath.empty()) return std::filesystem::path(explicitPath);
  // Alongside the executable (the build copies it there), then the source
  // tree, for running from an IDE with another cwd.
  for (const auto &p : {exeDir / "rooms_scene.json",
                        exeDir.parent_path() / "Demo" / "Rooms" /
                            "rooms_scene.json"}) {
    if (std::filesystem::exists(p)) return p;
  }
  return {};
}

}  // namespace

class RoomsWindow : public Window {
 public:
  RoomsWindow(bool useStencilPortals, int initialDepth,
              const std::string &explicitScenePath)
      : Window(1280, 720),
        useStencilPortals_(useStencilPortals),
        recursionDepth_(initialDepth) {
    const auto exeDir = currentExecutableDir();

    std::filesystem::path zipPath = exeDir / "resources.zip";
    if (!std::filesystem::exists(zipPath)) {
      zipPath = exeDir.parent_path() / "Demo" / "Resources" / "resources.zip";
      if (!std::filesystem::exists(zipPath)) {
        zipPath = exeDir.parent_path() / "Demo" / "resources.zip";
      }
    }
    fs::instance()->add(zipPath.string());
    // Disk overlay, so `:/...` also resolves to files next to the binary.
    fs::instance()->add(exeDir.string());

    const auto scenePath = findSceneFile(exeDir, explicitScenePath);
    if (scenePath.empty()) {
      OMEGA_LOG_WARN("rooms-demo",
                     "No rooms_scene.json found. Window will come up empty.");
      return;
    }
    OMEGA_LOG_INFO("rooms-demo", "Loading scene: {}", scenePath.string());

    auto loader = std::make_shared<PortalSceneLoader>();
    scene_ = loader->loadFromFile(scenePath.string());
    if (!scene_) {
      OMEGA_LOG_WARN("rooms-demo", "Scene load failed.");
      return;
    }
    portalsById_ = loader->getPortals();

    const auto cameraConfig = loader->getCameraConfig();
    glm::vec3 cameraPos = cameraConfig.position;
    cameraPos.y = std::max(cameraPos.y, 1.0f);
    camera_ = std::make_shared<CameraFPS>(cameraPos,
                                          glm::vec3(0.0f, 1.0f, 0.0f),
                                          cameraConfig.yaw,
                                          cameraConfig.pitch);
    setCamera(camera_);
    camera_->setPerspective(60.0f, 1280.0f, 720.0f, 0.1f, 200.0f);

    if (auto pr = scene_->getPortalRenderer()) {
      pr->setMaxRecursionDepth(recursionDepth_);
      pr->setStencilMode(useStencilPortals_);
      pr->setEnabled(true);
    }

    scene_->add(camera_);
    scene_->setCurrentCamera(0);

    // A flashlight that follows the view. Lights are applied to objects
    // when they're added, so hand the scene its new light list.
    flashlight_ = std::make_shared<SpotLight>(SpotLightInput{
        .tracking = camera_,
        .position = cameraPos,
        .direction = camera_->front(),
        .ambient = glm::vec3(0.0f),
        .diffuse = glm::vec3(1.25f, 1.2f, 1.05f),
        .specular = glm::vec3(0.45f),
        .constant = 1.0f,
        .linear = 0.045f,
        .quadratic = 0.0075f,
        .cutOff = glm::cos(glm::radians(16.0f)),
        .outerCutOff = glm::cos(glm::radians(27.0f)),
    });
    setFlashlight(true);

    // The player's body, for the mirror and doorways (hidden from the
    // player's own view). The camera is the centre of a physics sphere of
    // radius 0.55 x its spawn height, resting on a floor collider 0.1 thick.
    avatar_ = std::make_unique<PlayerAvatar>(*scene_, camera_,
                                             cameraPos.y * 0.55f + 0.1f);

    addSoldier();
  }

  void setCapture(const ScriptedCapture::Plan &plan) { capture_.emplace(plan); }

  void process() override {
    if (scene_) scene_->process(m_deltaTime);
    if (capture_ && camera_ && capture_->update(*camera_, m_deltaTime)) {
      lastCameraPosition_.reset();  // placed, not walked
    }
    Window::process();
    walkThroughDoorways();
    if (avatar_) avatar_->update(m_deltaTime);
  }

  bool render() override {
    if (capture_) capture_->beginRender();
    if (scene_) scene_->render();
    if (capture_) capture_->endRender();
    const bool result = Window::render();
    if (capture_ && camera_ && capture_->finishFrame(*camera_, "rooms-demo")) {
      quit();
    }
    return result;
  }

  void mouseMoveEvent(float x, float y) override {
    if (capture_) return;  // keep scripted captures reproducible
    Window::mouseMoveEvent(x, y);
  }

  void keyEvent(int state, int key, int modifier, bool repeat) override {
    const bool pressed = (state == KEY_STATE_DOWN) && !repeat;
    if (pressed) {
      switch (key) {
        case KEY_ESCAPE: quit(); return;
        case KEY_H:
        case KEY_F1: printHelpBanner(isStencilActive(), recursionDepth_); return;
        case KEY_P: togglePipeline(); return;
        case KEY_1: setRecursionDepth(1); return;
        case KEY_2: setRecursionDepth(2); return;
        case KEY_3: setRecursionDepth(3); return;
        case KEY_4: setRecursionDepth(4); return;
        case KEY_R: togglePortalRendererEnabled(); return;
        case KEY_F: setFlashlight(!flashlightOn_); return;
        case KEY_B:
          if (avatar_) {
            avatar_->setVisible(!avatar_->isVisible());
            OMEGA_LOG_INFO("rooms-demo", "Player body {}",
                           avatar_->isVisible() ? "shown" : "hidden");
          }
          return;
        default: break;
      }
    }
    // WASD and the rest go to the base Window.
    Window::keyEvent(state, key, modifier, repeat);
  }

 private:
  void setFlashlight(bool on) {
    if (!scene_ || !flashlight_) return;
    auto lights = scene_->sceneLights();
    std::erase(lights, flashlight_);
    if (on) lights.push_back(flashlight_);
    scene_->lights(lights);
    if (flashlightOn_ != on) {
      OMEGA_LOG_INFO("rooms-demo", "Flashlight {}", on ? "on" : "off");
    }
    flashlightOn_ = on;
  }

  // A soldier standing guard in the middle of the cargo hold (cells 3..5 x
  // 3..5 of 4 m, so its centre is at 16, 16), facing the entry corridor and
  // in view of the hold's security camera. The model is a bought pack, kept
  // out of git; prepare_soldier.sh copies it into Resources/models/soldier/.
  void addSoldier() {
    const std::string dir = ":/models/soldier/";
    const std::string model = dir + "MS_StandingPose.FBX";
    if (fs::instance()->data(model).size() == 0) {  // zip or disk
      OMEGA_LOG_INFO("rooms-demo",
                     "No soldier: run Demo/Rooms/prepare_soldier.sh to add him");
      return;
    }

    PosedModelOptions options;
    // His hands hold the rifle at the low ready, so drop its slung copy.
    // The eye shells are transparent, which the core shader can't draw.
    options.skipMeshes = {"MS_FNSCAR_HARNESSED", "MS_OuterEye_L",
                          "MS_OuterEye_R"};
    // The pose was saved with a grin; keep the face rig at rest, and since
    // even that shows teeth, close the lips and let the smile drop (cm, in
    // the rest pose: y up, z out of the face; his right is -x).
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
    // above the brow and ears and lower at the back (rest pose, cm: brows
    // at y 178, ears below 176, forehead at z 19, back of the head at
    // z -2). The forehead's bulge arches the front edge a little.
    options.shells = {{.sourceMesh = "MS_Head",
                       .name = "soldier_helmet",
                       .plane = glm::vec4(0.0f, 1.0f, -0.25f, -174.9f),
                       .thickness = 2.0f,
                       .color = glm::vec3(0.24f, 0.26f, 0.2f)}};
    auto textures = [&](const std::string &part) {
      return MaterialTextures{dir + part + "_diffuse.jpg",
                              dir + part + "_specular.jpg"};
    };
    options.materialTextures = {
        {"MS_Skin_MAT", textures("skin")},
        {"MS_Clothing_MAT", textures("clothing")},
        {"Accessories_MAT", textures("accessories")},
        {"FNSCAR_MAT", textures("scar")},
        {"BERETTA_MAT", textures("px4")},
    };
    auto soldier = Loader::loadModelPosed(model, options);
    if (!soldier || soldier->meshes.empty()) {
      OMEGA_LOG_WARN("rooms-demo", "Soldier model failed to load");
      return;
    }

    const glm::vec3 feet(16.0f, 0.0f, 16.0f);
    constexpr float kHeight = 1.8f;      // metres
    constexpr float kModelHeight = 187.0f;  // the file is in centimetres
    // He faces +Z in the file; turn him to face -X, down the entry corridor.
    const glm::mat4 placement =
        glm::translate(glm::mat4(1.0f), feet) *
        glm::rotate(glm::mat4(1.0f), glm::radians(-90.0f),
                    glm::vec3(0.0f, 1.0f, 0.0f)) *
        glm::scale(glm::mat4(1.0f), glm::vec3(kHeight / kModelHeight));
    for (auto &part : soldier->meshes) {
      part->setModel(placement);
      part->setShader(scene_->defaultShader());
      part->physics({.isActive = false});  // drawn only; the box below collides
    }

    // An invisible static box so the player can't walk through him.
    omega::utils::input::ObjectGenerator box;
    box.matrix = glm::translate(glm::mat4(1.0f),
                                feet + glm::vec3(0.0f, kHeight / 2, 0.0f)) *
                 glm::scale(glm::mat4(1.0f), glm::vec3(0.6f, kHeight, 0.6f));
    box.shader = scene_->defaultShader();
    box.size = 0.5f;  // a unit cube, sized by the matrix
    box.name = "soldier_collider";
    if (auto collider = ObjectGenerator::box(box)) {
      collider->visible(false);
      collider->physics({.bodyType = omega::physics::BodyType::STATIC,
                         .colliderType = omega::physics::ColliderType::BOX,
                         .boundingBox = glm::vec3(0.5f)});
      soldier->meshes.push_back(collider);
    }

    scene_->add(soldier);
    scene_->prepare(soldier);
    OMEGA_LOG_INFO("rooms-demo", "Soldier placed in the cargo hold ({} parts)",
                   soldier->meshes.size() - 1);
  }

  void togglePipeline() {
    auto pr = scene_ ? scene_->getPortalRenderer() : nullptr;
    if (!pr) return;
    const bool now = !pr->isStencilMode();
    pr->setStencilMode(now);
    useStencilPortals_ = now;
    OMEGA_LOG_INFO("rooms-demo", "Portal pipeline -> {}",
                   now ? "stencil" : "FBO");
  }

  void setRecursionDepth(int depth) {
    auto pr = scene_ ? scene_->getPortalRenderer() : nullptr;
    if (!pr) return;
    recursionDepth_ = depth;
    pr->setMaxRecursionDepth(depth);
    OMEGA_LOG_INFO("rooms-demo", "Max portal recursion depth -> {}", depth);
  }

  void togglePortalRendererEnabled() {
    auto pr = scene_ ? scene_->getPortalRenderer() : nullptr;
    if (!pr) return;
    const bool now = !pr->isEnabled();
    pr->setEnabled(now);
    OMEGA_LOG_INFO("rooms-demo", "PortalRenderer enabled = {}", now);
  }

  // Teleport the player when they walk through a doorway (and stop them at
  // the mirror).
  void walkThroughDoorways() {
    auto pr = scene_ ? scene_->getPortalRenderer() : nullptr;
    if (!pr || !camera_) return;
    if (lastCameraPosition_) {
      if (auto crossed =
              pr->carryThroughPortals(*camera_, *lastCameraPosition_)) {
        for (const auto &[id, p] : portalsById_) {
          if (p == crossed) {
            OMEGA_LOG_INFO("rooms-demo", "Walked through '{}'", id);
            break;
          }
        }
      }
    }
    // Read after the check: a crossing has just moved the camera.
    lastCameraPosition_ = camera_->currentPosition();
  }

  bool isStencilActive() const {
    auto pr = scene_ ? scene_->getPortalRenderer() : nullptr;
    return pr ? pr->isStencilMode() : useStencilPortals_;
  }

  std::shared_ptr<Scene> scene_;
  std::shared_ptr<CameraFPS> camera_;
  std::map<std::string, std::shared_ptr<Portal>> portalsById_;
  std::unique_ptr<PlayerAvatar> avatar_;
  std::optional<ScriptedCapture> capture_;
  std::optional<glm::vec3> lastCameraPosition_;
  std::shared_ptr<Light> flashlight_;
  bool flashlightOn_{false};

  bool useStencilPortals_{false};
  int recursionDepth_{2};
};

int main(int argc, char *argv[]) {
  OSystem::init();

  bool useStencilPortals = false;
  int initialDepth = 2;
  std::string explicitScenePath;
  ScriptedCapture::Plan capture;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--stencil-portals" || a == "-s") {
      useStencilPortals = true;
    } else if (a == "--fbo-portals") {
      useStencilPortals = false;
    } else if (a == "--scene" && i + 1 < argc) {
      explicitScenePath = argv[++i];
    } else if (a == "--depth" && i + 1 < argc) {
      initialDepth = std::max(1, std::atoi(argv[++i]));
    } else if (ScriptedCapture::parseArg(argc, argv, i, capture)) {
      continue;
    } else if (a == "--help" || a == "-h") {
      std::cout << "Usage: Rooms [--stencil-portals|-s] [--fbo-portals] "
                   "[--scene <path>] [--depth N]\n"
                << ScriptedCapture::usage()
                << "Runtime hotkeys are printed when the demo starts; press "
                   "H or F1 in-game to re-print them.\n";
      return 0;
    }
  }

  auto window = std::make_shared<RoomsWindow>(useStencilPortals, initialDepth,
                                              explicitScenePath);
  Window::setInstance(window);
  if (!capture.path.empty()) window->setCapture(capture);

  printHelpBanner(useStencilPortals, initialDepth);

  while (window->isRuning()) {
    window->process();
    window->clear();
    window->render();
    window->swap();
  }

  return 0;
}
