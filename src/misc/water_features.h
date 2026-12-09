#pragma once

#include <string>
#include <vector>

#include "misc/hydrology_terrain.h"

namespace sota {

enum class TerrainTopology { Bounded, Closed };
enum class WaterBodyType { Lake, Ocean };

struct ShorelineEdge {
  int land_tile;
  int water_tile;
};

struct WaterBody {
  WaterBodyType type;
  std::vector<int> tiles;
  std::string name;
};

struct WaterFeatures {
  std::vector<ShorelineEdge> shorelines;
  std::vector<WaterBody> bodies;
};

WaterFeatures classify_water_features(const HydrologyTerrain& terrain, TerrainTopology topology);

}  // namespace sota
