// ScriptedCaptureTest — the demos' --capture/--pose/--walk mode.
//
// Covers the command-line parsing and the camera script (place, then walk
// forward). Saving the frame needs a GL context and isn't tested here.

#include <gtest/gtest.h>

#include <render/Camera.h>
#include <render/ScriptedCapture.h>
#include <glm/glm.hpp>
#include <glm/gtc/epsilon.hpp>

#include <string>
#include <vector>

using omega::render::Camera;
using omega::render::ScriptedCapture;

namespace {

// argv-style array over owned strings.
struct Args {
  explicit Args(std::vector<std::string> a) : strings(std::move(a)) {
    for (auto &s : strings) argv.push_back(s.data());
  }
  int argc() const { return static_cast<int>(argv.size()); }
  std::vector<std::string> strings;
  std::vector<char *> argv;
};

bool near(const glm::vec3 &a, const glm::vec3 &b, float eps = 1e-3f) {
  return glm::all(glm::epsilonEqual(a, b, eps));
}

}  // namespace

TEST(ScriptedCaptureTest, ParsesAllFlagsAndAdvancesPastValues) {
  Args args({"demo", "--capture", "out.tga", "--pose", "1,2,3,45,-10",
             "--walk", "1.5"});
  ScriptedCapture::Plan plan;
  for (int i = 1; i < args.argc(); ++i) {
    ASSERT_TRUE(ScriptedCapture::parseArg(args.argc(), args.argv.data(), i,
                                          plan))
        << "argument " << i;
  }
  EXPECT_EQ(plan.path, "out.tga");
  EXPECT_TRUE(near(plan.position, {1.0f, 2.0f, 3.0f}));
  EXPECT_FLOAT_EQ(plan.yaw, 45.0f);
  EXPECT_FLOAT_EQ(plan.pitch, -10.0f);
  EXPECT_FLOAT_EQ(plan.walkSeconds, 1.5f);
}

TEST(ScriptedCaptureTest, ShortPoseKeepsDefaultFacing) {
  Args args({"demo", "--pose", "4,5,6"});
  ScriptedCapture::Plan plan;
  int i = 1;
  ASSERT_TRUE(ScriptedCapture::parseArg(args.argc(), args.argv.data(), i,
                                        plan));
  EXPECT_EQ(i, 2);
  EXPECT_TRUE(near(plan.position, {4.0f, 5.0f, 6.0f}));
  EXPECT_FLOAT_EQ(plan.yaw, ScriptedCapture::Plan{}.yaw);
  EXPECT_FLOAT_EQ(plan.pitch, ScriptedCapture::Plan{}.pitch);
}

TEST(ScriptedCaptureTest, LeavesOtherArgumentsAlone) {
  Args args({"demo", "--depth", "3", "--capture"});
  ScriptedCapture::Plan plan;
  int i = 1;
  EXPECT_FALSE(ScriptedCapture::parseArg(args.argc(), args.argv.data(), i,
                                         plan));
  EXPECT_EQ(i, 1);
  // A flag with its value missing isn't consumed either.
  i = 3;
  EXPECT_FALSE(ScriptedCapture::parseArg(args.argc(), args.argv.data(), i,
                                         plan));
  EXPECT_EQ(i, 3);
  EXPECT_TRUE(plan.path.empty());
}

TEST(ScriptedCaptureTest, PlacesCameraThenWalksForward) {
  ScriptedCapture::Plan plan;
  plan.path = "unused.tga";
  plan.position = {10.0f, 1.0f, -4.0f};
  plan.yaw = 0.0f;  // facing +X
  plan.pitch = 0.0f;
  plan.walkSeconds = 1.0f;
  ScriptedCapture capture(plan);

  Camera camera(glm::vec3(0.0f, 1.0f, 0.0f));
  EXPECT_TRUE(capture.update(camera, 0.016f));  // placed this frame
  EXPECT_TRUE(near(camera.position(), plan.position));
  EXPECT_TRUE(near(camera.front(), {1.0f, 0.0f, 0.0f}));

  EXPECT_FALSE(capture.update(camera, 0.25f));  // walking
  EXPECT_FALSE(capture.update(camera, 0.25f));
  const glm::vec3 moved = camera.position() - plan.position;
  EXPECT_GT(moved.x, 0.0f);
  EXPECT_NEAR(moved.y, 0.0f, 1e-3f);
  EXPECT_NEAR(moved.z, 0.0f, 1e-3f);
}

TEST(ScriptedCaptureTest, ParsesClipFlags) {
  Args args({"demo", "--frames", "24", "--interval", "0.05"});
  ScriptedCapture::Plan plan;
  for (int i = 1; i < args.argc(); ++i) {
    ASSERT_TRUE(ScriptedCapture::parseArg(args.argc(), args.argv.data(), i,
                                          plan));
  }
  EXPECT_EQ(plan.frames, 24);
  EXPECT_FLOAT_EQ(plan.intervalSeconds, 0.05f);
}
