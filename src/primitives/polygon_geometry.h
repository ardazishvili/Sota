#pragma once

#include <array>
#include <utility>
#include <vector>

namespace sota::geometry {

struct Point {
  bool operator==(const Point&) const = default;

  double x;
  double y;
  double z;
};

std::vector<Point> hexagon_points(float diameter);
std::vector<Point> pentagon_points(float diameter);
void sort_polygon_points(std::vector<Point>& points, Point center, Point axis);

template <typename Vertex>
std::pair<std::array<Vertex, 3>, std::array<Vertex, 3>> triangulate_face(
    const Vertex& a, const Vertex& b, const Vertex& c, const Vertex& d) {
  return {{a, b, c}, {c, b, d}};
}

}  // namespace sota::geometry
