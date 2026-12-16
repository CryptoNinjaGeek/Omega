#include "MeshShell.h"

#include <assimp/mesh.h>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <map>
#include <utility>

namespace omega::utils::detail {

namespace {
glm::vec3 toGlm(const aiVector3D &v) { return {v.x, v.y, v.z}; }
}  // namespace

ShellGeometry buildShellGeometry(const aiMesh *mesh, const MeshShell &spec) {
  ShellGeometry shell;
  if (!mesh->mNormals) return shell;

  // Points of the source surface the shell uses: at a vertex, or where the
  // plane crosses an edge (shared by the two triangles on that edge so the
  // clipped surface stays closed).
  struct Sample {
    glm::vec3 position, normal;
    unsigned int a, b;
    float t;
    float distance;  // to the plane, + = kept
  };
  std::vector<Sample> samples;
  std::map<unsigned int, unsigned int> fromVertex;
  std::map<std::pair<unsigned int, unsigned int>, unsigned int> fromEdge;

  auto vertexSample = [&](unsigned int i) {
    if (auto it = fromVertex.find(i); it != fromVertex.end()) return it->second;
    const glm::vec3 p = toGlm(mesh->mVertices[i]);
    samples.push_back({p, glm::normalize(toGlm(mesh->mNormals[i])), i, i, 0.0f,
                       glm::dot(glm::vec3(spec.plane), p) + spec.plane.w});
    return fromVertex[i] = static_cast<unsigned int>(samples.size() - 1);
  };
  auto edgeSample = [&](unsigned int a, unsigned int b) {
    const auto key = std::make_pair(std::min(a, b), std::max(a, b));
    if (auto it = fromEdge.find(key); it != fromEdge.end()) return it->second;
    const Sample sa = samples[vertexSample(key.first)];
    const Sample sb = samples[vertexSample(key.second)];
    const float t = sa.distance / (sa.distance - sb.distance);
    samples.push_back({glm::mix(sa.position, sb.position, t),
                       glm::normalize(glm::mix(sa.normal, sb.normal, t)),
                       key.first, key.second, t, 0.0f});
    return fromEdge[key] = static_cast<unsigned int>(samples.size() - 1);
  };

  // The kept surface, as triangles of samples (winding kept).
  std::vector<std::array<unsigned int, 3>> triangles;
  for (unsigned int f = 0; f < mesh->mNumFaces; ++f) {
    const aiFace &face = mesh->mFaces[f];
    if (face.mNumIndices != 3) continue;
    const unsigned int *t = face.mIndices;
    bool in[3];
    int kept = 0;
    for (int k = 0; k < 3; ++k) {
      in[k] = samples[vertexSample(t[k])].distance > 0.0f;
      kept += in[k];
    }
    if (kept == 0) continue;
    // Walk the triangle's edges, keeping inside corners and crossings.
    std::vector<unsigned int> polygon;
    for (int k = 0; k < 3; ++k) {
      const int n = (k + 1) % 3;
      if (in[k]) polygon.push_back(vertexSample(t[k]));
      if (in[k] != in[n]) polygon.push_back(edgeSample(t[k], t[n]));
    }
    for (size_t k = 1; k + 1 < polygon.size(); ++k)
      triangles.push_back({polygon[0], polygon[k], polygon[k + 1]});
  }
  if (triangles.empty()) return shell;

  std::map<unsigned int, unsigned int> outer, inner;  // sample -> vertex
  auto add = [&](unsigned int s, bool out) {
    auto &table = out ? outer : inner;
    if (auto it = table.find(s); it != table.end()) return it->second;
    const Sample &sample = samples[s];
    shell.vertices.push_back(
        {sample.position + (out ? spec.thickness : 0.0f) * sample.normal,
         sample.normal, sample.a, sample.b, sample.t});
    return table[s] = static_cast<unsigned int>(shell.vertices.size() - 1);
  };

  // The surface pushed out; count edges to find the rim.
  std::map<std::pair<unsigned int, unsigned int>, int> edgeUse;
  for (const auto &tri : triangles) {
    for (int k = 0; k < 3; ++k) {
      shell.indices.push_back(add(tri[k], true));
      const unsigned int a = tri[k], b = tri[(k + 1) % 3];
      edgeUse[{std::min(a, b), std::max(a, b)}]++;
    }
  }

  glm::vec3 centre(0.0f);
  for (const auto &v : shell.vertices) centre += v.position;
  centre /= static_cast<float>(shell.vertices.size());

  // Close the rim with a band from the shell down to the source surface,
  // facing away from the shell (back faces are culled).
  for (const auto &tri : triangles) {
    for (int k = 0; k < 3; ++k) {
      const unsigned int a = tri[k], b = tri[(k + 1) % 3];
      if (edgeUse[{std::min(a, b), std::max(a, b)}] != 1) continue;
      const unsigned int oa = add(a, true), ob = add(b, true);
      const unsigned int ia = add(a, false), ib = add(b, false);
      const glm::vec3 pa = shell.vertices[oa].position,
                      pb = shell.vertices[ob].position,
                      qa = shell.vertices[ia].position;
      glm::vec3 n = glm::cross(pb - pa, qa - pa);
      const bool flip = glm::dot(n, 0.5f * (pa + pb) - centre) < 0.0f;
      if (glm::length(n) > 1e-8f) n = glm::normalize(flip ? -n : n);
      for (unsigned int i :
           flip ? std::initializer_list<unsigned int>{oa, ib, ob, oa, ia, ib}
                : std::initializer_list<unsigned int>{oa, ob, ib, oa, ib, ia})
        shell.indices.push_back(i);
      // The band's lower corners carry its normal, for flat-ish shading.
      for (unsigned int i : {ia, ib}) shell.vertices[i].normal = n;
    }
  }
  return shell;
}

}  // namespace omega::utils::detail
