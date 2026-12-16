#include <render/ScriptedCapture.h>
#include <render/Camera.h>
#include <system/Log.h>
#include <glad/glad.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>

using namespace omega::render;

namespace {
// Frames rendered after the walk before saving: lets physics settle and
// gives the render timing enough samples.
constexpr float kSettleSeconds = 0.75f;
}  // namespace

bool ScriptedCapture::parseArg(int argc, char* argv[], int& i, Plan& plan) {
  const std::string a = argv[i];
  if (i + 1 >= argc) return false;
  if (a == "--capture") {
    plan.path = argv[++i];
  } else if (a == "--pose") {
    float v[5] = {plan.position.x, plan.position.y, plan.position.z,
                  plan.yaw, plan.pitch};
    std::sscanf(argv[++i], "%f,%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3],
                &v[4]);
    plan.position = {v[0], v[1], v[2]};
    plan.yaw = v[3];
    plan.pitch = v[4];
  } else if (a == "--walk") {
    plan.walkSeconds = static_cast<float>(std::atof(argv[++i]));
  } else if (a == "--frames") {
    plan.frames = std::max(1, std::atoi(argv[++i]));
  } else if (a == "--interval") {
    plan.intervalSeconds =
        std::max(0.0f, static_cast<float>(std::atof(argv[++i])));
  } else {
    return false;
  }
  return true;
}

const char* ScriptedCapture::usage() {
  return "  --capture out.tga        render one frame, save it as TGA, quit\n"
         "  --pose x,y,z,yaw,pitch   where the capture camera stands/looks\n"
         "  --walk seconds           walk forward this long first\n"
         "  --frames N               save N frames (out_000.tga ...)\n"
         "  --interval seconds       time between those frames (0.1)\n";
}

bool ScriptedCapture::update(Camera& camera, float deltaTime) {
  if (!posed_) {
    const glm::vec3 delta = plan_.position - camera.currentPosition();
    camera.applyRigidTransform(glm::translate(glm::mat4(1.0f), delta));
    camera.setOrientation(plan_.yaw, plan_.pitch);
    posed_ = true;
    return true;
  }
  elapsed_ += deltaTime;
  if (elapsed_ < plan_.walkSeconds) {
    camera.processKeyboard(FORWARD, deltaTime);
  } else if (elapsed_ > plan_.walkSeconds + kSettleSeconds +
                            saved_ * plan_.intervalSeconds) {
    saveNow_ = true;  // save after this frame renders
  }
  return false;
}

void ScriptedCapture::beginRender() {
  // Time only the settling frames, waiting for the GPU on both sides so
  // vsync doesn't count.
  timing_ = posed_ && elapsed_ > plan_.walkSeconds;
  if (!timing_) return;
  glFinish();
  renderStart_ = std::chrono::steady_clock::now();
}

void ScriptedCapture::endRender() {
  if (!timing_) return;
  glFinish();
  renderSeconds_ += std::chrono::duration<double>(
                        std::chrono::steady_clock::now() - renderStart_)
                        .count();
  ++renderFrames_;
}

bool ScriptedCapture::finishFrame(const Camera& camera,
                                  const std::string& logTag) {
  if (!saveNow_) return false;
  saveNow_ = false;
  if (saved_ > 0) {  // later frames of a clip
    saveFrame(framePath());
    return ++saved_ >= plan_.frames;
  }
  const glm::vec3 p = camera.currentPosition();
  const glm::vec3 f = camera.front();
  OMEGA_LOG_INFO(logTag,
                 "Capture camera at ({:.2f}, {:.2f}, {:.2f}) facing "
                 "({:.2f}, {:.2f}, {:.2f})",
                 p.x, p.y, p.z, f.x, f.y, f.z);
  if (renderFrames_ > 0) {
    OMEGA_LOG_INFO(logTag,
                   "Scene render took {:.2f} ms per frame (average of {} "
                   "frames)",
                   1000.0 * renderSeconds_ / renderFrames_, renderFrames_);
  }
  saveFrame(framePath());
  return ++saved_ >= plan_.frames;
}

std::string ScriptedCapture::framePath() const {
  if (plan_.frames <= 1) return plan_.path;
  char index[16];
  std::snprintf(index, sizeof index, "_%03d", saved_);
  const auto dot = plan_.path.find_last_of('.');
  const auto slash = plan_.path.find_last_of("/\\");
  if (dot == std::string::npos ||
      (slash != std::string::npos && dot < slash)) {
    return plan_.path + index;
  }
  return plan_.path.substr(0, dot) + index + plan_.path.substr(dot);
}

void ScriptedCapture::saveFrame(const std::string& path) const {
  GLint vp[4];
  glGetIntegerv(GL_VIEWPORT, vp);
  const int w = vp[2], h = vp[3];
  std::vector<unsigned char> pixels(static_cast<size_t>(w) * h * 4);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, w, h, GL_BGRA, GL_UNSIGNED_BYTE, pixels.data());

  // Uncompressed 32-bit TGA, rows bottom-up — exactly what GL returns.
  unsigned char header[18] = {};
  header[2] = 2;
  header[12] = w & 0xFF;
  header[13] = (w >> 8) & 0xFF;
  header[14] = h & 0xFF;
  header[15] = (h >> 8) & 0xFF;
  header[16] = 32;
  header[17] = 8;
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(header), sizeof header);
  out.write(reinterpret_cast<const char*>(pixels.data()),
            static_cast<std::streamsize>(pixels.size()));
  OMEGA_LOG_DEBUG("capture", "Saved {}x{} capture to {}", w, h, path);
}
