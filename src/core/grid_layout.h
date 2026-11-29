#pragma once

#include <vector>

#include "misc/cube_coordinates.h"

namespace sota {

using GridLayout = std::vector<std::vector<OffsetCoordinates>>;

GridLayout make_rectangular_layout(int height, int width);
GridLayout make_hexagonal_layout(int size);
int rectangular_tile_id(int row, int col, int width);
int hexagonal_tile_id(int row, int col, int size);

}  // namespace sota
