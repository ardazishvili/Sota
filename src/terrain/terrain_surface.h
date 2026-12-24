#pragma once

#include "terrain/terrain_settings.h"
#include "terrain/terrain_state.h"

namespace sota {

TerrainSurfaceAttributes calculate_grid_surface_attributes(const TerrainState& inputs,
    const TerrainSettings& settings, const std::vector<TileId>& ids);

}  // namespace sota
