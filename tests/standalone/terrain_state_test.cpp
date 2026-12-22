#include "terrain/terrain_state.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <limits>

#include "core/grid_layout.h"
#include "terrain/terrain_settings.h"
#include "terrain/terrain_snapshot_availability.h"
#include "terrain/terrain_snapshot_conversion.h"

using namespace sota;

TEST_CASE("Terrain snapshot availability follows completed update boundaries") {
  TerrainSnapshotAvailability availability;
  CHECK_FALSE(availability.available_through());
  {
    auto update = availability.begin_update();
    update.complete();
  }
  CHECK_FALSE(availability.available_through());
  {
    auto update = availability.begin_update();
    update.complete(2);
  }
  CHECK(availability.available_through(2));
  CHECK_FALSE(availability.available_through(3));
  {
    auto outer = availability.begin_update();
    CHECK_FALSE(availability.available_through());
    {
      auto inner = availability.begin_update();
      inner.complete(4);
    }
    CHECK_FALSE(availability.available_through());
    outer.complete();
  }
  CHECK(availability.available_through(4));
  CHECK_FALSE(availability.available_through(5));
  {
    auto update = availability.begin_update();
    update.complete(1);
  }
  CHECK(availability.available_through(1));
  CHECK_FALSE(availability.available_through(2));
  {
    auto outer = availability.begin_update();
    {
      auto inner = availability.begin_update();
    }
    outer.complete(2);
  }
  CHECK_FALSE(availability.available_through());
  {
    auto update = availability.begin_update();
    update.complete(1);
  }
  CHECK(availability.available_through());
  {
    auto update = availability.begin_update();
  }
  CHECK_FALSE(availability.available_through());
}

TEST_CASE("Portable terrain snapshots validate native standard containers") {
  const std::vector<TileId> ids{7, 42};
  const std::vector<float> scalars{0.25f, 0.75f};
  const auto scalar_field = snapshot_scalar_field(ids, scalars);
  REQUIRE(scalar_field);
  CHECK(scalar_field->at(7) == doctest::Approx(0.25f));
  CHECK(scalar_field->at(42) == doctest::Approx(0.75f));
  const auto empty_field = snapshot_scalar_field(std::vector<TileId>{}, std::vector<float>{});
  REQUIRE(empty_field);
  CHECK(empty_field->empty());

  const auto flags = snapshot_flag_field(ids, std::vector<int>{0, 1});
  REQUIRE(flags);
  CHECK_FALSE(flags->at(7));
  CHECK(flags->at(42));

  const auto covers = snapshot_land_cover_field(
      ids, std::vector<int>{static_cast<int>(LandCover::NONE), static_cast<int>(LandCover::HOT_DESERT)});
  REQUIRE(covers);
  CHECK(covers->at(42) == LandCover::HOT_DESERT);
  CHECK(snapshot_tile_id_at(ids, 1) == 42);
  CHECK_FALSE(snapshot_tile_id_at(ids, -1));
  CHECK_FALSE(snapshot_tile_id_at(ids, 2));
  CHECK_FALSE(snapshot_scalar_field(ids, std::vector<float>{1.0f}));
  CHECK_FALSE(snapshot_scalar_field(std::vector<TileId>{7, 7}, scalars));
  CHECK_FALSE(snapshot_scalar_field(ids, std::vector<float>{std::numeric_limits<float>::infinity(), 1.0f}));
  CHECK_FALSE(snapshot_land_cover_field(ids, std::vector<int>{static_cast<int>(LandCover::NONE), 999}));
  CHECK_FALSE(snapshot_flag_field(ids, std::vector<int>{0, 2}));

  struct Point {
    double x, y, z;
  };
  const auto empty_points = snapshot_points(std::vector<Point>{});
  REQUIRE(empty_points);
  CHECK(empty_points->empty());
  CHECK_FALSE(snapshot_point(Point{0.0, std::numeric_limits<double>::quiet_NaN(), 1.0}));
  CHECK_FALSE(snapshot_triangles(std::vector<Point>{{0, 0, 0}, {1, 0, 0}}));
  CHECK_FALSE(
      snapshot_triangles(std::vector<Point>{{0, 0, 0}, {1, 0, 0}, {0, 1, std::numeric_limits<double>::infinity()}}));
  const auto empty_triangles = snapshot_triangles(std::vector<Point>{});
  REQUIRE(empty_triangles);
  CHECK(empty_triangles->empty());
  const auto triangles = snapshot_triangles(std::vector<Point>{{0, 0, 0}, {1, 0, 0}, {0, 1, 2}});
  REQUIRE(triangles);
  REQUIRE(triangles->size() == 1);
  CHECK(triangles->front()[2].z == 2.0);
}

TEST_CASE("Terrain state distinguishes unavailable results and valid empty results") {
  TerrainState state;
  CHECK_FALSE(state.selected_channels.has_value());
  CHECK_FALSE(state.terminal_basins.has_value());
  CHECK_FALSE(state.authored_rivers.has_value());

  state.selected_channels.emplace();
  state.terminal_basins.emplace();
  state.authored_rivers.emplace();
  REQUIRE(state.selected_channels.has_value());
  REQUIRE(state.terminal_basins.has_value());
  REQUIRE(state.authored_rivers.has_value());
  CHECK(state.selected_channels->empty());
  CHECK(state.terminal_basins->empty());
  CHECK(state.authored_rivers->empty());

  state.selected_channels.reset();
  CHECK_FALSE(state.selected_channels);
  CHECK(state.terminal_basins.has_value());
}

TEST_CASE("Terrain state preserves tile IDs when grid tiles are excluded") {
  TerrainSettings settings;
  settings.grid_size = 1;
  settings.excluded_tile_ids = {4};
  TerrainState state;
  state.topology = TerrainTopology::Bounded;
  state.base_biomes.emplace();
  state.base_geometry.emplace();

  const auto layout = make_hexagonal_layout(settings.grid_size);
  for (const auto& row : layout) {
    for (const auto& cell : row) {
      const auto id = hexagonal_tile_id(cell.row, cell.col, settings.grid_size);
      if (id == settings.excluded_tile_ids.front()) {
        continue;
      }
      state.base_biomes->emplace(id, Biome::PLAIN);
      state.base_geometry->emplace(id, BaseTerrainTile{.corners = geometry::hexagon_points(1.0f)});
    }
  }

  REQUIRE(state.base_geometry->size() == 6);
  CHECK_FALSE(state.base_geometry->contains(4));
  CHECK(state.base_geometry->contains(8));
  CHECK(state.base_biomes->at(8) == Biome::PLAIN);
  CHECK(state.base_geometry->at(8).corners.size() == 6);
}

TEST_CASE("Terrain state supports pentagonal tiles and closed topology") {
  TerrainState state;
  state.topology = TerrainTopology::Closed;
  auto& terrain = state.base_hydrology.emplace();
  auto& geometry = state.base_geometry.emplace();

  // The adjacency graph of the twelve pentagonal faces of a dodecahedron.
  terrain.emplace(0, HydrologyTile{1.0f, false, false, {1, 2, 3, 4, 5}});
  terrain.emplace(11, HydrologyTile{0.0f, true, false, {6, 7, 8, 9, 10}});
  for (int i = 0; i < 5; ++i) {
    const int previous = (i + 4) % 5;
    const int next = (i + 1) % 5;
    terrain.emplace(1 + i, HydrologyTile{1.0f, false, false, {0, 1 + previous, 1 + next, 6 + previous, 6 + i}});
    terrain.emplace(6 + i, HydrologyTile{1.0f, false, false, {11, 6 + previous, 6 + next, 1 + i, 1 + next}});
  }
  for (const auto& [id, tile] : terrain) {
    geometry.emplace(id, BaseTerrainTile{.corners = sota::geometry::pentagon_points(1.0f)});
    CHECK_FALSE(tile.boundary);
    CHECK(tile.neighbours.size() == 5);
    for (const int neighbour : tile.neighbours) {
      const auto& adjacent = terrain.at(neighbour);
      CHECK(std::ranges::find(adjacent.neighbours, id) != adjacent.neighbours.end());
    }
  }
  CHECK(geometry.at(11).corners.size() == 5);
  state.initial_water_classification = classify_water_features(terrain, *state.topology);
  REQUIRE(state.initial_water_classification->bodies.size() == 1);
  CHECK(state.initial_water_classification->bodies.front().type == WaterBodyType::Ocean);
  CHECK(state.initial_water_classification->shorelines.size() == 5);
}

TEST_CASE("Terrain state keeps base and final geometry and hydrology independent") {
  TerrainState state;
  const TerrainTriangle triangle{{{0.0, 1.0, 0.0}, {1.0, 1.0, 0.0}, {0.0, 1.0, 1.0}}};
  state.base_geometry = BaseTerrainGeometry{{7, BaseTerrainTile{.triangles = {triangle}}}};
  state.final_geometry = TerrainGeometry{{7, state.base_geometry->at(7).triangles}};
  state.final_geometry->at(7).front().front().y = 2.0;
  CHECK(state.base_geometry->at(7).triangles.front().front().y == 1.0);

  state.base_hydrology = HydrologyTerrain{
      {7, {2.0f, false, true, {9}}},
      {9, {1.0f, false, true, {7}}},
  };
  state.final_hydrology = state.base_hydrology;
  state.final_hydrology->at(9).water = true;
  CHECK_FALSE(state.base_hydrology->at(9).water);
  CHECK(state.final_hydrology->at(9).water);

  state.initial_routing = route_rivers(*state.base_hydrology, std::numeric_limits<std::size_t>::max());
  state.basin_routing = state.initial_routing;
  state.selected_channels = state.basin_routing;
  state.selected_channels->at(7).river = true;
  CHECK_FALSE(state.initial_routing->at(7).river);
  CHECK_FALSE(state.basin_routing->at(7).river);

  state.local_runoff = TileScalarField{{7, 0.5f}, {9, 0.5f}};
  state.initial_accumulated_runoff = accumulate_weighted_runoff(*state.initial_routing, *state.local_runoff);
  state.accumulated_runoff = state.initial_accumulated_runoff;
  state.accumulated_runoff->at(9) += 1.0f;
  CHECK(state.initial_accumulated_runoff->at(9) == doctest::Approx(1.0f));
}

TEST_CASE("Terrain settings reuse native climate and biome defaults") {
  TerrainSettings settings;
  CHECK(settings.is_valid());
  CHECK(settings.layout == TerrainLayout::HexagonalGrid);
  CHECK(settings.divisions == 3);
  CHECK(settings.biome_thresholds.water == doctest::Approx(0.2f));
  CHECK(settings.climate_sampling == ClimateSamplingSettings{});
  CHECK(settings.climate_thresholds == ClimateThresholds{});
  CHECK(settings.ridge.top_ridge_offset == doctest::Approx(0.5f));
  CHECK_FALSE(settings.biome_noise);
  settings.biome_noise.emplace();
  CHECK(settings.biome_noise->algorithm == NoiseAlgorithm::SimplexSmooth);
  CHECK(settings.biome_noise->fractal_octaves == 5);
  CHECK(settings.biome_noise->domain_warp_frequency == doctest::Approx(0.05f));
  CHECK(settings.is_valid());

  TerrainAdapterSettings adapter;
  CHECK_FALSE(adapter.shader);
  CHECK(adapter.surface_profiles.empty());
  REQUIRE(adapter.biome_textures.size() == 4);
  CHECK_FALSE(adapter.biome_textures.at("water"));
}

TEST_CASE("Terrain settings check portable parameter constraints") {
  TerrainSettings settings;
  SUBCASE("Runoff thresholds must be ordered") { settings.marsh_runoff_threshold = 21.0f; }
  SUBCASE("Ridge variation must be ordered") { settings.ridge.variation_min_bound = 0.2f; }
  SUBCASE("Noise values must be finite") {
    settings.ridge_noise.emplace();
    settings.ridge_noise->offset.z = std::numeric_limits<double>::infinity();
  }
  SUBCASE("Temperature frequency must be positive") { settings.climate_sampling.temperature_frequency = 0.0f; }
  SUBCASE("Climate cutoffs must be strictly increasing") {
    settings.climate_thresholds.dry_moisture = settings.climate_thresholds.wet_moisture;
  }
  SUBCASE("Biome range must increase or be zero") { settings.biome_elevation_range = {1.0f, 1.0f}; }
  SUBCASE("Channel density is bounded") { settings.river_density = 4.1f; }
  SUBCASE("Relief parameters must be finite") {
    settings.dune_direction_degrees = std::numeric_limits<float>::quiet_NaN();
  }
  CHECK_FALSE(settings.is_valid());
}
