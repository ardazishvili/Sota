#pragma once

#include <algorithm>
#include <array>
#include <limits>

#include "misc/climate_sampler.h"
#include "polyhedron/prism_polyhedron.h"
#include "ridge_impl/ridge_hex_grid.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

namespace sota::tests {

TEST_CASE("[Sota][SceneTree] Seeded climate samples are stable across traversal order") {
  const ClimateSamplingSettings settings{137};
  const ClimateSampler first(settings);
  const ClimateSampler repeated(settings);
  const ClimateSampler different_seed(ClimateSamplingSettings{138});

  const std::array<Vector3, 3> centers{
      Vector3(3.0, -5.0, 7.0), Vector3(-11.0, 8.0, 4.0), Vector3(21.0, 3.0, -9.0),
  };
  const std::array grid{first.sample_grid(centers[0]), first.sample_grid(centers[1]), first.sample_grid(centers[2])};
  const std::array globe{first.sample_polyhedron(centers[0]), first.sample_polyhedron(centers[1]),
                         first.sample_polyhedron(centers[2])};
  bool seed_changes_grid = false;
  bool seed_changes_globe = false;
  for (int i = static_cast<int>(centers.size()) - 1; i >= 0; --i) {
    const auto flat = repeated.sample_grid(centers[i] + Vector3(0, 10, 0));
    const auto sphere = repeated.sample_polyhedron(centers[i]);
    const auto other_flat = different_seed.sample_grid(centers[i]);
    const auto other_sphere = different_seed.sample_polyhedron(centers[i]);
    REQUIRE(grid[i]);
    REQUIRE(globe[i]);
    REQUIRE(flat);
    REQUIRE(sphere);
    REQUIRE(other_flat);
    REQUIRE(other_sphere);
    CHECK(flat->moisture == grid[i]->moisture);
    CHECK(flat->temperature == grid[i]->temperature);
    CHECK(sphere->moisture == globe[i]->moisture);
    CHECK(sphere->temperature == globe[i]->temperature);
    CHECK(classify_climate(Biome::PLAIN, *flat).has_value());
    CHECK(classify_climate(Biome::PLAIN, *sphere).has_value());
    seed_changes_grid |= other_flat->moisture != flat->moisture || other_flat->temperature != flat->temperature;
    seed_changes_globe |=
        other_sphere->moisture != sphere->moisture || other_sphere->temperature != sphere->temperature;
  }
  CHECK(seed_changes_grid);
  CHECK(seed_changes_globe);

  ClimateSamplingSettings invalid_settings;
  invalid_settings.moisture_frequency = 0.0f;
  const ClimateSampler invalid(invalid_settings);
  CHECK_FALSE(invalid.sample_grid(centers[0]));
  CHECK_FALSE(first.sample_polyhedron(Vector3(0, std::numeric_limits<float>::infinity(), 0)));
}

TEST_CASE("[Sota][SceneTree] Shared climate settings refresh overlays without replacing meshes") {
  auto* grid = memnew(HexagonalRidgeHexGrid);
  auto* globe = memnew(PrismPolyhedron);
  auto root = SceneTree::get_singleton()->get_root();
  root->add_child(grid);
  root->add_child(globe);

  Ref<FastNoiseLite> noise;
  noise.instantiate();
  noise->set_seed(137);
  noise->set_frequency(0.35f);
  grid->set_biomes_noise(noise);
  grid->set_size(3);
  globe->set_biomes_noise(noise);
  CHECK(grid->get_climate_overlay().is_empty());
  CHECK(globe->get_climate_overlay().is_empty());

  Ref<ClimateSettings> shared;
  shared.instantiate();
  shared->set_seed(137);
  shared->set_moisture_cutoffs(Vector2(0.30f, 0.60f));
  grid->set_climate_settings(shared);
  globe->set_climate_settings(shared);

  const Array original_grid = grid->get_climate_overlay();
  const Array original_globe = globe->get_climate_overlay();
  REQUIRE(original_grid.size() == grid->get_biome_preview_tiles().size());
  REQUIRE(original_globe.size() == globe->get_biome_preview_tiles().size());
  REQUIRE(original_grid.size() > 0);
  REQUIRE(original_globe.size() > 0);
  const auto grid_tile_id = grid->get_child(0, false)->get_instance_id();
  const auto globe_tile_id = globe->get_child(0)->get_instance_id();

  shared->set_moisture_cutoffs(Vector2(0.01f, 0.02f));
  for (const auto& terrain : {static_cast<Node3D*>(grid), static_cast<Node3D*>(globe)}) {
    const Array tiles = terrain->call("get_biome_preview_tiles");
    const Array overlay = terrain->call("get_climate_overlay");
    bool has_land = false;
    for (int i = 0; i < overlay.size(); ++i) {
      const Array tile = tiles[i];
      const Dictionary climate = overlay[i];
      const bool water = static_cast<int>(tile[0]) == static_cast<int>(Biome::WATER);
      CHECK((static_cast<int>(climate["land_cover"]) == static_cast<int>(LandCover::NONE)) == water);
      has_land |= !water;
    }
    CHECK(has_land);
  }
  CHECK(grid->get_climate_overlay() != original_grid);
  CHECK(globe->get_climate_overlay() != original_globe);
  CHECK(grid->get_child(0, false)->get_instance_id() == grid_tile_id);
  CHECK(globe->get_child(0)->get_instance_id() == globe_tile_id);

  shared->set_moisture_cutoffs(Vector2(0.30f, 0.60f));
  CHECK(grid->get_climate_overlay() == original_grid);
  CHECK(globe->get_climate_overlay() == original_globe);
  grid->call("init");
  globe->call("init");
  CHECK(grid->get_climate_overlay() == original_grid);
  CHECK(globe->get_climate_overlay() == original_globe);

  Ref<ClimateSettings> replacement;
  replacement.instantiate();
  grid->set_climate_settings(replacement);
  const auto replacement_overlay = grid->get_climate_overlay();
  shared->set_moisture_cutoffs(Vector2(0.01f, 0.02f));
  CHECK(grid->get_climate_overlay() == replacement_overlay);
  CHECK_FALSE(shared->is_connected("changed", Callable(grid, "_refresh_climate_overlay")));
  grid->set_climate_settings({});
  globe->set_climate_settings({});
  CHECK(grid->get_climate_overlay().is_empty());
  CHECK(globe->get_climate_overlay().is_empty());
}

TEST_CASE("[Sota][SceneTree] Hydrology uses full terrain adjacency after biome edits") {
  auto* grid = memnew(RectRidgeHexGrid);
  auto* globe = memnew(PrismPolyhedron);
  auto root = SceneTree::get_singleton()->get_root();
  root->add_child(grid);
  root->add_child(globe);
  grid->set_width(3);
  grid->set_height(3);
  globe->call("init");

  grid->set_biomes("PPPPWPPPP", 3, 3);
  const auto& terrain = grid->hydrology_terrain();
  REQUIRE(terrain.size() == 9);
  const int center_id = grid->calculate_id(1, 1);
  const auto& center = terrain.at(center_id);
  CHECK(center.water);
  CHECK_FALSE(center.boundary);
  REQUIRE(center.neighbours.size() == 6);
  for (const int neighbour : center.neighbours) {
    const auto& adjacent = terrain.at(neighbour);
    CHECK_FALSE(adjacent.water);
    CHECK(adjacent.boundary);
    CHECK(std::find(adjacent.neighbours.begin(), adjacent.neighbours.end(), center_id) != adjacent.neighbours.end());
  }

  const auto& routing = grid->river_routing();
  CHECK(routing.size() == 8);
  CHECK(routing.find(center_id) == routing.end());

  const auto& features = grid->water_features();
  REQUIRE(features.bodies.size() == 1);
  CHECK(features.bodies.front().type == WaterBodyType::Lake);
  REQUIRE(features.shorelines.size() == 6);
  for (const auto& edge : features.shorelines) {
    CHECK(edge.water_tile == center_id);
  }

  grid->set_biomes("PPPPPPPPP", 3, 3);
  CHECK_FALSE(terrain.at(center_id).water);
  CHECK(terrain.at(center_id).neighbours.size() == 6);
  CHECK(features.bodies.empty());
  CHECK(features.shorelines.empty());
  CHECK(routing.size() == 9);
  CHECK(routing.find(center_id) != routing.end());

  const auto original_globe = globe->hydrology_terrain();
  REQUIRE_FALSE(original_globe.empty());
  globe->call("init");
  const auto& regenerated = globe->hydrology_terrain();
  REQUIRE(regenerated.size() == original_globe.size());
  for (const auto& [id, tile] : original_globe) {
    const auto regenerated_tile = regenerated.find(id);
    REQUIRE(regenerated_tile != regenerated.end());
    CHECK_FALSE(tile.boundary);
    CHECK((tile.neighbours.size() == 5 || tile.neighbours.size() == 6));
    CHECK(regenerated_tile->second.neighbours == tile.neighbours);
  }
}

}  // namespace sota::tests
