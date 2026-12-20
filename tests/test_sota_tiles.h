#pragma once

#include <algorithm>

#include "core/hex_mesh.h"
#include "honeycomb/honeycomb.h"
#include "misc/polyhedron_tile.h"
#include "ridge_impl/hill_mesh.h"
#include "ridge_impl/plain_mesh.h"
#include "ridge_impl/ridge_hex_grid.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

namespace sota::tests {

TEST_CASE("[Sota][SceneTree] Generated tiles retain their mesh associations") {
  auto root = SceneTree::get_singleton()->get_root();
  auto *parent = memnew(Node3D);
  root->add_child(parent);
  const HexMeshParams params{23, 1, Orientation::Plane, TesselationMode::Iterative};
  const Ref<SimpleMesh> mesh(memnew(SimpleMesh(make_unit_hexagon(), params)));
  const auto *polyhedron_tile = memnew(PolyhedronTile(mesh, parent));
  CHECK(polyhedron_tile->mesh().ptr() == mesh.ptr());
  CHECK(mesh->tile() == polyhedron_tile);
  CHECK(polyhedron_tile->id() == 23);

  auto *grid = memnew(RectHoneycomb);
  root->add_child(grid);
  grid->set_divisions(1);
  grid->set_height(1);
  grid->set_width(1);
  REQUIRE(grid->get_child_count() == 2);
  const auto *honeycomb_tile = dynamic_cast<HoneycombTile *>(grid->get_child(0));
  REQUIRE(honeycomb_tile != nullptr);
  const Ref<TileMesh> walls = honeycomb_tile->mesh();
  REQUIRE(walls.is_valid());
  CHECK(walls->tile() == honeycomb_tile);
  CHECK(Object::cast_to<HoneycombCell>(walls.ptr()) != nullptr);
  CHECK(honeycomb_tile->honey_mesh().is_valid());
}

TEST_CASE("[Sota][SceneTree] Terraformer replaces the selected biome mesh and preserves neighboring tiles") {
  auto *grid = memnew(RectRidgeHexGrid);
  SceneTree::get_singleton()->get_root()->add_child(grid);
  Ref<FastNoiseLite> noise;
  noise.instantiate();
  noise->set_seed(183);
  noise->set_frequency(0.4f);
  grid->set_hex_noise(noise);
  grid->set_divisions(1);
  grid->set_height(2);
  grid->set_width(2);
  grid->set_biomes("PPPP", 2, 2);
  REQUIRE(grid->get_child_count(false) == 4);

  auto *selected = Object::cast_to<BiomeTile>(grid->get_child(0, false));
  auto *neighbor = Object::cast_to<BiomeTile>(grid->get_child(1, false));
  REQUIRE(selected != nullptr);
  REQUIRE(neighbor != nullptr);
  const Ref<TileMesh> before = selected->mesh();
  const Ref<TileMesh> neighbor_mesh = neighbor->mesh();
  REQUIRE(Object::cast_to<PlainMesh>(before.ptr()) != nullptr);
  CHECK(before->tile() == selected);
  const auto original_neighbors = selected->neighbours();
  REQUIRE(std::find(original_neighbors.begin(), original_neighbors.end(), neighbor_mesh.ptr()) !=
          original_neighbors.end());

  Ref<Terraformer> terraformer;
  terraformer.instantiate();
  terraformer->set_biome_to_set(static_cast<int>(Biome::HILL));
  grid->set_terraformer(terraformer);
  REQUIRE(grid->_tile_processors.size() == 1);
  REQUIRE(grid->_tile_processors.front().ptr() == terraformer.ptr());
  grid->_tile_processors.front()->process(selected->row(), selected->col());

  CHECK(selected->biome() == Biome::HILL);
  CHECK(selected->mesh().ptr() != before.ptr());
  REQUIRE(Object::cast_to<HillMesh>(selected->mesh().ptr()) != nullptr);
  CHECK(selected->mesh()->tile() == selected);
  CHECK(neighbor->biome() == Biome::PLAIN);
  CHECK(neighbor->mesh().ptr() == neighbor_mesh.ptr());
  CHECK(neighbor_mesh->tile() == neighbor);
  const auto adjacent_meshes = grid->get_neighbours(selected, {});
  CHECK(std::find(adjacent_meshes.begin(), adjacent_meshes.end(), neighbor_mesh.ptr()) != adjacent_meshes.end());
  CHECK(grid->get_child_count(false) == 4);
}

}  // namespace sota::tests
