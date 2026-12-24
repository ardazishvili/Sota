#pragma once

#include "terrain/terrain_state.h"

namespace sota {

// Join each dry edge to its adjacent water level and extend native river
// ribbon crossings down to the water surface. All geometry is terrain-local.
bool prepare_shore_geometry(const TerrainState& inputs, const TerrainTriangleMesh& river,
                            float diameter, WaterSurfaceGeometry& output);

}  // namespace sota
