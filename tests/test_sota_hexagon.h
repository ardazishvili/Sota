#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "primitives/face.h"
#include "primitives/hexagon.h"
#include "primitives/pentagon.h"
#include "tests/test_macros.h"

namespace sota::tests {

TEST_CASE("[Sota] Hexagon vertices lie on a circle around a translated center") {
  const Vector3 center(3, 2, -4);
  constexpr float diameter = 4.0f;
  constexpr real_t tolerance = 0.00001;
  const auto points = Hexagon::calculate_points(center, diameter);

  REQUIRE(points.size() == 6);
  for (std::size_t i = 0; i < points.size(); ++i) {
    const Vector3 offset = points[i] - center;
    CHECK(std::abs(offset.y) <= tolerance);
    CHECK(std::abs(offset.length() - diameter / 2.0f) <= tolerance);
    for (std::size_t j = 0; j < i; ++j) {
      CHECK(points[i].distance_squared_to(points[j]) > tolerance * tolerance);
    }
  }
}

TEST_CASE("[Sota] Regular polygon points sort consistently around the Godot normal") {
  const Vector3 center(3, 2, -4);
  const Vector3 normal(0, 1, 0);
  auto hex_points = Hexagon::calculate_points(center, 4);
  auto pent_points = Pentagon::calculate_points(center, 4);
  std::swap(hex_points[1], hex_points[4]);
  std::swap(pent_points[1], pent_points[3]);

  Hexagon hexagon(center, hex_points, normal);
  Pentagon pentagon(center, pent_points, normal);
  for (RegularPolygon *polygon : {static_cast<RegularPolygon *>(&hexagon), static_cast<RegularPolygon *>(&pentagon)}) {
    const auto original = polygon->points();
    polygon->sort_points();
    const auto sorted = polygon->points();

    REQUIRE(sorted.size() == original.size());
    CHECK(std::is_permutation(sorted.begin(), sorted.end(), original.begin()));
    for (std::size_t i = 0; i < sorted.size(); ++i) {
      const Vector3 start = sorted[i] - center;
      const Vector3 end = sorted[(i + 1) % sorted.size()] - center;
      CHECK(start.cross(end).dot(normal) < 0);
    }
  }
}

TEST_CASE("[Sota] Face triangles share an edge and have consistent winding") {
  const Vector3 a(0, 0, 0);
  const Vector3 b(1, 0, 0);
  const Vector3 c(0, 1, 0);
  const Vector3 d(1, 1, 0);
  Face face(Edge{a, b}, Edge{c, d});
  const auto [first, second] = face.get_triangles();

  CHECK(first.b == second.b);
  CHECK(first.c == second.a);
  const Vector3 first_normal = (first.b - first.a).cross(first.c - first.a);
  const Vector3 second_normal = (second.b - second.a).cross(second.c - second.a);
  CHECK(first_normal == Vector3(0, 0, 1));
  CHECK(second_normal == first_normal);
}

TEST_CASE("[Sota] Triangle exports vertices in order to a packed Godot array") {
  const Triangle triangle{Vector3(1, 2, 3), Vector3(-2, 0, 5), Vector3(4, -1, 0)};
  const Vector3Array packed = triangle.to_godot_array();

  CHECK(Variant(packed).get_type() == Variant::PACKED_VECTOR3_ARRAY);
  REQUIRE(packed.size() == 3);
  CHECK(packed[0] == triangle.a);
  CHECK(packed[1] == triangle.b);
  CHECK(packed[2] == triangle.c);
}

}  // namespace sota::tests
