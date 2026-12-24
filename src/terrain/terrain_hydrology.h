#pragma once

#include "terrain/terrain_settings.h"
#include "terrain/terrain_state.h"

namespace sota {

// The native routing and basin algorithms retain their original semantics.
void calculate_grid_drainage(const TerrainState& inputs, TerrainState& outputs);
void calculate_grid_basins(const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings);
void select_grid_channels(const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings);

bool uses_precipitation_runoff(const TerrainState& state);
TileScalarField calculate_water_levels(const HydrologyTerrain& base, const WaterFeatures& water,
                                       const std::vector<TerminalBasin>& basins);
std::vector<TileId> wet_tile_order(const WaterFeatures& water, const std::vector<TerminalBasin>& basins);

}  // namespace sota
