#include "core/grid_layout.h"

namespace sota {

GridLayout make_rectangular_layout(int height, int width) {
  GridLayout layout(height, std::vector<OffsetCoordinates>(width));
  for (int row = 0; row < height; ++row) {
    for (int col = 0; col < width; ++col) {
      layout[row][col] = {row, col};
    }
  }
  return layout;
}

GridLayout make_hexagonal_layout(int size) {
  GridLayout layout(size * 2 + 1);
  const auto first_r = [size](int q) { return q <= 0 ? -size - q : -size; };
  const auto last_r = [size](int q) { return q <= 0 ? size : size - q; };
  for (int q = -size; q <= size; ++q) {
    for (int r = first_r(q); r <= last_r(q); ++r) {
      auto offset = cubeToOffset({q, r, -q - r});
      if (size % 2 != 0 && offset.row % 2 != 0) {
        ++offset.col;
      }
      const int row = offset.row + size;
      layout[row].push_back({row, offset.col + size});
    }
  }
  return layout;
}

int rectangular_tile_id(int row, int col, int width) { return row * width + col; }

int hexagonal_tile_id(int row, int col, int size) { return row * (size * 2 + 1) + col; }

}  // namespace sota
