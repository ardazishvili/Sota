#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "terrain/terrain_state.h"

namespace sota {

// Snapshot conversions accept native value containers and Godot packed
// arrays. Reject an inconsistent or malformed field as a whole.
template <typename Point>
std::optional<geometry::Point> snapshot_point(const Point& point) {
  const geometry::Point result{static_cast<double>(point.x), static_cast<double>(point.y),
                               static_cast<double>(point.z)};
  if (!std::isfinite(result.x) || !std::isfinite(result.y) || !std::isfinite(result.z)) {
    return std::nullopt;
  }
  return result;
}

template <typename Points>
std::optional<std::vector<geometry::Point>> snapshot_points(const Points& points) {
  const auto count = static_cast<std::size_t>(points.size());
  std::vector<geometry::Point> result;
  result.reserve(count);
  for (std::size_t index = 0; index < count; ++index) {
    auto point = snapshot_point(points[static_cast<decltype(points.size())>(index)]);
    if (!point) {
      return std::nullopt;
    }
    result.push_back(*point);
  }
  return result;
}

template <typename Vertices>
std::optional<TerrainTriangleMesh> snapshot_triangles(const Vertices& vertices) {
  const auto count = static_cast<std::size_t>(vertices.size());
  if (count % 3 != 0) {
    return std::nullopt;
  }
  TerrainTriangleMesh result;
  result.reserve(count / 3);
  for (std::size_t index = 0; index < count; index += 3) {
    TerrainTriangle triangle{};
    for (std::size_t corner = 0; corner < 3; ++corner) {
      auto point = snapshot_point(vertices[static_cast<decltype(vertices.size())>(index + corner)]);
      if (!point) {
        return std::nullopt;
      }
      triangle[corner] = *point;
    }
    result.push_back(triangle);
  }
  return result;
}

inline std::optional<TileId> snapshot_tile_id_at(const std::vector<TileId>& ids, std::int64_t index) {
  if (index < 0 || static_cast<std::uint64_t>(index) >= ids.size()) {
    return std::nullopt;
  }
  return ids[static_cast<std::size_t>(index)];
}

template <typename Field, typename Values, typename Convert>
std::optional<Field> snapshot_tile_field(const std::vector<TileId>& ids, const Values& values, Convert convert) {
  if (ids.size() != static_cast<std::size_t>(values.size())) {
    return std::nullopt;
  }
  Field result;
  for (std::size_t index = 0; index < ids.size(); ++index) {
    std::optional<typename Field::mapped_type> value = convert(values[static_cast<decltype(values.size())>(index)]);
    if (!value || !result.emplace(ids[index], *value).second) {
      return std::nullopt;
    }
  }
  return result;
}

template <typename Values>
std::optional<TileScalarField> snapshot_scalar_field(const std::vector<TileId>& ids, const Values& values) {
  return snapshot_tile_field<TileScalarField>(ids, values, [](float value) -> std::optional<float> {
    if (!std::isfinite(value)) {
      return std::nullopt;
    }
    return value;
  });
}

template <typename Values>
std::optional<LandCoverField> snapshot_land_cover_field(const std::vector<TileId>& ids, const Values& values) {
  return snapshot_tile_field<LandCoverField>(ids, values, [](int value) -> std::optional<LandCover> {
    if (value < static_cast<int>(LandCover::NONE) || value > static_cast<int>(LandCover::TROPICAL_FOREST)) {
      return std::nullopt;
    }
    return static_cast<LandCover>(value);
  });
}

template <typename Values>
std::optional<TileFlagField> snapshot_flag_field(const std::vector<TileId>& ids, const Values& values) {
  return snapshot_tile_field<TileFlagField>(ids, values, [](int value) -> std::optional<bool> {
    if (value != 0 && value != 1) {
      return std::nullopt;
    }
    return value != 0;
  });
}

}  // namespace sota
