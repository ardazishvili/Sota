#pragma once

#include <array>
#include <cmath>
#include <cstdint>

namespace sota {

template <typename Coordinate>
std::array<std::int32_t, 3> quantize_vertex(Coordinate x, Coordinate y, Coordinate z, float step) {
  return {static_cast<std::int32_t>(std::round(x / step)), static_cast<std::int32_t>(std::round(y / step)),
          static_cast<std::int32_t>(std::round(z / step))};
}

template <typename Groups>
void smooth_grouped_normals(const Groups& groups) {
  typename Groups::value_type merged;
  for (const auto& group : groups) {
    for (const auto& [vertex, normals] : group) {
      auto& members = merged[vertex];
      members.insert(members.end(), normals.begin(), normals.end());
    }
  }

  for (const auto& [vertex, members] : merged) {
    if (members.empty()) {
      continue;
    }

    using Scalar = decltype(members.front()->x);
    Scalar x = 0;
    Scalar y = 0;
    Scalar z = 0;
    for (const auto* normal : members) {
      x += normal->x;
      y += normal->y;
      z += normal->z;
    }
    const auto count = static_cast<Scalar>(members.size());
    x /= count;
    y /= count;
    z /= count;

    const Scalar length_squared = x * x + y * y + z * z;
    if (length_squared == 0) {
      x = y = z = 0;
    } else {
      const Scalar length = std::sqrt(length_squared);
      x /= length;
      y /= length;
      z /= length;
    }

    for (auto* normal : members) {
      normal->x = x;
      normal->y = y;
      normal->z = z;
    }
  }
}

}  // namespace sota
