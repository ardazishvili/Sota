#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <limits>
#include <vector>

#include "core/polygon_border_distance.h"

namespace {

using sota::HexBorderLineParams;
using sota::PointToLineDistance_EquationBased;
using sota::PointToLineDistance_VectorMultBased;
using Point = PointToLineDistance_VectorMultBased::Point;

constexpr float R = 2.0f;
const float r = std::sqrt(3.0f);
constexpr float tolerance = 1e-5f;

// Start at the bottom vertex so edge indices match the coefficient order.
const std::vector<Point> corners = {
    {0, 0, -2}, {r, 0, -1}, {r, 0, 1}, {0, 0, 2}, {-r, 0, 1}, {-r, 0, -1},
};

}  // namespace

TEST_CASE("Hexagon border equations use the expected coefficients and distances") {
  const auto coeffs = HexBorderLineParams(R, r).get_coeffs();
  const float slope = 1.0f / r;
  const std::array<std::array<float, 3>, 6> expected = {{
      {-slope, 1, 2}, {1, 0, -r}, {slope, 1, -2},
      {-slope, 1, -2}, {1, 0, r}, {slope, 1, 2},
  }};
  for (unsigned int i = 0; i < coeffs.size(); ++i) {
    CAPTURE(i);
    for (unsigned int j = 0; j < coeffs[i].size(); ++j) {
      CHECK(std::abs(coeffs[i][j] - expected[i][j]) < tolerance);
    }
  }

  PointToLineDistance_EquationBased equation({}, R, r);
  PointToLineDistance_VectorMultBased vector({}, corners);
  CHECK(std::abs(equation.calc(0, 0) - r) < tolerance);
  CHECK(std::abs(vector.calc({0, 0, 0}) - r) < tolerance);
  CHECK(std::abs(vector.calc({0, 2, 0}) - std::sqrt(7.0f)) < tolerance);
}

TEST_CASE("Included hexagon borders have zero distance and excluded borders are skipped") {
  PointToLineDistance_EquationBased equation({}, R, r);
  PointToLineDistance_VectorMultBased vector({}, corners);
  for (int i = 0; i < static_cast<int>(corners.size()); ++i) {
    CAPTURE(i);
    const auto& a = corners[i];
    const auto& b = corners[(i + 1) % corners.size()];
    const Point midpoint = {(a[0] + b[0]) / 2, 0, (a[2] + b[2]) / 2};
    CHECK(equation.calc(midpoint[0], midpoint[2]) < tolerance);
    CHECK(vector.calc(midpoint) < tolerance);

    PointToLineDistance_EquationBased equation_excluded({i}, R, r);
    PointToLineDistance_VectorMultBased vector_excluded({i}, corners);
    CHECK(std::abs(equation_excluded.calc(midpoint[0], midpoint[2]) - r / 2) < tolerance);
    CHECK(std::abs(vector_excluded.calc(midpoint) - r / 2) < tolerance);
  }

  PointToLineDistance_EquationBased equation_empty({0, 1, 2, 3, 4, 5}, R, r);
  PointToLineDistance_VectorMultBased vector_empty({0, 1, 2, 3, 4, 5}, corners);
  CHECK(equation_empty.calc(0, 0) == std::numeric_limits<float>::max());
  CHECK(vector_empty.calc({0, 0, 0}) == std::numeric_limits<float>::max());
}

TEST_CASE("Hexagon border distance methods agree for planar samples") {
  const Point samples[] = {{0, 0, 0}, {0.5, 0, -1.25}, {-1.25, 0, 0.5}, {2.5, 0, 2}, {-3, 0, -2.5}};
  PointToLineDistance_EquationBased equation({1, 4}, R, r);
  PointToLineDistance_VectorMultBased vector({1, 4}, corners);
  for (const auto& point : samples) {
    CAPTURE(point[0]);
    CAPTURE(point[2]);
    CHECK(std::abs(equation.calc(point[0], point[2]) - vector.calc(point)) < tolerance);
  }
}
