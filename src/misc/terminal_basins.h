#pragma once

#include <map>
#include <vector>

#include "misc/river_routing.h"

namespace sota {

enum class TerminalBasinType { Marsh, Lake };

// Keep the rendered surface above the clipped terrain to avoid z-fighting.
inline constexpr double basin_surface_lift_factor = 0.035;

struct TerminalBasin {
  TerminalBasinType type;
  int sink;
  float surface_elevation;
  std::vector<int> tiles;
  // A path from the sink over the lowest rim to a different drainage basin or the map edge.
  std::vector<int> overflow;
};

// Runoff below the marsh threshold drains underground without a surface basin.
// An optional accumulated precipitation field supplies the thresholds' runoff units.
std::vector<TerminalBasin> build_terminal_basins(HydrologyTerrain& terrain, RiverRouting& routing,
                                                double marsh_threshold = 24, double lake_threshold = 80,
                                                const std::map<int, float>& weighted_runoff = {});

}  // namespace sota
