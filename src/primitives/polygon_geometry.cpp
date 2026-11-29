#include "primitives/polygon_geometry.h"

#include <algorithm>
#include <cmath>

#include "algo/constants.h"

namespace sota::geometry {
namespace {

Point offset(Point point, Point center) {
  return {point.x - center.x, point.y - center.y, point.z - center.z};
}

double signed_angle(Point from, Point to, Point axis) {
  const Point cross = {from.y * to.z - from.z * to.y,
                       from.z * to.x - from.x * to.z,
                       from.x * to.y - from.y * to.x};
  const double cross_length = std::sqrt(cross.x * cross.x + cross.y * cross.y + cross.z * cross.z);
  const double dot = from.x * to.x + from.y * to.y + from.z * to.z;
  const double angle = std::atan2(cross_length, dot);
  return cross.x * axis.x + cross.y * axis.y + cross.z * axis.z < 0 ? -angle : angle;
}

std::vector<Point> regular_polygon_points(float diameter, std::size_t count, double start_angle) {
  std::vector<Point> points;
  points.reserve(count);
  const float radius = diameter / 2.0f;
  for (std::size_t i = 0; i < count; ++i) {
    const double angle = start_angle + i * 2 * PI / count;
    points.push_back({std::cos(angle) * radius, 0, std::sin(angle) * radius});
  }
  return points;
}

}  // namespace

std::vector<Point> hexagon_points(float diameter) {
  return regular_polygon_points(diameter, 6, static_cast<float>(-PI / 6));
}

std::vector<Point> pentagon_points(float diameter) {
  return regular_polygon_points(diameter, 5, 0.0);
}

void sort_polygon_points(std::vector<Point>& points, Point center, Point axis) {
  if (points.empty()) {
    return;
  }
  const Point reference = offset(points.front(), center);
  std::stable_sort(points.begin(), points.end(), [=](Point a, Point b) {
    return signed_angle(offset(a, center), reference, axis) < signed_angle(offset(b, center), reference, axis);
  });
}

}  // namespace sota::geometry
