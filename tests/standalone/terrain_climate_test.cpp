#include <doctest/doctest.h>

#include "terrain/terrain_climate.h"

using namespace sota;

TEST_CASE("Grid temperature uses sparse tile IDs, latitude, climate, and summit cooling") {
  BaseTerrainGeometry geometry{
      {8, BaseTerrainTile{.center = {0, 0, 0}, .summit = 0.0f}},
      {31, BaseTerrainTile{.center = {0, 0, 10}, .summit = 0.0f}},
      {77, BaseTerrainTile{.center = {0, 0, 10}, .summit = 1.0f}},
  };
  TerrainSettings settings;
  settings.elevation_cooling = 0.2f;
  const auto temperatures = calculate_grid_temperature(geometry, settings, [](const geometry::Point&) {
    return std::optional<ClimateSample>{{0.5f, 0.5f}};
  });
  CHECK(temperatures.size() == 3);
  CHECK(temperatures.at(8) == doctest::Approx(0.10f));
  CHECK(temperatures.at(31) == doctest::Approx(0.95f));
  CHECK(temperatures.at(77) == doctest::Approx(0.75f));
  const auto extremes = calculate_grid_temperature(geometry, settings, [](const geometry::Point& p) {
    return std::optional<ClimateSample>{{0.5f, p.z == 0 ? 0.0f : 1.0f}};
  });
  CHECK(extremes.at(8) == doctest::Approx(0.0f));
  CHECK(extremes.at(31) == doctest::Approx(1.0f));
}

TEST_CASE("Grid atmosphere models ocean reach, precipitation, and latitude moisture") {
  BaseTerrainGeometry geometry{
      {3, BaseTerrainTile{.center = {0, 0, 0}}},
      {19, BaseTerrainTile{.center = {10, 0, 0}}},
      {55, BaseTerrainTile{.center = {1000, 0, 0}}},
  };
  TileTemperatureField temperatures{{3, 0.0f}, {19, 1.0f}, {55, 0.0f}};
  TerrainSettings settings;
  settings.tile_diameter = 10.0f;
  const auto sample = [](const geometry::Point&) { return std::optional<ClimateSample>{{0.5f, 0.5f}}; };
  WaterFeatures ocean;
  ocean.bodies.push_back({WaterBodyType::Ocean, {3}, "ocean"});
  const auto with_ocean = calculate_grid_atmosphere(geometry, ocean, temperatures, settings, sample);
  CHECK(with_ocean.moisture.at(3) > with_ocean.moisture.at(19));
  CHECK(with_ocean.moisture.at(19) > with_ocean.moisture.at(55));
  CHECK(with_ocean.precipitation.at(3) > with_ocean.precipitation.at(19));
  CHECK(with_ocean.precipitation.at(3) == doctest::Approx(with_ocean.moisture.at(3)));
  CHECK(with_ocean.precipitation.at(19) == doctest::Approx(with_ocean.moisture.at(19) * 0.55f));
  WaterFeatures lake;
  lake.bodies.push_back({WaterBodyType::Lake, {3}, "lake"});
  const auto without_ocean = calculate_grid_atmosphere(geometry, lake, temperatures, settings, sample);
  CHECK(without_ocean.moisture.at(3) == doctest::Approx(0.275f));
  CHECK(with_ocean.moisture.at(3) > without_ocean.moisture.at(3));
}

TEST_CASE("Grid climate handles latitude gradients, irregularity, and empty or missing samples") {
  BaseTerrainGeometry geometry{
      {4, BaseTerrainTile{.center = {0, 0, 0}}},
      {11, BaseTerrainTile{.center = {0, 0, 2.5}}},
      {17, BaseTerrainTile{.center = {0, 0, 7.5}}},
      {20, BaseTerrainTile{.center = {0, 0, 10}}},
  };
  TerrainSettings settings;
  settings.tile_diameter = 1.0f;
  settings.latitude_moisture = true;
  settings.moisture_gradient_irregularity = 0.5f;
  const auto sample = [](const geometry::Point& p) -> std::optional<ClimateSample> {
    if (p.z == 0.0) {
      return ClimateSample{0.0f, 0.5f};
    }
    if (p.z == 6.0) {
      return ClimateSample{1.0f, 0.5f};
    }
    return ClimateSample{0.5f, 0.5f};
  };
  WaterFeatures no_water;
  TileTemperatureField temperatures{{4, 0.5f}, {11, 0.5f}, {17, 0.5f}, {20, 0.5f}};
  const auto atmosphere = calculate_grid_atmosphere(geometry, no_water, temperatures, settings, sample);
  CHECK(atmosphere.moisture.at(4) == doctest::Approx(0.0f));
  CHECK(atmosphere.moisture.at(11) == doctest::Approx(0.10f));
  CHECK(atmosphere.moisture.at(17) == doctest::Approx(0.70f));
  CHECK(atmosphere.moisture.at(20) == doctest::Approx(1.0f));
  settings.moisture_gradient_irregularity = 0.0f;
  const auto regular = calculate_grid_atmosphere(geometry, no_water, temperatures, settings, sample);
  CHECK(regular.moisture.at(11) == doctest::Approx(0.20f));
  CHECK(regular.moisture.at(17) == doctest::Approx(0.60f));
  const auto empty = calculate_grid_atmosphere({}, no_water, {}, settings, {});
  CHECK(empty.moisture.empty());
  CHECK(empty.precipitation.empty());
  CHECK(calculate_grid_temperature({}, settings, {}).empty());
  const auto fallback_temperature = calculate_grid_temperature(geometry, settings, [](const geometry::Point&) {
    return std::optional<ClimateSample>{};
  });
  CHECK(fallback_temperature.at(4) == doctest::Approx(0.10f));
  CHECK(fallback_temperature.at(20) == doctest::Approx(0.95f));
  settings.latitude_moisture = false;
  const auto fallback_atmosphere = calculate_grid_atmosphere(geometry, no_water, temperatures, settings,
      [](const geometry::Point&) { return std::optional<ClimateSample>{}; });
  CHECK(fallback_atmosphere.moisture.at(11) == doctest::Approx(0.275f));
}

TEST_CASE("Local moisture combines procedural influences and honors authored river overrides") {
  BaseTerrainGeometry geometry{
      {5, BaseTerrainTile{.center = {0, 0, 0}}},
      {29, BaseTerrainTile{.center = {10, 0, 0}}},
  };
  TileMoistureField atmosphere{{5, 0.2f}, {29, 0.2f}};
  TileScalarField rivers{{5, 0.5f}, {29, 0.0f}};
  TileScalarField shores{{5, 0.0f}, {29, 0.5f}};
  TerrainSettings settings;
  settings.tile_diameter = 2.0f;
  settings.river_moisture_boost = 0.4f;
  settings.shore_moisture_boost = 0.2f;
  const auto procedural = calculate_grid_local_moisture(geometry, atmosphere, rivers, shores, std::nullopt, settings);
  CHECK(procedural.at(5) == doctest::Approx(0.4f));
  CHECK(procedural.at(29) == doctest::Approx(0.3f));
  const auto empty_override = calculate_grid_local_moisture(geometry, atmosphere, rivers, shores,
      AuthoredRiverPaths{}, settings);
  CHECK(empty_override.at(5) == doctest::Approx(0.2f));
  CHECK(empty_override.at(29) == doctest::Approx(0.3f));
  AuthoredRiverPaths paths{{{{0, 0, 2}, {10, 0, 2}}, {8.0f, 8.0f}}};
  const auto authored = calculate_grid_local_moisture(geometry, atmosphere, rivers, shores, paths, settings);
  CHECK(authored.at(5) > empty_override.at(5));
  auto narrow = paths;
  narrow[0].widths = {0.0f, 0.0f};
  const auto narrow_result = calculate_grid_local_moisture(geometry, atmosphere, rivers, shores, narrow, settings);
  CHECK(narrow_result.at(5) == empty_override.at(5));
  // Projection is horizontal: changing only Y preserves the influence and corridor.
  auto y_only = paths;
  y_only[0].points[0].y = 100.0;
  y_only[0].points[1].y = 200.0;
  const auto y_authored = calculate_grid_local_moisture(geometry, atmosphere, rivers, shores, y_only, settings);
  CHECK(y_authored == authored);
  CHECK(authored_river_protects_tile(geometry.at(5).center, project_authored_rivers(y_only), settings.tile_diameter));
  CHECK_FALSE(authored_river_protects_tile(geometry.at(5).center, project_authored_rivers(narrow), settings.tile_diameter));
}

TEST_CASE("Grid land cover marks wet tiles empty, computes snow, and restricts tundra neighbors") {
  TileBiomeField biomes{{1, Biome::PLAIN}, {2, Biome::PLAIN}, {3, Biome::WATER}, {7, Biome::HILL}};
  HydrologyTerrain hydrology{{1, {0, false, false, {2, 7}}}, {2, {0, false, false, {1}}},
                             {3, {0, true, false, {}}}, {7, {0, false, false, {1}}}};
  TileTemperatureField temperatures{{1, 0.0f}, {2, 0.3f}, {3, 0.0f}, {7, 0.5f}};
  TileMoistureField moisture{{1, 0.45f}, {2, 0.8f}, {3, 0.8f}, {7, 0.45f}};
  TerrainSettings settings;
  const auto unrestricted = classify_grid_land_cover(biomes, hydrology, temperatures, moisture, TileIdSet{2}, settings);
  CHECK(unrestricted.cover.at(1) == LandCover::TUNDRA);
  settings.restrict_tundra_neighbors = true;
  const auto fields = classify_grid_land_cover(biomes, hydrology, temperatures, moisture, TileIdSet{2}, settings);
  CHECK(fields.cover.at(2) == LandCover::NONE);
  CHECK(fields.cover.at(3) == LandCover::NONE);
  CHECK_FALSE(fields.snow.at(2));
  CHECK_FALSE(fields.snow.at(3));
  CHECK(fields.snow.at(1));
  CHECK(fields.cover.at(1) == LandCover::BOREAL_FOREST);
  CHECK(fields.cover.at(7) == LandCover::GRASSLAND);
}
