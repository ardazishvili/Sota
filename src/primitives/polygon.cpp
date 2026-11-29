#include "primitives/polygon.h"

#include "primitives/polygon_geometry.h"

namespace sota {
namespace {

geometry::Point to_geometry_point(Vector3 point) {
  return {point.x, point.y, point.z};
}

Vector3 to_godot_vector(geometry::Point point) {
  return Vector3(point.x, point.y, point.z);
}

}  // namespace

std::vector<Vector3> RegularPolygon::translate_points(Vector3 center, const std::vector<geometry::Point>& offsets) {
  std::vector<Vector3> points;
  points.reserve(offsets.size());
  for (const auto& offset : offsets) {
    points.push_back(center + to_godot_vector(offset));
  }
  return points;
}

void RegularPolygon::sort_points() {
  std::vector<geometry::Point> points;
  points.reserve(_points.size());
  for (const auto& point : _points) {
    points.push_back(to_geometry_point(point));
  }

  geometry::sort_polygon_points(points, to_geometry_point(_center), to_geometry_point(_normal));
  for (std::size_t i = 0; i < points.size(); ++i) {
    _points[i] = to_godot_vector(points[i]);
  }
}

}  // namespace sota
