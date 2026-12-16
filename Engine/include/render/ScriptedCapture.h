#pragma once

#include <system/Global.h>
#include <glm/glm.hpp>
#include <chrono>
#include <string>

namespace omega {
namespace render {

class Camera;

/**
 * ScriptedCapture - a reproducible screenshot for checking a demo by eye or
 * by script: put the camera at a pose, optionally walk forward (e.g.
 * through a doorway), let things settle, save the frame as a TGA and ask
 * the app to quit. Also reports the average scene render time over the
 * settling frames.
 *
 * Command line (see parseArg): --capture out.tga [--pose x,y,z,yaw,pitch]
 * [--walk seconds] [--frames N [--interval seconds]]. With --frames, N
 * frames are saved `interval` seconds apart (out_000.tga, out_001.tga ...),
 * e.g. to make a clip of blinking lights.
 *
 * Per frame: update() before movement is applied; time the scene render
 * with beginRender()/endRender(); then finishFrame() after the frame is
 * drawn, which saves and returns true when it's time to quit. While a
 * capture runs the demo should ignore mouse look.
 */
class OMEGA_EXPORT ScriptedCapture {
 public:
  struct Plan {
    std::string path;  // empty: no capture
    glm::vec3 position{0.0f, 2.0f, 0.0f};
    float yaw{-90.0f};
    float pitch{0.0f};
    float walkSeconds{0.0f};
    int frames{1};
    float intervalSeconds{0.1f};
  };

  /// If argv[i] is one of the capture flags, read it (and its value,
  /// advancing i) into `plan` and return true.
  static bool parseArg(int argc, char* argv[], int& i, Plan& plan);
  /// Help text for the flags, one per line.
  static const char* usage();

  explicit ScriptedCapture(Plan plan) : plan_(std::move(plan)) {}

  /// Pose / walk the camera. Returns true on the frame the camera was
  /// placed, so callers tracking its previous position can reset.
  bool update(Camera& camera, float deltaTime);

  void beginRender();
  void endRender();

  /// After the frame is drawn: on the last frame save it and return true.
  bool finishFrame(const Camera& camera, const std::string& logTag);

 private:
  void saveFrame(const std::string& path) const;
  std::string framePath() const;

  Plan plan_;
  bool posed_{false};
  bool saveNow_{false};
  int saved_{0};
  float elapsed_{0.0f};
  bool timing_{false};
  std::chrono::steady_clock::time_point renderStart_;
  double renderSeconds_{0.0};
  int renderFrames_{0};
};

}  // namespace render
}  // namespace omega
