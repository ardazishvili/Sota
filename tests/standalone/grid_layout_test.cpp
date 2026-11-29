#include <doctest/doctest.h>

#include <cstddef>
#include <set>
#include <vector>

#include "core/grid_layout.h"

namespace {

using sota::GridLayout;
using ColumnsByRow = std::vector<std::vector<int>>;

void check_layout(const GridLayout& layout, const ColumnsByRow& columns) {
  REQUIRE(layout.size() == columns.size());
  for (std::size_t row = 0; row < columns.size(); ++row) {
    CAPTURE(row);
    REQUIRE(layout[row].size() == columns[row].size());
    for (std::size_t index = 0; index < columns[row].size(); ++index) {
      CAPTURE(index);
      CHECK(layout[row][index].row == static_cast<int>(row));
      CHECK(layout[row][index].col == columns[row][index]);
    }
  }
}

void check_ids(const GridLayout& layout, int (*tile_id)(int, int, int), int dimension,
               const std::vector<int>& expected_ids) {
  std::vector<int> ids;
  std::set<int> unique_ids;
  for (const auto& row : layout) {
    for (const auto& cell : row) {
      const int id = tile_id(cell.row, cell.col, dimension);
      ids.push_back(id);
      CHECK(unique_ids.insert(id).second);
    }
  }
  CHECK(ids == expected_ids);
}

}  // namespace

TEST_CASE("Rectangular layouts have row-major coordinates and IDs") {
  const auto square = sota::make_rectangular_layout(2, 2);
  check_layout(square, {{0, 1}, {0, 1}});
  check_ids(square, sota::rectangular_tile_id, 2, {0, 1, 2, 3});

  const auto rectangle = sota::make_rectangular_layout(2, 3);
  check_layout(rectangle, {{0, 1, 2}, {0, 1, 2}});
  check_ids(rectangle, sota::rectangular_tile_id, 3, {0, 1, 2, 3, 4, 5});
}

TEST_CASE("Hexagonal layouts retain offset rows and stable IDs across odd and even sizes") {
  const auto center = sota::make_hexagonal_layout(0);
  check_layout(center, {{0}});
  check_ids(center, sota::hexagonal_tile_id, 0, {0});

  const auto one_ring = sota::make_hexagonal_layout(1);
  check_layout(one_ring, {{1, 2}, {0, 1, 2}, {1, 2}});
  check_ids(one_ring, sota::hexagonal_tile_id, 1, {1, 2, 3, 4, 5, 7, 8});

  const auto two_rings = sota::make_hexagonal_layout(2);
  check_layout(two_rings, {{1, 2, 3}, {0, 1, 2, 3}, {0, 1, 2, 3, 4}, {0, 1, 2, 3}, {1, 2, 3}});
  check_ids(two_rings, sota::hexagonal_tile_id, 2, {1, 2, 3, 5, 6, 7, 8, 10, 11, 12, 13, 14, 15, 16, 17, 18, 21, 22, 23});
}
