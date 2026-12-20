#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <vector>

#include "misc/hydrology_terrain.h"

namespace sota {

struct RiverFlow {
  std::optional<int> downstream;
  std::size_t runoff = 1;
  bool river = false;
};

// One entry per land tile. A river is a directed segment from the tile to its downstream neighbour.
using RiverRouting = std::map<int, RiverFlow>;

std::map<int, float> accumulate_weighted_runoff(const RiverRouting& routing, const std::map<int, float>& local_runoff);

void accumulate_river_runoff(RiverRouting& routing, std::size_t river_threshold = 8);

RiverRouting route_rivers(const HydrologyTerrain& terrain, std::size_t river_threshold = 8);
void select_river_channels(RiverRouting& routing, double runoff_threshold, std::size_t target_length,
                           const std::map<int, float>& weighted_runoff = {});

// Influence is 1 on a river tile and falls to 0 three land steps away.
std::map<int, float> river_proximity(const HydrologyTerrain& terrain, const RiverRouting& routing);

// Spread influence from sources to adjacent land, fading to zero three edges away.
std::map<int, float> tile_proximity(const HydrologyTerrain& terrain, const std::vector<int>& sources);

}  // namespace sota
