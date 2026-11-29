#include "primitives/hexagon.h"

#include "primitives/polygon_geometry.h"
#include "tal/godot_core.h"  // for printerr
#include "tal/vector3.h"     // for Vector3

namespace sota {

void Hexagon::check() const {
  if (_points.size() != 6) {
    printerr("Hexagon has != 6 points");
  }
}

std::vector<Vector3> Hexagon::calculate_points(Vector3 center, float diameter) {
  return translate_points(center, geometry::hexagon_points(diameter));
}

Hexagon make_hexagon_at_position(Vector3 position, float diameter) {
  return Hexagon(position, Hexagon::calculate_points(position, diameter), Vector3(0, 1, 0));
}

Hexagon make_hexagon_at_origin(float diameter) { return make_hexagon_at_position(Vector3(0, 0, 0), diameter); }

Hexagon make_unit_hexagon() { return make_hexagon_at_origin(1); }
}  // namespace sota
