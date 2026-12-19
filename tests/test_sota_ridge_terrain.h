#pragma once

#include <array>
#include <cmath>

#include "polyhedron/prism_polyhedron.h"
#include "ridge_impl/hill_mesh.h"
#include "ridge_impl/mountain_mesh.h"
#include "ridge_impl/plain_mesh.h"
#include "ridge_impl/ridge_hex_grid.h"
#include "ridge_impl/ridge_set_maker.h"
#include "ridge_impl/water_mesh.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

namespace sota::tests {
namespace {

void configure_sota_ridge_fixture(RidgeHexGrid &grid) {
  SceneTree::get_singleton()->get_root()->add_child(&grid);
  Ref<FastNoiseLite> noise;
  noise.instantiate();
  noise->set_seed(561);
  noise->set_frequency(0.4f);
  grid.set_hex_noise(noise);
  grid.set_divisions(2);
}

void check_sota_shared_edge(const TileMesh &first, const TileMesh &second) {
  const auto first_vertices = first.inner_mesh()->get_vertices();
  const auto second_vertices = second.inner_mesh()->get_vertices();
  constexpr real_t tolerance = 0.0001;
  PackedVector2Array shared_vertices;
  for (const Vector3 &left : first_vertices) {
    for (const Vector3 &right : second_vertices) {
      if (std::abs(left.x - right.x) < tolerance && std::abs(left.z - right.z) < tolerance) {
        CHECK(std::abs(left.y - right.y) < tolerance);
        const Vector2 position(left.x, left.z);
        if (!shared_vertices.has(position)) {
          shared_vertices.push_back(position);
        }
      }
    }
  }
  CHECK(shared_vertices.size() >= 2);
}

std::array<int, 4> count_sota_preview_biomes(const Array &tiles) {
  std::array<int, 4> counts{};
  for (int i = 0; i < tiles.size(); ++i) {
    const Array tile = tiles[i];
    const int biome = tile[0];
    REQUIRE(biome >= 0);
    REQUIRE(biome < static_cast<int>(counts.size()));
    ++counts[biome];
  }
  return counts;
}

void check_sota_grid_seams(HexagonalRidgeHexGrid &grid) {
  int mixed_edges = 0;
  for (int i = 0; i < grid.get_child_count(false); ++i) {
    auto *tile = Object::cast_to<BiomeTile>(grid.get_child(i, false));
    REQUIRE(tile != nullptr);
    for (const auto *neighbor : grid.get_neighbours(tile, std::nullopt)) {
      if (neighbor == nullptr || neighbor->tile()->id() <= tile->id()) {
        continue;
      }
      const auto *adjacent_tile = Object::cast_to<BiomeTile>(neighbor->tile());
      REQUIRE(adjacent_tile != nullptr);
      if (tile->biome() != adjacent_tile->biome()) {
        ++mixed_edges;
      }
      check_sota_shared_edge(*tile->mesh().ptr(), *neighbor);
    }
  }
  CHECK(mixed_edges > 0);
}


}  // namespace

TEST_CASE("[Sota][SceneTree] Rectangular ridge terrain connects neighboring mountain meshes") {
  auto *grid = memnew(RectRidgeHexGrid);
  configure_sota_ridge_fixture(*grid);
  grid->set_height(2);
  grid->set_width(2);
  grid->set_biomes("MMWH", 2, 2);
  REQUIRE(grid->get_child_count(false) == 4);

  GroupOfRidgeMeshes terrain_meshes;
  for (int i = 0; i < grid->get_child_count(false); ++i) {
    const auto *tile = Object::cast_to<BiomeTile>(grid->get_child(i, false));
    REQUIRE(tile != nullptr);
    auto *mesh = Object::cast_to<RidgeMesh>(tile->mesh().ptr());
    REQUIRE(mesh != nullptr);
    terrain_meshes.push_back(mesh);
  }
  CHECK(Object::cast_to<MountainMesh>(terrain_meshes[0]) != nullptr);
  CHECK(Object::cast_to<MountainMesh>(terrain_meshes[1]) != nullptr);
  CHECK(Object::cast_to<WaterMesh>(terrain_meshes[2]) != nullptr);
  CHECK(Object::cast_to<HillMesh>(terrain_meshes[3]) != nullptr);

  auto &mountains = grid->get_groups_by_biome(Biome::MOUNTAIN);
  REQUIRE(mountains.size() == 1);
  CHECK(mountains.front().has_ridge_set());
  REQUIRE(mountains.front().size() == 2);
  auto *first = terrain_meshes[0];
  auto *second = terrain_meshes[1];
  CHECK(mountains.front().has(first));
  CHECK(mountains.front().has(second));

  GroupOfRidgeMeshes group = mountains.front().meshes();
  const float offset = grid->get_ridge_top_offset();
  const auto connections = RidgeSetMaker(group).construct(offset);
  REQUIRE(connections.size() == 1);
  const auto endpoints = connections.front().get();
  const Vector3 start = endpoints.first.coord;
  const Vector3 end = endpoints.second.coord;
  const Vector3 first_center = first->get_center() + Vector3(0, offset, 0);
  const Vector3 second_center = second->get_center() + Vector3(0, offset, 0);
  CHECK(((start.is_equal_approx(first_center) && end.is_equal_approx(second_center)) ||
         (start.is_equal_approx(second_center) && end.is_equal_approx(first_center))));

  RidgeSet ridges(RidgeConfig{});
  ridges.create_dfs_random(group, offset, grid->get_divisions());
  REQUIRE_FALSE(ridges.ridges()->empty());
  CHECK(ridges.ridges()->front().start().is_equal_approx(start));
  CHECK(ridges.ridges()->back().end().is_equal_approx(end));

  check_sota_shared_edge(*first, *second);
}

TEST_CASE("[Sota][SceneTree] Hexagonal ridge terrain generates seven plain meshes") {
  auto *grid = memnew(HexagonalRidgeHexGrid);
  configure_sota_ridge_fixture(*grid);
  grid->set_size(1);
  grid->set_biomes("PPPPPPP", 1);
  REQUIRE(grid->get_child_count(false) == 7);
  CHECK(grid->get_hex_meshes().size() == 7);
  for (int i = 0; i < grid->get_child_count(false); ++i) {
    const auto *tile = Object::cast_to<BiomeTile>(grid->get_child(i, false));
    REQUIRE(tile != nullptr);
    CHECK(tile->biome() == Biome::PLAIN);
    CHECK(Object::cast_to<PlainMesh>(tile->mesh().ptr()) != nullptr);
  }
}

TEST_CASE("[Sota][SceneTree] Shared biome settings refresh previews and restore defaults") {
  auto *grid = memnew(HexagonalRidgeHexGrid);
  configure_sota_ridge_fixture(*grid);
  auto *polyhedron = memnew(PrismPolyhedron);
  SceneTree::get_singleton()->get_root()->add_child(polyhedron);

  Ref<FastNoiseLite> noise;
  noise.instantiate();
  noise->set_seed(137);
  noise->set_frequency(0.35f);
  grid->set_biomes_noise(noise);
  grid->set_size(2);
  polyhedron->set_biomes_noise(noise);

  const Array grid_tiles = grid->get_biome_preview_tiles();
  const Array polyhedron_tiles = polyhedron->get_biome_preview_tiles();
  REQUIRE(grid_tiles.size() == 19);
  REQUIRE(polyhedron_tiles.size() == 42);
  const auto grid_defaults = count_sota_preview_biomes(grid_tiles);
  const auto polyhedron_defaults = count_sota_preview_biomes(polyhedron_tiles);

  Ref<BiomeSettings> shared;
  shared.instantiate();
  grid->set_biome_settings(shared);
  polyhedron->set_biome_settings(shared);
  CHECK(count_sota_preview_biomes(grid->get_biome_preview_tiles()) == grid_defaults);
  CHECK(count_sota_preview_biomes(polyhedron->get_biome_preview_tiles()) == polyhedron_defaults);

  shared->set_elevation_range(Vector2(-1, 1));
  shared->set_thresholds(Vector3(1, 1, 1));
  const auto water = static_cast<int>(Biome::WATER);
  const auto mountain = static_cast<int>(Biome::MOUNTAIN);
  CHECK(count_sota_preview_biomes(grid->get_biome_preview_tiles())[water] == grid_tiles.size());
  CHECK(count_sota_preview_biomes(polyhedron->get_biome_preview_tiles())[water] == polyhedron_tiles.size());

  Ref<BiomeSettings> replacement;
  replacement.instantiate();
  replacement->set_elevation_range(Vector2(-1, 1));
  replacement->set_thresholds(Vector3(1, 1, 1));
  grid->set_biome_settings(replacement);
  shared->set_thresholds(Vector3(0, 0, 0));
  CHECK_FALSE(shared->is_connected("changed", Callable(grid, "init")));
  CHECK(count_sota_preview_biomes(grid->get_biome_preview_tiles())[water] == grid_tiles.size());
  CHECK(count_sota_preview_biomes(polyhedron->get_biome_preview_tiles())[mountain] == polyhedron_tiles.size());

  grid->set_biome_settings({});
  polyhedron->set_biome_settings({});
  CHECK(count_sota_preview_biomes(grid->get_biome_preview_tiles()) == grid_defaults);
  CHECK(count_sota_preview_biomes(polyhedron->get_biome_preview_tiles()) == polyhedron_defaults);
}

TEST_CASE("[Sota][SceneTree] Ridge grid aligns shared edges on first generation and after painting") {
  auto *grid = memnew(HexagonalRidgeHexGrid);
  configure_sota_ridge_fixture(*grid);
  Ref<FastNoiseLite> biome_noise;
  biome_noise.instantiate();
  biome_noise->set_noise_type(FastNoiseLite::TYPE_PERLIN);
  biome_noise->set_frequency(0.3458f);
  grid->set_biomes_noise(biome_noise);
  grid->set_size(5);
  REQUIRE(grid->get_child_count(false) == 91);
  check_sota_grid_seams(*grid);

  auto *tile = Object::cast_to<BiomeTile>(grid->get_child(0, false));
  REQUIRE(tile != nullptr);
  const auto new_biome = tile->biome() == Biome::WATER ? Biome::MOUNTAIN : Biome::WATER;
  Ref<Terraformer> brush;
  brush.instantiate();
  grid->set_terraformer(brush);
  brush->set_biome_to_set(static_cast<int>(new_biome));
  brush->process(tile->row(), tile->col());
  CHECK(tile->biome() == new_biome);
  check_sota_grid_seams(*grid);
}

}  // namespace sota::tests
