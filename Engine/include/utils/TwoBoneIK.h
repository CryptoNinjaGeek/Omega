#pragma once

// Two-bone inverse kinematics (shoulder-elbow-wrist, hip-knee-ankle).
// Plain math on positions in one space; the caller applies the rotations
// to its bones.

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>

namespace omega::utils {

// The shortest-arc rotation turning direction `from` into `to`.
inline glm::quat rotationBetween(glm::vec3 from, glm::vec3 to) {
  const float lf = glm::length(from), lt = glm::length(to);
  if (lf < 1e-8f || lt < 1e-8f) return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
  from /= lf;
  to /= lt;
  const float c = glm::dot(from, to);
  if (c < -0.999999f) {
    // Opposite: turn half way round any axis perpendicular to `from`.
    glm::vec3 axis = glm::cross(glm::vec3(1.0f, 0.0f, 0.0f), from);
    if (glm::length(axis) < 1e-4f)
      axis = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), from);
    return glm::angleAxis(glm::pi<float>(), glm::normalize(axis));
  }
  const glm::vec3 axis = glm::cross(from, to);
  return glm::normalize(glm::quat(1.0f + c, axis.x, axis.y, axis.z));
}

struct TwoBoneIKResult {
  glm::quat root{1.0f, 0.0f, 0.0f, 0.0f};    // about the root joint
  glm::quat middle{1.0f, 0.0f, 0.0f, 0.0f};  // then about the middle joint
  glm::vec3 middlePosition{0.0f};            // where the middle joint ends up
  glm::vec3 endPosition{0.0f};               // and the end
  bool reached{false};  // false: the target is out of reach (or too close)
};

// Bends the chain root -> middle -> end so the end lands on `target`, the
// middle joint bending towards `pole`. Rotate everything below the root by
// `root` about the root, then everything below the middle by `middle`
// about `middlePosition`. Segment lengths are kept; an unreachable target
// is approached as far as the chain goes, straight at it.
inline TwoBoneIKResult solveTwoBoneIK(glm::vec3 root, glm::vec3 middle,
                                      glm::vec3 end, glm::vec3 target,
                                      glm::vec3 pole) {
  TwoBoneIKResult r;
  const float a = glm::length(middle - root);
  const float b = glm::length(end - middle);
  const glm::vec3 toTarget = target - root;
  const float wanted = glm::length(toTarget);
  if (a < 1e-6f || b < 1e-6f || wanted < 1e-6f) {
    r.middlePosition = middle;
    r.endPosition = end;
    return r;
  }
  const float lo = std::fabs(a - b) + 1e-4f, hi = a + b - 1e-4f;
  r.reached = wanted >= lo && wanted <= hi;
  const float d = std::clamp(wanted, lo, hi);
  const glm::vec3 dir = toTarget / wanted;

  // The bend plane holds the root-target line and the pole (or, failing
  // that, the current middle joint).
  auto across = [&](glm::vec3 p) {
    const glm::vec3 v = p - root;
    return v - glm::dot(v, dir) * dir;
  };
  glm::vec3 perp = across(pole);
  if (glm::length(perp) < 1e-5f) perp = across(middle);
  if (glm::length(perp) < 1e-5f) {
    perp = glm::cross(dir, glm::vec3(0.0f, 1.0f, 0.0f));
    if (glm::length(perp) < 1e-5f) perp = glm::cross(dir, glm::vec3(1.0f, 0.0f, 0.0f));
  }
  perp = glm::normalize(perp);

  const float cosA = std::clamp((a * a + d * d - b * b) / (2.0f * a * d), -1.0f, 1.0f);
  const float sinA = std::sqrt(std::max(0.0f, 1.0f - cosA * cosA));
  r.middlePosition = root + a * (cosA * dir + sinA * perp);
  r.endPosition = root + d * dir;

  r.root = rotationBetween(middle - root, r.middlePosition - root);
  const glm::vec3 endAfterRoot = root + r.root * (end - root);
  r.middle = rotationBetween(endAfterRoot - r.middlePosition,
                             r.endPosition - r.middlePosition);
  return r;
}

}  // namespace omega::utils
