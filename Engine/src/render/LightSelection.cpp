#include <render/LightSelection.h>

#include <algorithm>
#include <utility>

namespace omega {
namespace render {

std::vector<std::size_t> selectNearestLights(
    const std::vector<LightCandidate>& candidates, const glm::vec3& centre,
    float radius, std::size_t maxCount) {
  std::vector<std::pair<float, std::size_t>> reachable;
  reachable.reserve(candidates.size());
  for (std::size_t i = 0; i < candidates.size(); ++i) {
    const float gap = std::max(
        0.0f, glm::length(candidates[i].position - centre) - radius);
    if (candidates[i].range > 0.0f && gap > candidates[i].range) continue;
    reachable.emplace_back(gap, i);
  }
  std::stable_sort(reachable.begin(), reachable.end(),
                   [](const auto& a, const auto& b) { return a.first < b.first; });
  if (reachable.size() > maxCount) reachable.resize(maxCount);
  std::vector<std::size_t> out;
  out.reserve(reachable.size());
  for (const auto& r : reachable) out.push_back(r.second);
  return out;
}

}  // namespace render
}  // namespace omega
