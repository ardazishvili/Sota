#pragma once

#include <cmath>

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

}  // namespace

TEST_CASE("[Sota][SceneTree] Rectangular ridge terrain connects neighboring mountain meshes") {
  auto *grid = memnew(RectRidgeHexGrid);
  configure_sota_ridge_fixture(*grid);
  grid->set_height(2);
  grid->set_width(2);
  grid->set_biomes("MMWH", 2, 2);
  REQUIRE(grid->get_child_count() == 4);

  GroupOfRidgeMeshes terrain_meshes;
  for (int i = 0; i < grid->get_child_count(); ++i) {
    const auto *tile = Object::cast_to<BiomeTile>(grid->get_child(i));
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

  const auto first_vertices = first->inner_mesh()->get_vertices();
  const auto second_vertices = second->inner_mesh()->get_vertices();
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

TEST_CASE("[Sota][SceneTree] Hexagonal ridge terrain generates seven plain meshes") {
  auto *grid = memnew(HexagonalRidgeHexGrid);
  configure_sota_ridge_fixture(*grid);
  grid->set_size(1);
  grid->set_biomes("PPPPPPP", 1);
  REQUIRE(grid->get_child_count() == 7);
  CHECK(grid->get_hex_meshes().size() == 7);
  for (int i = 0; i < grid->get_child_count(); ++i) {
    const auto *tile = Object::cast_to<BiomeTile>(grid->get_child(i));
    REQUIRE(tile != nullptr);
    CHECK(tile->biome() == Biome::PLAIN);
    CHECK(Object::cast_to<PlainMesh>(tile->mesh().ptr()) != nullptr);
  }
}

}  // namespace sota::tests
