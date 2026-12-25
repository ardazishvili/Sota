#include "terrain/terrain_snapshot_data.h"

#include <ranges>
#include <type_traits>

#include "tal/godot_core.h"
#include "terrain_catalog.generated.h"

namespace sota {
namespace {

template <typename T>
Variant encode(const T& value);

template <typename... Fields>
Array record(const Fields&... fields) {
  Array result;
  (result.push_back(encode(fields)), ...);
  return result;
}

template <typename T>
Variant encode(const T& value) {
  if constexpr (std::is_same_v<T, std::string>) {
    return String(value.c_str());
  } else if constexpr (std::is_enum_v<T>) {
    return static_cast<int>(value);
  } else if constexpr (std::is_same_v<T, bool> || std::is_floating_point_v<T>) {
    return value;
  } else if constexpr (std::is_integral_v<T>) {
    return static_cast<int64_t>(value);
  } else if constexpr (requires { value.has_value(); }) {
    return value ? encode(*value) : Variant{};
  } else if constexpr (requires { value.first; value.second; }) {
    return record(value.first, value.second);
  } else if constexpr (std::ranges::range<T>) {
    Array result;
    for (const auto& member : value) {
      result.push_back(encode(member));
    }
    return result;
  } else if constexpr (std::is_same_v<T, geometry::Point>) {
    return record(value.x, value.y, value.z);
  } else if constexpr (std::is_same_v<T, BaseTerrainTile>) {
    return record(value.center, value.corners, value.triangles, value.summit);
  } else if constexpr (std::is_same_v<T, HydrologyTile>) {
    return record(value.elevation, value.water, value.boundary, value.neighbours);
  } else if constexpr (std::is_same_v<T, RiverFlow>) {
    return record(value.downstream, value.runoff, value.river);
  } else if constexpr (std::is_same_v<T, TerminalBasin>) {
    return record(value.type, value.sink, value.surface_elevation, value.tiles, value.overflow);
  } else if constexpr (std::is_same_v<T, WaterFeatures>) {
    return record(value.shorelines, value.bodies);
  } else if constexpr (std::is_same_v<T, ShorelineEdge>) {
    return record(value.land_tile, value.water_tile);
  } else if constexpr (std::is_same_v<T, WaterBody>) {
    return record(value.type, value.tiles, value.name);
  } else if constexpr (std::is_same_v<T, AuthoredRiverPath>) {
    return record(value.points, value.widths);
  } else if constexpr (std::is_same_v<T, WaterSurfaceGeometry>) {
    return record(value.water, value.marshes, value.shore_banks, value.river_mouths);
  } else if constexpr (std::is_same_v<T, TerrainRiverSegment>) {
    return record(value.upstream, value.downstream);
  } else if constexpr (std::is_same_v<T, RiverJunctionArm>) {
    return record(value.outward, value.outgoing, value.segment);
  } else if constexpr (std::is_same_v<T, RiverJunction>) {
    return record(value.position, value.tiles, value.arms);
  } else if constexpr (std::is_same_v<T, RiverGeometryDiagnostics>) {
    return record(value.crossings, value.junctions, value.submerged_tiles);
  } else if constexpr (std::is_same_v<T, TileSurfaceAttributes>) {
    return record(value.surface_cover, value.blend_neighbours, value.blend_inner_radius, value.blend_outer_radius,
                  value.snow_coverage, value.mountain_snowline);
  } else if constexpr (std::is_same_v<T, VegetationInstance>) {
    return record(value.tile_id, value.asset_id, value.position, value.rotation_radians, value.scale);
  } else {
    static_assert(sizeof(T) == 0, "Add a terrain comparison encoding for this type");
  }
}

}  // namespace

Dictionary make_terrain_snapshot_data(const TerrainState& state) {
  Dictionary result;
  visit_terrain_data(state, [&](const auto& descriptor, const auto& field) {
    result[String(descriptor.name.data())] = encode(field);
  });
  return result;
}

}  // namespace sota
