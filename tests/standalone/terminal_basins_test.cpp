#include <doctest/doctest.h>

#include <algorithm>

#include "misc/terminal_basins.h"
#include "misc/water_features.h"

using namespace sota;

TEST_CASE("Terminal runoff can infiltrate, form a marsh, or fill and spill a lake") {
  HydrologyTerrain terrain{
      {0, {0, false, false, {1, 2, 3}}},
      {1, {1, false, false, {0, 4}}},
      {2, {0.01f, false, false, {0}}},
      {3, {0.60f, false, false, {0}}},
      {4, {-1, true, true, {1}}},
  };

  auto routing = route_rivers(terrain);
  REQUIRE(routing.at(0).runoff == 3);
  CHECK(build_terminal_basins(terrain, routing, 4, 8).empty());
  CHECK_FALSE(routing.at(0).downstream.has_value());

  const auto marshes = build_terminal_basins(terrain, routing, 2, 4);
  REQUIRE(marshes.size() == 1);
  CHECK(marshes[0].type == TerminalBasinType::Marsh);
  CHECK(marshes[0].tiles == std::vector<int>{0, 2});
  CHECK(marshes[0].overflow.empty());
  CHECK_FALSE(routing.at(0).downstream.has_value());

  const auto lakes = build_terminal_basins(terrain, routing, 2, 3);
  REQUIRE(lakes.size() == 1);
  CHECK(lakes[0].type == TerminalBasinType::Lake);
  CHECK(lakes[0].surface_elevation == 1.0f);
  CHECK(lakes[0].tiles == std::vector<int>{0, 2, 3});
  CHECK(lakes[0].overflow == std::vector<int>{0, 1});
  CHECK(terrain.at(0).water);
  CHECK(terrain.at(2).water);
  CHECK(terrain.at(3).water);
  const auto water_features = classify_water_features(terrain, TerrainTopology::Bounded);
  const auto generated_lake = std::find_if(water_features.bodies.begin(), water_features.bodies.end(),
                                           [](const WaterBody& body) { return body.tiles.size() == 3; });
  REQUIRE(generated_lake != water_features.bodies.end());
  CHECK(generated_lake->type == WaterBodyType::Lake);
  CHECK(routing.at(1).downstream == 4);
  CHECK(routing.at(0).downstream == 1);
  CHECK(routing.at(1).runoff == 4);
}

TEST_CASE("Boundary sinks and rivers with existing outlets do not form terminal basins") {
  HydrologyTerrain terrain{
      {0, {0, false, true, {1}}},
      {1, {1, false, false, {0}}},
  };
  auto routing = route_rivers(terrain);
  CHECK(build_terminal_basins(terrain, routing, 1, 2).empty());
  CHECK(routing.at(1).downstream == 0);
}

TEST_CASE("Precipitation-derived runoff determines terminal basin eligibility") {
  HydrologyTerrain terrain{
      {0, {0, false, false, {1, 2, 3}}},
      {1, {1, false, false, {0, 4}}},
      {2, {0.01f, false, false, {0}}},
      {3, {0.60f, false, false, {0}}},
      {4, {-1, true, true, {1}}},
  };
  auto routing = route_rivers(terrain);
  std::map<int, float> runoff{{0, 0.8f}, {1, 0.1f}, {2, 0.3f}, {3, 0.2f}};
  REQUIRE(routing.at(0).runoff == 3);
  CHECK(build_terminal_basins(terrain, routing, 1.0, 2.0, runoff).empty());

  runoff.at(0) = 1.5f;
  const auto marshes = build_terminal_basins(terrain, routing, 1.0, 2.0, runoff);
  REQUIRE(marshes.size() == 1);
  CHECK(marshes.front().type == TerminalBasinType::Marsh);

  runoff.at(0) = 2.5f;
  const auto lakes = build_terminal_basins(terrain, routing, 1.0, 2.0, runoff);
  REQUIRE(lakes.size() == 1);
  CHECK(lakes.front().type == TerminalBasinType::Lake);
  CHECK(lakes.front().overflow == std::vector<int>{0, 1});
  CHECK(terrain.at(0).water);
}
