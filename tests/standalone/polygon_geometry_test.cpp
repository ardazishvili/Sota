#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

#include "primitives/polygon_geometry.h"

namespace {

using sota::geometry::Point;
constexpr double tolerance = 1e-6;

void check_regular_polygon(const std::vector<Point>& corners, std::size_t count, double radius, double start_angle) {
  REQUIRE(corners.size() == count);
  CHECK(std::abs(std::atan2(corners.front().z, corners.front().x) - start_angle) < tolerance);
  for (std::size_t i = 0; i < corners.size(); ++i) {
    CAPTURE(i);
    const auto& a = corners[i];
    const auto& b = corners[(i + 1) % corners.size()];
    CHECK(a.y == 0);
    CHECK(std::abs(std::hypot(a.x, a.z) - radius) < tolerance);
    const double angle = std::atan2(a.x * b.z - a.z * b.x, a.x * b.x + a.z * b.z);
    CHECK(std::abs(angle - 2 * std::numbers::pi / count) < tolerance);
  }
}

}  // namespace

TEST_CASE("Hexagons and pentagons have regular corner spacing") {
  check_regular_polygon(sota::geometry::hexagon_points(4), 6, 2, -std::numbers::pi / 6);
  check_regular_polygon(sota::geometry::pentagon_points(3), 5, 1.5, 0);
}

TEST_CASE("Shuffled polygon corners sort into a consistent cycle") {
  auto corners = sota::geometry::hexagon_points(4);
  const Point center{3, 7, -2};
  for (auto& point : corners) {
    point.x += center.x;
    point.y += center.y;
    point.z += center.z;
  }
  const std::array<std::array<int, 6>, 2> permutations{{{3, 1, 4, 0, 5, 2}, {2, 5, 1, 3, 0, 4}}};
  for (const auto& order : permutations) {
    std::vector<Point> shuffled;
    for (int i : order) {
      shuffled.push_back(corners[i]);
    }

    sota::geometry::sort_polygon_points(shuffled, center, {0, 1, 0});
    REQUIRE(shuffled.size() == corners.size());
    const auto same_point = [](Point a, Point b) {
      return a.x == b.x && a.y == b.y && a.z == b.z;
    };
    const auto first = std::find_if(corners.begin(), corners.end(),
                                    [&](Point point) { return same_point(point, shuffled.front()); });
    REQUIRE(first != corners.end());
    const std::size_t start = first - corners.begin();
    for (std::size_t i = 0; i < corners.size(); ++i) {
      CHECK(same_point(shuffled[i], corners[(start + i) % corners.size()]));
    }
  }

  std::vector<Point> empty;
  sota::geometry::sort_polygon_points(empty, center, {0, 1, 0});
  CHECK(empty.empty());
}

TEST_CASE("Face triangles share a diagonal and have matching winding") {
  using Vertex = std::array<int, 2>;
  const Vertex a{0, 0}, b{3, 0}, c{0, 2}, d{3, 2};
  const auto [first, second] = sota::geometry::triangulate_face(a, b, c, d);
  const std::array<Vertex, 3> expected_first{a, b, c};
  const std::array<Vertex, 3> expected_second{c, b, d};
  CHECK(first == expected_first);
  CHECK(second == expected_second);
  CHECK(first[1] == second[1]);
  CHECK(first[2] == second[0]);

  const auto signed_area_twice = [](const std::array<Vertex, 3>& triangle) {
    const auto& [x, y, z] = triangle;
    return (y[0] - x[0]) * (z[1] - x[1]) - (y[1] - x[1]) * (z[0] - x[0]);
  };
  CHECK(signed_area_twice(first) == 6);
  CHECK(signed_area_twice(second) == 6);
}
