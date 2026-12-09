#include "misc/hydrology_terrain.h"

#include "core/mesh.h"

namespace sota {

float hydrology_elevation(const SotaMesh& mesh) {
  const bool flat = mesh.get_orientation() == Orientation::Plane;
  const auto vertices = mesh.get_vertices();
  if (vertices.is_empty()) {
    return flat ? mesh.base().center().y : mesh.base().center().length() - 1.0;
  }

  double height = 0.0;
  for (const Vector3& vertex : vertices) {
    height += flat ? vertex.y : vertex.length() - 1.0;
  }
  return static_cast<float>(height / vertices.size());
}

}  // namespace sota
