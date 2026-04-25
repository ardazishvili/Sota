#pragma once

#include <algorithm>
#include <array>
#include <iterator>
#include <map>
#include <unordered_map>
#include <vector>
#include <string>

#include "misc/biome.h"
#include "tal/vector3.h"
#include "tal/vector3i.h"

namespace sota {

class TileMesh;
using Neighbours = std::vector<TileMesh*>;

std::string biome_to_string(Biome biome);

struct ClipOptions {
  bool left{false};
  bool right{false};
  bool up{false};
  bool down{false};
};

}  // namespace sota
