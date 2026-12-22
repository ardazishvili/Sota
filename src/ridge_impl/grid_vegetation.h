#pragma once

#include "terrain/terrain_settings.h"
#include "terrain/terrain_state.h"

namespace sota {

VegetationInstances calculate_grid_vegetation(const TerrainState& inputs, const TerrainSettings& settings,
    const WaterSurfaceGeometry& water, const TerrainTriangleMesh& rivers, const std::vector<TileId>& ids);

}  // namespace sota
