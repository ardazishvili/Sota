#pragma once

#include <vector>

#include "misc/river_routing.h"

namespace sota {

enum class TerminalBasinType { Marsh, Lake };

struct TerminalBasin {
  TerminalBasinType type;
  int sink;
  float surface_elevation;
  std::vector<int> tiles;
  // A path from the sink over the lowest rim to a different drainage basin or the map edge.
  std::vector<int> overflow;
};

// Runoff below the marsh threshold drains underground without a surface basin.
std::vector<TerminalBasin> build_terminal_basins(HydrologyTerrain& terrain, RiverRouting& routing,
                                                std::size_t marsh_threshold = 24, std::size_t lake_threshold = 80);

}  // namespace sota
