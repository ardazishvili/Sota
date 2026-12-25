#include "terrain/terrain_snapshot_summary.h"

#include <algorithm>

#include "terrain_catalog.generated.h"

namespace sota {
namespace {

template <typename Value>
int64_t field_count(const Value& value) {
  if constexpr (requires { value.size(); }) {
    return static_cast<int64_t>(value.size());
  } else {
    return 1;
  }
}

int64_t field_count(const WaterFeatures& value) {
  return static_cast<int64_t>(value.bodies.size());
}

int64_t field_count(const WaterSurfaceGeometry& value) {
  return static_cast<int64_t>(value.water.size() + value.marshes.size() + value.shore_banks.size());
}

int64_t field_count(const RiverGeometryDiagnostics& value) {
  return static_cast<int64_t>(value.crossings.size());
}

}  // namespace

Dictionary make_terrain_snapshot_summary(const TerrainState& state) {
  Array available;
  Dictionary counts;
  visit_terrain_data(state, [&](const TerrainDataDescriptor& descriptor, const auto& field) {
    if (field) {
      const String name(descriptor.name.data());
      available.push_back(name);
      counts[name] = field_count(*field);
    }
  });
  Dictionary land_cover_counts;
  if (state.land_cover) {
    std::map<int, int64_t> covers;
    for (const auto& [id, cover] : *state.land_cover) {
      ++covers[static_cast<int>(cover)];
    }
    for (const auto& [cover, count] : covers) {
      land_cover_counts[cover] = count;
    }
  }
  int64_t river_segments = 0;
  if (state.selected_channels) {
    for (const auto& [id, flow] : *state.selected_channels) {
      river_segments += flow.river;
    }
  }
  Dictionary result;
  result["available"] = available;
  result["counts"] = counts;
  result["tile_count"] = state.base_geometry ? field_count(*state.base_geometry) : 0;
  result["basin_count"] = state.terminal_basins ? field_count(*state.terminal_basins) : 0;
  result["river_segments"] = river_segments;
  result["land_cover_counts"] = land_cover_counts;
  return result;
}

Array make_terrain_execution_trace(const TerrainExecutor& executor, TerrainExecutionProfileId profile) {
  Array trace;
  const auto found = std::ranges::find(terrain_execution_profiles, profile, &TerrainExecutionProfile::id);
  if (found == terrain_execution_profiles.end()) {
    return trace;
  }
  for (const auto& entry : executor.trace()) {
    const auto pass = std::ranges::find(found->passes, entry.id, &TerrainPass::id);
    Dictionary item;
    item["pass"] = String(pass->identifier.data());
    item["name"] = String(pass->name.data());
    item["stage"] = static_cast<int>(entry.id);
    switch (entry.status) {
      case TerrainPassStatus::Executed: item["status"] = "executed"; break;
      case TerrainPassStatus::Reused: item["status"] = "reused"; break;
      case TerrainPassStatus::Skipped: item["status"] = "skipped"; break;
      case TerrainPassStatus::Failed: item["status"] = "failed"; break;
      case TerrainPassStatus::Blocked: item["status"] = "blocked"; break;
    }
    item["milliseconds"] = entry.milliseconds;
    trace.push_back(item);
  }
  return trace;
}

}  // namespace sota
