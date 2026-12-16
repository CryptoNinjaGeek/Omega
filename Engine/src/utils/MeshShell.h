#pragma once

// Geometry of a MeshShell (see utils/Loader.h), shared by the static
// posed loader and SkinnedModel. Internal to the engine.

#include <utils/Loader.h>

#include <glm/glm.hpp>

#include <vector>

struct aiMesh;

namespace omega::utils::detail {

// A vertex of the shell, in the source mesh's rest pose. It stands for a
// point on the source surface between vertices `a` and `b` (`t` of the
// way to `b`; a == b for a point at a vertex), so whoever poses the shell
// blends those two vertices' skinning.
struct ShellVertex {
  glm::vec3 position;
  glm::vec3 normal;
  unsigned int a{0};
  unsigned int b{0};
  float t{0.0f};
};

struct ShellGeometry {
  std::vector<ShellVertex> vertices;
  std::vector<unsigned int> indices;
};

// Builds the shell `spec` describes from `mesh` (in its rest pose): the
// triangles on the kept side of the plane, clipped to it, pushed out along
// their normals and closed along the cut. Empty if nothing is kept or the
// mesh has no normals.
ShellGeometry buildShellGeometry(const aiMesh *mesh, const MeshShell &spec);

}  // namespace omega::utils::detail
