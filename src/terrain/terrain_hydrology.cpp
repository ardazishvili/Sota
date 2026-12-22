#include "terrain/terrain_hydrology.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace sota {

bool uses_precipitation_runoff(const TerrainState& state) {
  return state.precipitation && state.local_runoff && !state.local_runoff->empty();
}

void calculate_grid_drainage(const TerrainState& inputs, TerrainState& outputs) {
  auto& routing = outputs.initial_routing.emplace(route_rivers(*inputs.base_hydrology, std::numeric_limits<std::size_t>::max()));
  auto& local = outputs.local_runoff.emplace();
  for (const auto& [id, flow] : routing) {
    local.emplace(id, inputs.precipitation ? inputs.precipitation->at(id) : 1.0f);
  }
  outputs.initial_accumulated_runoff = accumulate_weighted_runoff(routing, local);
}

std::vector<TileId> wet_tile_order(const WaterFeatures& water, const std::vector<TerminalBasin>& basins) {
  std::vector<TileId> wet;
  for (const auto& body : water.bodies) {
    wet.insert(wet.end(), body.tiles.begin(), body.tiles.end());
  }
  for (const auto& basin : basins) {
    if (basin.type == TerminalBasinType::Marsh) {
      wet.insert(wet.end(), basin.tiles.begin(), basin.tiles.end());
    }
  }
  return wet;
}

TileScalarField calculate_water_levels(const HydrologyTerrain& base, const WaterFeatures& water,
                                       const std::vector<TerminalBasin>& basins) {
  TileScalarField generated;
  for (const auto& basin : basins) {
    if (basin.type == TerminalBasinType::Lake) {
      for (const int id : basin.tiles) {
        generated.emplace(id, basin.surface_elevation);
      }
    }
  }
  // Initial water uses the terrain datum. Connected generated basins use the lowest spill.
  TileScalarField levels;
  for (const auto& body : water.bodies) {
    float level = std::numeric_limits<float>::infinity();
    for (const int id : body.tiles) {
      if (base.at(id).water) {
        level = 0.0f;
        break;
      }
      if (const auto found = generated.find(id); found != generated.end()) {
        level = std::min(level, found->second);
      }
    }
    if (!std::isfinite(level)) {
      level = 0.0f;
    }
    for (const int id : body.tiles) {
      levels.emplace(id, level);
    }
  }
  return levels;
}

void calculate_grid_basins(const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings) {
  auto& terrain = outputs.final_hydrology.emplace(*inputs.base_hydrology);
  auto& routing = outputs.basin_routing.emplace(*inputs.initial_routing);
  const bool weighted = uses_precipitation_runoff(inputs);
  const TileScalarField empty;
  auto& basins = outputs.terminal_basins.emplace(build_terminal_basins(terrain, routing,
      weighted ? settings.marsh_runoff_threshold : 24.0f,
      weighted ? settings.lake_runoff_threshold : 80.0f,
      weighted ? *inputs.initial_accumulated_runoff : empty));
  auto& water = outputs.final_water_classification.emplace(classify_water_features(terrain, *inputs.topology));
  const auto wet = wet_tile_order(water, basins);
  outputs.wet_tiles.emplace(wet.begin(), wet.end());
  outputs.water_levels = calculate_water_levels(*inputs.base_hydrology, water, basins);
  // Retain every original local contribution, even after its tile is promoted
  // to a lake. The legacy channel preview used this full tile-aligned runoff.
  auto& accumulated = outputs.accumulated_runoff.emplace(accumulate_weighted_runoff(routing, *inputs.local_runoff));
  for (const auto& [id, tile] : terrain) {
    accumulated.try_emplace(id, 0.0f);
  }
}

void select_grid_channels(const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings) {
  auto terrain = *inputs.final_hydrology;
  auto links = *inputs.basin_routing;
  std::map<TileId, int> wet_regions;
  TileIdSet overflow_sources;
  int region = 0;
  for (const auto& body : inputs.final_water_classification->bodies) {
    for (const int id : body.tiles) {
      wet_regions[id] = region;
    }
    ++region;
  }
  for (const auto& basin : *inputs.terminal_basins) {
    if (basin.type == TerminalBasinType::Marsh) {
      for (const int id : basin.tiles) {
        wet_regions[id] = region;
      }
      ++region;
    }
    for (std::size_t index = 0; index + 1 < basin.overflow.size(); ++index) {
      overflow_sources.insert(basin.overflow[index]);
    }
  }
  for (const int id : *inputs.wet_tiles) {
    terrain.at(id).water = true;
  }
  for (const auto& [id, wet_region] : wet_regions) {
    const auto flow = links.find(id);
    if (flow != links.end() && flow->second.downstream) {
      const int next = *flow->second.downstream;
      if (!overflow_sources.contains(id) || (wet_regions.contains(next) && wet_regions.at(next) == wet_region)) {
        flow->second.downstream.reset();
      }
    }
  }
  // The native selector operates on land and wet tiles with a retained outlet.
  RiverRouting selection;
  for (const auto& [id, tile] : terrain) {
    const auto link = links.find(id);
    const auto next = link != links.end() ? link->second.downstream : std::nullopt;
    if (!tile.water || next) {
      selection.emplace(id, RiverFlow{next});
    }
  }
  const float threshold = uses_precipitation_runoff(inputs) ? settings.channel_runoff_threshold / settings.river_density
                                                           : std::round(8.0f / settings.river_density);
  select_river_channels(selection, threshold, static_cast<std::size_t>(std::round(8.0f * settings.river_length)),
                        *inputs.accumulated_runoff);
  // Preserve native basin routing/counts and mark only the selected segments.
  auto& selected = outputs.selected_channels.emplace(*inputs.basin_routing);
  for (auto& [id, flow] : selected) {
    const auto channel = selection.find(id);
    flow.river = channel != selection.end() && channel->second.river;
    if (flow.river) {
      flow.downstream = channel->second.downstream;
    }
  }
  auto& rivers = outputs.river_proximity.emplace(river_proximity(terrain, selection));
  auto& shores = outputs.shore_proximity.emplace(tile_proximity(terrain,
      wet_tile_order(*inputs.final_water_classification, *inputs.terminal_basins)));
  for (const auto& [id, tile] : terrain) {
    rivers.try_emplace(id, 0.0f);
    shores.try_emplace(id, 0.0f);
  }
}

}  // namespace sota
