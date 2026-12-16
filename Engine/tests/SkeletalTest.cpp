// SkeletalTest — the math under skeletal animation: two-bone IK
// (utils/TwoBoneIK.h) and blending bone transforms (BoneTransform in
// geometry/SkinnedModel.h). No GL needed.

#include <gtest/gtest.h>

#include <geometry/SkinnedModel.h>
#include <utils/TwoBoneIK.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

using omega::geometry::BoneTransform;
using omega::utils::rotationBetween;
using omega::utils::solveTwoBoneIK;

namespace {

void expectNear(const glm::vec3& a, const glm::vec3& b, float eps = 1e-3f) {
  EXPECT_NEAR(a.x, b.x, eps);
  EXPECT_NEAR(a.y, b.y, eps);
  EXPECT_NEAR(a.z, b.z, eps);
}

// Applies an IK result to the chain the way a caller does with bones.
struct Chain {
  glm::vec3 root, middle, end;
  void apply(const omega::utils::TwoBoneIKResult& r) {
    middle = root + r.root * (middle - root);
    end = root + r.root * (end - root);
    end = middle + r.middle * (end - middle);
  }
};

}  // namespace

TEST(TwoBoneIK, RotationBetweenTurnsOneDirectionIntoAnother) {
  const glm::vec3 from(1, 0, 0), to = glm::normalize(glm::vec3(0, 1, 1));
  expectNear(rotationBetween(from, to) * from, to);
  // Opposite directions still give a valid half turn.
  expectNear(rotationBetween(from, -from) * from, -from);
}

TEST(TwoBoneIK, ReachableTargetIsReachedWithLengthsKept) {
  Chain arm{{0, 0, 0}, {0, -30, 0}, {0, -55, 0}};  // hanging straight down
  const glm::vec3 target(20, -10, 25);
  const auto r = solveTwoBoneIK(arm.root, arm.middle, arm.end, target,
                                glm::vec3(0, -50, -20));
  EXPECT_TRUE(r.reached);
  arm.apply(r);
  expectNear(arm.end, target);
  expectNear(arm.middle, r.middlePosition);
  EXPECT_NEAR(glm::length(arm.middle - arm.root), 30.0f, 1e-3f);
  EXPECT_NEAR(glm::length(arm.end - arm.middle), 25.0f, 1e-3f);
}

TEST(TwoBoneIK, ElbowBendsTowardsThePole) {
  Chain arm{{0, 0, 0}, {30, 0, 0}, {55, 0, 0}};
  const glm::vec3 target(40, 0, 0);
  for (float side : {1.0f, -1.0f}) {
    const auto r = solveTwoBoneIK(arm.root, arm.middle, arm.end, target,
                                  glm::vec3(20, 0, 50 * side));
    EXPECT_GT(r.middlePosition.z * side, 1.0f);
    EXPECT_NEAR(r.middlePosition.y, 0.0f, 1e-3f);
  }
}

TEST(TwoBoneIK, UnreachableTargetIsApproachedStraight) {
  Chain arm{{0, 0, 0}, {0, -30, 0}, {0, -55, 0}};
  const glm::vec3 target(100, 0, 0);
  const auto r = solveTwoBoneIK(arm.root, arm.middle, arm.end, target,
                                glm::vec3(0, -10, 0));
  EXPECT_FALSE(r.reached);
  arm.apply(r);
  // As far as the chain goes, straight at the target.
  EXPECT_NEAR(arm.end.x, 55.0f, 0.05f);
  EXPECT_NEAR(glm::length(glm::vec2(arm.end.y, arm.end.z)), 0.0f, 0.05f);
}

TEST(BoneTransform, MatrixRoundTrip) {
  const glm::mat4 m =
      glm::translate(glm::mat4(1.0f), glm::vec3(1, 2, 3)) *
      glm::rotate(glm::mat4(1.0f), 0.7f, glm::normalize(glm::vec3(1, 2, -1))) *
      glm::scale(glm::mat4(1.0f), glm::vec3(2.0f));
  const glm::mat4 back = BoneTransform::fromMatrix(m).matrix();
  for (int c = 0; c < 4; ++c)
    for (int r = 0; r < 4; ++r) EXPECT_NEAR(back[c][r], m[c][r], 1e-4f);
}

TEST(BoneTransform, MixInterpolatesAndTakesTheShortWay) {
  BoneTransform a, b;
  b.translation = glm::vec3(10, 0, 0);
  b.rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 1, 0));
  const auto half = BoneTransform::mix(a, b, 0.5f);
  expectNear(half.translation, glm::vec3(5, 0, 0));
  EXPECT_NEAR(glm::degrees(glm::angle(half.rotation)), 45.0f, 1e-2f);
  // The same rotation with the opposite sign must not spin the long way.
  b.rotation = -b.rotation;
  EXPECT_NEAR(glm::degrees(glm::angle(BoneTransform::mix(a, b, 0.5f).rotation)),
              45.0f, 1e-2f);
}
