#pragma once

#include "terrain/terrain_snapshot_summary.h"

namespace sota {

// Portable comparison data, preserving absent fields and native tile IDs.
Dictionary make_terrain_snapshot_data(const TerrainState& state);

}  // namespace sota
