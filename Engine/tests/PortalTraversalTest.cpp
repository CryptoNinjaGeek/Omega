// PortalTraversalTest — walking through doorways.
//
// Covers the three pieces traversal is built from: detecting that a
// movement passed through a portal's rectangle (Portal::didCross), the
// transform that carries things from one doorway to its pair
// (PortalCamera::doorwayTransform), and moving the camera by it
// (Camera::applyRigidTransform).

#include <gtest/gtest.h>

#include <geometry/Portal.h>
#include <render/Camera.h>
#include <render/PortalCamera.h>
#include <glm/glm.hpp>
#include <glm/gtc/epsilon.hpp>

using omega::geometry::Portal;
using omega::render::Camera;
using omega::render::PortalCamera;

namespace {

constexpr float kEps = 1e-3f;

bool vec3Near(const glm::vec3 &a, const glm::vec3 &b, float eps = kEps) {
  return glm::all(glm::epsilonEqual(a, b, eps));
}

glm::vec3 apply(const glm::mat4 &m, const glm::vec3 &p) {
  return glm::vec3(m * glm::vec4(p, 1.0f));
}

// A 2 m wide, 3 m tall doorway at the origin whose front faces +Z.
Portal doorAtOrigin() { return Portal({0.0f, 1.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, 2.0f, 3.0f); }

}  // namespace

TEST(PortalTraversalTest, CrossingFromTheFrontThroughTheOpeningCounts) {
  const Portal door = doorAtOrigin();
  EXPECT_TRUE(door.didCross({0.3f, 1.7f, 0.5f}, {0.3f, 1.7f, -0.2f}));
}

TEST(PortalTraversalTest, CrossingFromBehindDoesNotCount) {
  const Portal door = doorAtOrigin();
  EXPECT_FALSE(door.didCross({0.3f, 1.7f, -0.2f}, {0.3f, 1.7f, 0.5f}));
}

TEST(PortalTraversalTest, PassingBesideTheOpeningDoesNotCount) {
  const Portal door = doorAtOrigin();
  // 1.5 m to the side of a 2 m wide door (half-width 1 m).
  EXPECT_FALSE(door.didCross({1.5f, 1.7f, 0.5f}, {1.5f, 1.7f, -0.2f}));
  // Above a 3 m tall door centred at 1.5 m.
  EXPECT_FALSE(door.didCross({0.0f, 3.2f, 0.5f}, {0.0f, 3.2f, -0.2f}));
}

TEST(PortalTraversalTest, StayingInFrontDoesNotCount) {
  const Portal door = doorAtOrigin();
  EXPECT_FALSE(door.didCross({0.0f, 1.7f, 0.5f}, {0.0f, 1.7f, 0.2f}));
}

TEST(PortalTraversalTest, MarginTriggersBeforeReachingThePlane) {
  const Portal door = doorAtOrigin();
  // Stops 5 cm in front of the plane: only counts with a 10 cm margin.
  EXPECT_FALSE(door.didCross({0.0f, 1.7f, 0.5f}, {0.0f, 1.7f, 0.05f}));
  EXPECT_TRUE(door.didCross({0.0f, 1.7f, 0.5f}, {0.0f, 1.7f, 0.05f}, 0.1f));
}

TEST(PortalTraversalTest, DoorwayTransformCarriesYouOutOfThePairedDoor) {
  // Source door faces +Z at the origin; its pair is 20 m away on X and
  // faces +X (a quarter turn), so the destination room lies on +X.
  const Portal src({0.0f, 1.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, 2.0f, 3.0f);
  const Portal dst({20.0f, 1.5f, 0.0f}, {1.0f, 0.0f, 0.0f}, 2.0f, 3.0f);
  const glm::mat4 m = PortalCamera::doorwayTransform(src, dst);

  // The door centres map onto each other.
  EXPECT_TRUE(vec3Near(apply(m, src.getPosition()), dst.getPosition()));

  // Standing 0.5 m in front of the source lands 0.5 m behind the
  // destination door, so you walk out of it into its room.
  const glm::vec3 landed = apply(m, src.getPosition() + 0.5f * src.getNormal());
  EXPECT_TRUE(vec3Near(landed, dst.getPosition() - 0.5f * dst.getNormal()));

  // Walking into the source (-normal) becomes walking out of the
  // destination (+normal), and up stays up.
  const glm::mat3 r(m);
  EXPECT_TRUE(vec3Near(r * -src.getNormal(), dst.getNormal()));
  EXPECT_TRUE(vec3Near(r * glm::vec3(0, 1, 0), glm::vec3(0, 1, 0)));

  // A point off to one side keeps its distance from the door centre: the
  // map is rigid, so nothing is stretched or mirrored on the way through.
  const glm::vec3 side = src.getPosition() + glm::vec3(0.7f, 0.4f, 0.3f);
  EXPECT_NEAR(glm::length(apply(m, side) - dst.getPosition()),
              glm::length(side - src.getPosition()), kEps);
  EXPECT_NEAR(glm::determinant(r), 1.0f, kEps);
}

TEST(PortalTraversalTest, ApplyRigidTransformMovesAndTurnsTheCamera) {
  // Default camera looks down -Z (yaw -90).
  Camera camera(glm::vec3(0.0f, 1.7f, 0.3f));
  ASSERT_TRUE(vec3Near(camera.front(), {0.0f, 0.0f, -1.0f}));

  const Portal src({0.0f, 1.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, 2.0f, 3.0f);
  const Portal dst({20.0f, 1.5f, 0.0f}, {1.0f, 0.0f, 0.0f}, 2.0f, 3.0f);
  const glm::mat4 m = PortalCamera::doorwayTransform(src, dst);
  camera.applyRigidTransform(m);

  EXPECT_TRUE(vec3Near(camera.position(), apply(m, {0.0f, 1.7f, 0.3f})));
  // Was walking into the source door; now faces out of the destination.
  EXPECT_TRUE(vec3Near(camera.front(), dst.getNormal()));
  // Mouse look continues from the new facing: yaw/pitch were re-derived,
  // so a zero mouse move leaves the facing unchanged.
  camera.processMouseMovement(0.0f, 0.0f);
  EXPECT_TRUE(vec3Near(camera.front(), dst.getNormal()));
}
