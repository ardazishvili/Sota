#pragma once

#include <algorithm>
#include <cmath>

namespace sota::mesh_height {

template <typename Point>
auto radius(const Point& point) {
  return std::sqrt(point.x * point.x + point.y * point.y + point.z * point.z);
}

template <typename Point, typename Scalar>
Point move_radially(Point point, Scalar distance) {
  const auto length = radius(point);
  if (length != 0) {
    const auto unit_x = point.x / length;
    const auto unit_y = point.y / length;
    const auto unit_z = point.z / length;
    point.x += unit_x * distance;
    point.y += unit_y * distance;
    point.z += unit_z * distance;
  }
  return point;
}

inline void extend_bounds(float height, float& minimum, float& maximum) {
  minimum = std::min(minimum, height);
  maximum = std::max(maximum, height);
}

inline float hill_weight(float distance, float cutoff) {
  return (cutoff - std::min(cutoff, distance)) / cutoff;
}

template <typename Point>
Point shift_compress_flat(Point point, float shift, float compression, float offset) {
  point.y += shift;
  point.y *= compression;
  point.y += offset;
  return point;
}

template <typename Point>
Point compress_volume(const Point& point, const Point& initial, float compression) {
  return move_radially(initial, (radius(point) - radius(initial)) * compression);
}

template <typename Point>
Point apply_flat_sample(Point point, const Point& normal, float sample, float& minimum, float& maximum) {
  point.x += normal.x * sample;
  point.y += normal.y * sample;
  point.z += normal.z * sample;
  extend_bounds(point.y, minimum, maximum);
  return point;
}

template <typename Point>
Point project_volume(Point point) {
  return move_radially(point, 1 - radius(point));
}

template <typename Point>
Point apply_volume_sample(const Point& projected, float sample, float& minimum, float& maximum) {
  const auto result = move_radially(projected, sample);
  extend_bounds(radius(result) - radius(projected), minimum, maximum);
  return result;
}

template <typename Point>
Point apply_flat_hill(Point point, float cutoff) {
  const float distance = std::sqrt(point.x * point.x + point.z * point.z);
  point.y *= std::lerp(1.0f, 3.0f, hill_weight(distance, cutoff));
  return point;
}

template <typename Point>
Point apply_volume_hill(const Point& point, const Point& center, float cutoff, float circumradius) {
  const auto x = point.x - center.x;
  const auto y = point.y - center.y;
  const auto z = point.z - center.z;
  const Point cross(center.y * z - center.z * y, center.z * x - center.x * z, center.x * y - center.y * x);
  const float distance = radius(cross) / radius(center);
  const float height = std::lerp(0.0f, circumradius / 4.0f, hill_weight(distance * 1.2, cutoff));
  return move_radially(point, height);
}

}  // namespace sota::mesh_height
