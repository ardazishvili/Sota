#include <doctest/doctest.h>

#include "misc/river_routing.h"

using namespace sota;

TEST_CASE("Runoff converges into a river segment on gentle terrain") {
  const HydrologyTerrain terrain{
      {0, {3, false, false, {2}}},
      {1, {3, false, false, {2}}},
      {2, {2, false, false, {0, 1, 3}}},
      {3, {2, true, false, {2}}},
  };
  const auto routing = route_rivers(terrain, 3);
  REQUIRE(routing.size() == 3);
  CHECK(routing.at(0).downstream == 2);
  CHECK(routing.at(1).downstream == 2);
  CHECK_FALSE(routing.at(0).river);
  CHECK_FALSE(routing.at(1).river);
  CHECK(routing.at(2).downstream == 3);
  CHECK(routing.at(2).runoff == 3);
  CHECK(routing.at(2).river);
}

TEST_CASE("A flat routes toward a lower outlet and breaks equally low neighbours by tile ID") {
  const HydrologyTerrain terrain{
      {0, {3, false, false, {1}}},
      {1, {3, false, false, {0, 2}}},
      {2, {3, false, false, {4, 3, 1}}},
      {3, {1, false, false, {2}}},
      {4, {1, false, false, {2}}},
  };
  const auto routing = route_rivers(terrain);
  CHECK(routing.at(0).downstream == 1);
  CHECK(routing.at(1).downstream == 2);
  CHECK(routing.at(2).downstream == 3);
  CHECK(routing.at(3).runoff == 4);
  CHECK_FALSE(routing.at(3).downstream.has_value());
  CHECK(routing.at(4).runoff == 1);
}

TEST_CASE("An enclosed flat drains to a single deterministic sink") {
  const HydrologyTerrain terrain{
      {0, {1, false, true, {1}}},
      {1, {1, false, false, {0, 2, 3}}},
      {2, {1, false, false, {1, 3}}},
      {3, {2, false, false, {1, 2}}},
  };
  const auto routing = route_rivers(terrain, 2);
  CHECK_FALSE(routing.at(0).downstream.has_value());
  CHECK_FALSE(routing.at(0).river);
  CHECK(routing.at(0).runoff == 4);
  CHECK(routing.at(1).downstream == 0);
  CHECK(routing.at(1).river);
  CHECK(routing.at(2).downstream == 1);
  CHECK(routing.at(3).downstream == 1);
}

TEST_CASE("Terrain with only water has no river routes") {
  const HydrologyTerrain terrain{{0, {0, true, true, {}}}};
  CHECK(route_rivers(terrain).empty());
}

TEST_CASE("Channel selection uses weighted runoff while preserving drainage") {
  RiverRouting routing{{0, {2, 8, false}}, {1, {2, 1, false}}, {2, {3, 10, false}}};
  const std::map<int, float> runoff{{0, 0.2f}, {1, 0.9f}, {2, 1.1f}};

  select_river_channels(routing, 1.0, 2, runoff);
  CHECK_FALSE(routing.at(0).river);
  CHECK(routing.at(1).river);
  CHECK(routing.at(2).river);
  CHECK(routing.at(0).downstream == 2);
  CHECK(routing.at(0).runoff == 8);

  select_river_channels(routing, 1.0, 1, runoff);
  CHECK_FALSE(routing.at(0).river);
  CHECK_FALSE(routing.at(1).river);
  CHECK(routing.at(2).river);

  select_river_channels(routing, 2.0, 2, runoff);
  CHECK_FALSE(routing.at(2).river);
}

TEST_CASE("River proximity reaches two land steps and does not cross water") {
  const HydrologyTerrain terrain{
      {0, {3, false, false, {1, 5}}},
      {1, {2, false, false, {0, 2}}},
      {2, {3, false, false, {1, 3}}},
      {3, {4, false, false, {2, 4}}},
      {4, {5, false, false, {3}}},
      {5, {0, true, false, {0, 6}}},
      {6, {1, false, false, {5}}},
  };
  const RiverRouting routing{{0, {1, 8, true}}, {1, {std::nullopt, 9, false}}};
  const auto proximity = river_proximity(terrain, routing);
  CHECK(proximity.at(0) == 1.0f);
  CHECK(proximity.at(1) == 1.0f);
  CHECK(proximity.at(2) == doctest::Approx(2.0f / 3.0f));
  CHECK(proximity.at(3) == doctest::Approx(1.0f / 3.0f));
  CHECK_FALSE(proximity.contains(4));
  CHECK_FALSE(proximity.contains(5));
  CHECK_FALSE(proximity.contains(6));
}

TEST_CASE("Weighted runoff accumulates precipitation without modifying contributing tile counts") {
  const RiverRouting routing{
      {0, {2, 1, false}},
      {1, {2, 1, false}},
      {2, {3, 3, true}},
  };
  const auto runoff = accumulate_weighted_runoff(routing, {{0, 0.25f}, {1, 0.5f}, {2, 0.75f}, {3, 0.0f}});
  CHECK(runoff.at(0) == doctest::Approx(0.25f));
  CHECK(runoff.at(1) == doctest::Approx(0.5f));
  CHECK(runoff.at(2) == doctest::Approx(1.5f));
  CHECK(runoff.at(3) == doctest::Approx(0.0f));
  CHECK(routing.at(2).runoff == 3);
}
