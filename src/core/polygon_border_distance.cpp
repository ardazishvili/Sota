#include "core/polygon_border_distance.h"

#include <cstddef>

namespace sota {

std::pair<std::vector<std::array<float, 3>>, std::vector<float>>
PointToLineDistance_EquationBased::get_border_line_coeffs(float R, float r, std::set<int> exclude_border_set) {
  const auto all = HexBorderLineParams(R, r).get_coeffs();
  std::vector<std::array<float, 3>> coeffs;
  std::vector<float> lengths;
  for (int i = 0; i < static_cast<int>(all.size()); ++i) {
    if (exclude_border_set.contains(i)) {
      continue;
    }
    const auto& line = all[i];
    coeffs.push_back(line);
    lengths.push_back(std::sqrt(line[0] * line[0] + line[1] * line[1]));
  }
  return {std::move(coeffs), std::move(lengths)};
}

float PointToLineDistance_VectorMultBased::calc(const Point& p) const {
  float distance = std::numeric_limits<float>::max();
  for (std::size_t i = 0; i < _points.size(); ++i) {
    if (_exclude_border_set.contains(static_cast<int>(i))) {
      continue;
    }
    const auto& start = _points[i];
    const auto& end = _points[(i + 1) % _points.size()];
    const double x = start[0] - end[0], y = start[1] - end[1], z = start[2] - end[2];
    const double px = p[0] - end[0], py = p[1] - end[1], pz = p[2] - end[2];
    const double cross_x = py * z - pz * y;
    const double cross_y = pz * x - px * z;
    const double cross_z = px * y - py * x;
    const double length = std::sqrt(x * x + y * y + z * z);
    const double cross_length = std::sqrt(cross_x * cross_x + cross_y * cross_y + cross_z * cross_z);
    distance = std::min(distance, static_cast<float>(cross_length / length));
  }
  return distance;
}

}  // namespace sota
