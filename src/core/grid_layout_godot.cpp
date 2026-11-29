#include "core/hexagonal_utility.h"
#include "core/rectangular_utility.h"

#include <vector>

#include "core/grid_layout.h"
#include "tal/vector3i.h"

namespace sota {
namespace {

std::vector<std::vector<Vector3i>> to_vector_layout(const GridLayout& layout) {
  std::vector<std::vector<Vector3i>> result;
  result.reserve(layout.size());
  for (const auto& cells : layout) {
    auto& row = result.emplace_back();
    row.reserve(cells.size());
    for (const auto& cell : cells) {
      row.emplace_back(cell.row, 0, cell.col);
    }
  }
  return result;
}

}  // namespace

std::vector<std::vector<Vector3i>> RectangularUtility::get_offset_coords_layout(int height, int width) {
  return to_vector_layout(make_rectangular_layout(height, width));
}

int RectangularUtility::calculate_id(int row, int col, int width) {
  return rectangular_tile_id(row, col, width);
}

std::vector<std::vector<Vector3i>> HexagonalUtility::get_offset_coords_layout(int size) {
  return to_vector_layout(make_hexagonal_layout(size));
}

int HexagonalUtility::calculate_id(int row, int col, int size) {
  return hexagonal_tile_id(row, col, size);
}

}  // namespace sota
