#include <doctest/doctest.h>

#include "misc/water_features.h"

using namespace sota;

TEST_CASE("Bounded terrain classifies connected water and records land-water edges") {
  const HydrologyTerrain terrain{
      {0, {0, true, true, {1}}},
      {1, {0, true, false, {0, 2}}},
      {2, {1, false, false, {1, 3, 4}}},
      {3, {0, true, false, {2}}},
      {4, {0, true, true, {2}}},
  };
  const auto features = classify_water_features(terrain, TerrainTopology::Bounded);

  REQUIRE(features.bodies.size() == 3);
  CHECK(features.bodies[0].type == WaterBodyType::Ocean);
  CHECK(features.bodies[0].tiles == std::vector<int>{0, 1});
  CHECK(features.bodies[1].type == WaterBodyType::Lake);
  CHECK(features.bodies[1].tiles == std::vector<int>{3});
  CHECK(features.bodies[2].type == WaterBodyType::Ocean);
  CHECK(features.bodies[0].name == "Ocean of Courage");
  CHECK(features.bodies[1].name == "Lake of Resilience");
  CHECK(features.bodies[2].name == "Ocean of Wisdom");

  REQUIRE(features.shorelines.size() == 3);
  for (const auto& shoreline : features.shorelines) {
    CHECK(shoreline.land_tile == 2);
  }
  CHECK(features.shorelines[0].water_tile == 1);
  CHECK(features.shorelines[1].water_tile == 3);
  CHECK(features.shorelines[2].water_tile == 4);
}

TEST_CASE("Closed terrain chooses the largest water body and breaks ties by tile ID") {
  HydrologyTerrain terrain{
      {0, {0, true, false, {1}}},
      {1, {1, false, false, {0, 2, 3}}},
      {2, {0, true, false, {1, 3}}},
      {3, {0, true, false, {1, 2}}},
  };
  auto features = classify_water_features(terrain, TerrainTopology::Closed);
  REQUIRE(features.bodies.size() == 2);
  CHECK(features.bodies[0].type == WaterBodyType::Lake);
  CHECK(features.bodies[1].type == WaterBodyType::Ocean);
  CHECK(features.bodies[0].name == "Lake of Resilience");
  CHECK(features.bodies[1].name == "Ocean of Courage");

  terrain.at(2).neighbours = {1};
  terrain.at(3).neighbours = {1};
  features = classify_water_features(terrain, TerrainTopology::Closed);
  REQUIRE(features.bodies.size() == 3);
  CHECK(features.bodies[0].type == WaterBodyType::Ocean);
  CHECK(features.bodies[1].type == WaterBodyType::Lake);
  CHECK(features.bodies[2].type == WaterBodyType::Lake);
}

TEST_CASE("Terrain without water has no water features") {
  const HydrologyTerrain terrain{{0, {1, false, true, {}}}};
  const auto features = classify_water_features(terrain, TerrainTopology::Bounded);
  CHECK(features.bodies.empty());
  CHECK(features.shorelines.empty());
}

TEST_CASE("Water body names stay unique when the merit list repeats") {
  HydrologyTerrain terrain;
  for (int id = 0; id < 7; ++id) {
    terrain.emplace(id, HydrologyTile{0, true, false, {}});
  }
  const auto features = classify_water_features(terrain, TerrainTopology::Bounded);
  REQUIRE(features.bodies.size() == 7);
  CHECK(features.bodies.back().name == "Lake of Resilience 2");
}
