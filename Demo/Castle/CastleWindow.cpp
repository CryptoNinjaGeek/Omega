#include "CastleWindow.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <vector>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#include <geometry/PortalRenderer.h>
#include <system/FileSystem.h>
#include <system/Log.h>
#include <utils/PortalSceneLoader.h>

using omega::geometry::Portal;
using omega::geometry::Scene;
using omega::render::CameraFPS;
using omega::render::Window;
using omega::utils::PortalSceneLoader;

namespace omega::demo::castle {

namespace {

// Executable directory resolution. The Portal demo ships a similar helper;
// the Castle demo re-implements it locally rather than linking against it
// so the two demos stay independent and editable without cross-demo
// refactors.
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
  if (!explicitPath.empty()) {
    return std::filesystem::path(explicitPath);
  }
  const char *candidates[] = {
      "castle_labyrinth.json",
      // Useful during iteration — lets the same binary run a stub scene
      // if the big labyrinth file is still being authored.
      "castle_scene.json",
  };
  for (const char *name : candidates) {
    auto p = exeDir / name;
    if (std::filesystem::exists(p)) return p;
  }
  const auto sourceDir = exeDir.parent_path() / "Demo" / "Castle";
  for (const char *name : candidates) {
    auto p = sourceDir / name;
    if (std::filesystem::exists(p)) return p;
  }
  return {};
}

void printHelpBanner(bool useStencilPortals, int recursionDepth) {
  OMEGA_LOG_INFO("castle-demo",
                 "=== Castle Labyrinth POC ==============================\n"
                 "Movement:   WASD / mouse look  |  ESC quit\n"
                 "Pipeline:   P   toggle stencil <-> FBO\n"
                 "Depth:      1/2/3/4  max portal recursion (cur: {})\n"
                 "Doors:      walk through any open doorway into the next room\n"
                 "            O   cycle & toggle a closed sliding door\n"
                 "Start room: free-standing mirror (dirty glass) and a\n"
                 "            security monitor on the west wall (cracked)\n"
                 "Body:       B   show/hide your body in mirrors & screens\n"
                 "Portals:    R   toggle portal rendering entirely\n"
                 "Stats:      L   log last-frame cull/draw counters\n"
                 "Help:       H or F1   reprint this banner\n"
                 "Pipeline at boot: {}",
                 recursionDepth,
                 useStencilPortals ? "stencil (1.4 B)" : "FBO (1.4 A)");
}

}  // namespace

CastleWindow::CastleWindow(bool useStencilPortals,
                           int initialDepth,
                           const std::string &explicitScenePath)
    : Window(1280, 720),
      useStencilPortals_(useStencilPortals),
      recursionDepth_(initialDepth) {
  const auto exeDir = currentExecutableDir();

  // 1. Mount resources.zip for stock textures / shaders that the rest of
  //    the engine references via `:/textures/...`.
  std::filesystem::path zipPath = exeDir / "resources.zip";
  if (!std::filesystem::exists(zipPath)) {
    zipPath = exeDir.parent_path() / "Demo" / "Resources" / "resources.zip";
    if (!std::filesystem::exists(zipPath)) {
      zipPath = exeDir.parent_path() / "Demo" / "resources.zip";
    }
  }
  fs::instance()->add(zipPath.string());

  // 2. Register the executable dir as an additional disk-overlay root.
  //    This is the Phase-2-demo leg of FileSystem's disk overlay: it lets
  //    the scene JSON reference `:/castle/textures/wall_stone.png` and
  //    resolve to `<exeDir>/castle/textures/wall_stone.png` regardless of
  //    process cwd. Without this the texture lookup only worked when the
  //    binary was launched from inside `bin/`.
  fs::instance()->add(exeDir.string());

  const auto scenePath = findSceneFile(exeDir, explicitScenePath);
  if (scenePath.empty()) {
    OMEGA_LOG_WARN("castle-demo",
                   "No scene JSON found (looked for castle_labyrinth.json, "
                   "castle_scene.json). Window will come up empty.");
    return;
  }
  OMEGA_LOG_INFO("castle-demo", "Loading scene: {}", scenePath.string());

  auto loader = std::make_shared<PortalSceneLoader>();
  scene_ = loader->loadFromFile(scenePath.string());
  if (!scene_) {
    OMEGA_LOG_WARN("castle-demo", "Scene load failed.");
    return;
  }

  portalsById_ = loader->getPortals();

  const auto cameraConfig = loader->getCameraConfig();
  glm::vec3 cameraPos = cameraConfig.position;
  // Keep the camera above the floor no matter what the JSON says.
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

  // The player's own body: hidden from the player's view, seen in the
  // mirrors, through doorways and on the security monitor. The camera
  // rests 1.2 above the floor (its physics sphere's radius plus the floor
  // collider's thickness).
  avatar_ = std::make_unique<omega::geometry::PlayerAvatar>(*scene_, camera_,
                                                            1.2f);

  printHelpBanner(useStencilPortals_, recursionDepth_);
}

void CastleWindow::process() {
  if (scene_) scene_->process(m_deltaTime);
  if (capture_) advanceCapture();
  Window::process();
  carryThroughDoorways();
  if (avatar_) avatar_->update(m_deltaTime);
}

void CastleWindow::mouseMoveEvent(float x, float y) {
  if (capture_) return;
  Window::mouseMoveEvent(x, y);
}

void CastleWindow::advanceCapture() {
  if (!camera_) return;
  if (!capturePosed_) {
    const glm::vec3 delta = capture_->position - camera_->currentPosition();
    camera_->applyRigidTransform(glm::translate(glm::mat4(1.0f), delta));
    camera_->setOrientation(capture_->yaw, capture_->pitch);
    lastCameraPosition_.reset();
    capturePosed_ = true;
    return;
  }
  captureElapsed_ += m_deltaTime;
  if (captureElapsed_ < capture_->walkSeconds) {
    camera_->processKeyboard(omega::render::FORWARD, m_deltaTime);
  } else if (captureElapsed_ > capture_->walkSeconds + 0.75f) {
    captureNow_ = true;  // settled: save after this frame renders
  }
}

void CastleWindow::saveFrame(const std::string &path) const {
  GLint vp[4];
  glGetIntegerv(GL_VIEWPORT, vp);
  const int w = vp[2], h = vp[3];
  std::vector<unsigned char> pixels(static_cast<size_t>(w) * h * 4);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, w, h, GL_BGRA, GL_UNSIGNED_BYTE, pixels.data());

  // Uncompressed 32-bit TGA, rows bottom-up — exactly what GL returns.
  unsigned char header[18] = {};
  header[2] = 2;
  header[12] = w & 0xFF; header[13] = (w >> 8) & 0xFF;
  header[14] = h & 0xFF; header[15] = (h >> 8) & 0xFF;
  header[16] = 32;
  header[17] = 8;
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char *>(header), sizeof header);
  out.write(reinterpret_cast<const char *>(pixels.data()),
            static_cast<std::streamsize>(pixels.size()));
  OMEGA_LOG_INFO("castle-demo", "Saved {}x{} capture to {}", w, h, path);
}

void CastleWindow::carryThroughDoorways() {
  auto pr = scene_ ? scene_->getPortalRenderer() : nullptr;
  if (!pr || !camera_) return;

  if (lastCameraPosition_) {
    if (auto crossed = pr->carryThroughPortals(*camera_, *lastCameraPosition_)) {
      for (const auto &[id, p] : portalsById_) {
        if (p == crossed) {
          OMEGA_LOG_INFO("castle-demo", "Walked through '{}'", id);
          break;
        }
      }
    }
  }
  // Read after the check: a crossing has just moved the camera.
  lastCameraPosition_ = camera_->currentPosition();
}

bool CastleWindow::render() {
  // While capturing, time the scene render itself (waiting for the GPU on
  // both sides, so vsync doesn't count) over the frames after the walk.
  const bool timeIt = capture_ && capturePosed_ &&
                      captureElapsed_ > capture_->walkSeconds;
  std::chrono::steady_clock::time_point start;
  if (timeIt) {
    glFinish();
    start = std::chrono::steady_clock::now();
  }
  if (scene_) scene_->render();
  if (timeIt) {
    glFinish();
    captureRenderSeconds_ += std::chrono::duration<double>(
        std::chrono::steady_clock::now() - start).count();
    ++captureRenderFrames_;
  }
  const bool result = Window::render();
  if (captureNow_) {
    const glm::vec3 p = camera_->currentPosition();
    const glm::vec3 f = camera_->front();
    OMEGA_LOG_INFO("castle-demo", "Capture camera at ({:.2f}, {:.2f}, {:.2f}) facing ({:.2f}, {:.2f}, {:.2f})",
                   p.x, p.y, p.z, f.x, f.y, f.z);
    if (captureRenderFrames_ > 0) {
      OMEGA_LOG_INFO("castle-demo", "Scene render took {:.2f} ms per frame (average of {} frames)",
                     1000.0 * captureRenderSeconds_ / captureRenderFrames_,
                     captureRenderFrames_);
    }
    saveFrame(capture_->path);
    quit();
  }
  return result;
}

void CastleWindow::keyEvent(int state, int key, int modifier, bool repeat) {
  using namespace omega::input;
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
      case KEY_O: cycleClosedDoor(); return;
      case KEY_R: togglePortalRendererEnabled(); return;
      case KEY_L: logRenderStats(); return;
      case KEY_B:
        if (avatar_) {
          avatar_->setVisible(!avatar_->isVisible());
          OMEGA_LOG_INFO("castle-demo", "Player body {}",
                         avatar_->isVisible() ? "shown" : "hidden");
        }
        return;
      default: break;
    }
  }
  Window::keyEvent(state, key, modifier, repeat);
}

void CastleWindow::togglePipeline() {
  auto pr = scene_ ? scene_->getPortalRenderer() : nullptr;
  if (!pr) return;
  const bool now = !pr->isStencilMode();
  pr->setStencilMode(now);
  useStencilPortals_ = now;
  OMEGA_LOG_INFO("castle-demo", "Portal pipeline -> {}",
                 now ? "stencil (1.4 B)" : "FBO (1.4 A)");
}

void CastleWindow::setRecursionDepth(int depth) {
  auto pr = scene_ ? scene_->getPortalRenderer() : nullptr;
  if (!pr) return;
  recursionDepth_ = depth;
  pr->setMaxRecursionDepth(depth);
  OMEGA_LOG_INFO("castle-demo", "Max portal recursion depth -> {}", depth);
}

void CastleWindow::togglePortalRendererEnabled() {
  auto pr = scene_ ? scene_->getPortalRenderer() : nullptr;
  if (!pr) return;
  const bool now = !pr->isEnabled();
  pr->setEnabled(now);
  OMEGA_LOG_INFO("castle-demo", "PortalRenderer enabled = {}", now);
}

void CastleWindow::cycleClosedDoor() {
  // Collect the "closed" doors by id prefix. We don't cache this list
  // because the JSON is authored with stable ids and reloading is a
  // rebuild — O(n) on a handful of ids each keypress is fine.
  std::vector<std::string> closed;
  closed.reserve(portalsById_.size());
  for (const auto &[id, _] : portalsById_) {
    if (id.rfind("closed_", 0) == 0) closed.push_back(id);
  }
  std::sort(closed.begin(), closed.end());
  if (closed.empty()) {
    OMEGA_LOG_WARN("castle-demo",
                   "No portals with id prefix 'closed_' in this scene.");
    return;
  }
  const auto &id = closed[closedDoorIndex_ % closed.size()];
  if (auto p = portal(id)) {
    const bool now = !p->isOpen();
    p->setOpen(now);
    OMEGA_LOG_INFO("castle-demo", "Portal '{}' open = {}", id, now);
  }
  closedDoorIndex_ = (closedDoorIndex_ + 1) % closed.size();
}

void CastleWindow::logRenderStats() {
  if (!scene_) return;
  const auto &s = scene_->lastRenderStats();
  OMEGA_LOG_INFO(
      "castle-demo",
      "stats: considered={} drawn={} culledFrustum={} drawnNoBounds={} "
      "clippingActive={}",
      s.considered, s.drawn, s.culledFrustum, s.drawnNoBounds,
      s.clippingActive ? "yes" : "no");
}

std::shared_ptr<Portal> CastleWindow::portal(const std::string &id) const {
  auto it = portalsById_.find(id);
  if (it == portalsById_.end()) return nullptr;
  return it->second;
}

bool CastleWindow::isStencilActive() const {
  auto pr = scene_ ? scene_->getPortalRenderer() : nullptr;
  return pr ? pr->isStencilMode() : useStencilPortals_;
}

}  // namespace omega::demo::castle
