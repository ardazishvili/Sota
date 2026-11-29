#include "primitives/pentagon.h"

#include "primitives/polygon_geometry.h"
#include "tal/godot_core.h"  // for printerr
#include "tal/vector3.h"     // for Vector3

namespace sota {

void Pentagon::check() const {
  if (_points.size() != 5) {
    printerr("Pentagon has != 5 points");
  }
}

std::vector<Vector3> Pentagon::calculate_points(Vector3 center, float diameter) {
  return translate_points(center, geometry::pentagon_points(diameter));
}

Pentagon make_unit_pentagon() {
  Vector3 center = Vector3(0, 0, 0);
  return Pentagon(center, Pentagon::calculate_points(center, 1), Vector3(0, 1, 0));
}
}  // namespace sota
