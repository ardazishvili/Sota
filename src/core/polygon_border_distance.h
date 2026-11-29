#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <set>
#include <utility>
#include <vector>

namespace sota {

/**
 * @brief Line coefficients for the six borders of an origin-centered hexagon.
 *
Each triplet holds A, B, and C for a line Ax + Bz + C = 0. The constructor takes the
circumradius R and the inradius r.
 */
struct HexBorderLineParams {
  HexBorderLineParams(float R, float r) {
    _coeffs = {std::array<float, 3>{-R / (2 * r), 1.0f, R}, std::array<float, 3>{1.0f, 0.0f, -r},
               std::array<float, 3>{R / (2 * r), 1.0f, -R}, std::array<float, 3>{-R / (2 * r), 1.0f, -R},
               std::array<float, 3>{1.0f, 0.0f, r},         std::array<float, 3>{R / (2 * r), 1.0f, R}};
  }
  std::array<std::array<float, 3>, 6> get_coeffs() { return _coeffs; }

 private:
  std::array<std::array<float, 3>, 6> _coeffs;
};

/**
 * @brief Finds the distance from an XZ point to the nearest included hexagon border line.
 *
Precomputes line coefficients and normalization factors from the circumradius R and
inradius r. Use `exclude_border_set` to skip specific zero-based border indices.
 */
class PointToLineDistance_EquationBased {
 public:
  PointToLineDistance_EquationBased(std::set<int> exclude_border_set, float R, float r)
      : _exclude_border_set(exclude_border_set), _R(R), _r(r) {
    auto [coeffs, coeffs_precalc] = get_border_line_coeffs(_R, _r, _exclude_border_set);
    _coeffs = coeffs;
    _coeffs_precalc = coeffs_precalc;
  }

  float calc(float x, float z) {
    float distance = std::numeric_limits<float>::max();
    for (unsigned int i = 0; i < _coeffs.size(); ++i) {
      distance =
          std::min(distance, std::abs(_coeffs[i][0] * x + _coeffs[i][1] * z + _coeffs[i][2]) / _coeffs_precalc[i]);
    }
    return distance;
  }
  static std::pair<std::vector<std::array<float, 3>>, std::vector<float>> get_border_line_coeffs(
      float R, float r, std::set<int> exclude_border_set);

 private:
  std::set<int> _exclude_border_set;
  float _R;
  float _r;
  std::vector<std::array<float, 3>> _coeffs;
  std::vector<float> _coeffs_precalc;
};

/**
 * @brief Finds the distance from a 3D point to the nearest included polygon border line.
 *
Uses cross products with the lines through consecutive corners, including the line
from the last corner back to the first. Edge i starts at corner i. Use
`exclude_border_set` to skip specific edges.
 */
class PointToLineDistance_VectorMultBased {
 public:
  using Point = std::array<double, 3>;

  PointToLineDistance_VectorMultBased(std::set<int> exclude_border_set, std::vector<Point> points)
      : _exclude_border_set(std::move(exclude_border_set)), _points(std::move(points)) {}

  float calc(const Point& p) const;

 private:
  std::set<int> _exclude_border_set;
  std::vector<Point> _points;
};

}  // namespace sota
