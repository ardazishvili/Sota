#pragma once

#include <map>
#include <vector>

namespace sota {

class SotaMesh;

struct HydrologyTile {
  float elevation;
  bool water;
  bool boundary;
  std::vector<int> neighbours;
};

// IDs identify tiles within one generated terrain.
using HydrologyTerrain = std::map<int, HydrologyTile>;

float hydrology_elevation(const SotaMesh& mesh);

}  // namespace sota
