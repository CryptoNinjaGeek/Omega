#pragma once

// Choosing which point lights light an object.
//
// The core shader has a fixed number of point-light slots, so a scene with
// many local lights (a lamp per corridor) gives each object the ones nearest
// to it. A light with a range reaches nothing beyond it (the shader fades it
// to zero there), so it is skipped for objects wholly outside that range.

#include <cstddef>
#include <vector>

#include <glm/glm.hpp>

#include <system/Global.h>

namespace omega {
namespace render {

struct LightCandidate {
  glm::vec3 position;
  float range;  // <= 0: unlimited
};

// Indices into `candidates` of up to `maxCount` lights that can reach a
// sphere (centre, radius), nearest first. Ties keep the input order.
OMEGA_EXPORT std::vector<std::size_t> selectNearestLights(
    const std::vector<LightCandidate>& candidates, const glm::vec3& centre,
    float radius, std::size_t maxCount);

}  // namespace render
}  // namespace omega
