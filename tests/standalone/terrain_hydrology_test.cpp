#include <doctest/doctest.h>

#include "terrain/terrain_hydrology.h"

using namespace sota;

namespace {
TerrainState basin_inputs(bool weighted) {
  TerrainState state;
  state.topology = TerrainTopology::Bounded;
  state.base_hydrology = HydrologyTerrain{
      {10, {0, false, false, {20, 30, 40}}},
      {20, {1, false, false, {10, 50}}},
      {30, {0.01f, false, false, {10}}},
      {40, {0.60f, false, false, {10}}},
      {50, {-1, true, true, {20}}},
  };
  state.initial_water_classification = classify_water_features(*state.base_hydrology, *state.topology);
  if (weighted) {
    state.precipitation = TileScalarField{{10, 1}, {20, 1}, {30, 1}, {40, 1}, {50, 0}};
  }
  calculate_grid_drainage(state, state);
  return state;
}
}  // namespace

TEST_CASE("Typed drainage and basin stages preserve independent hydrology and native fallback") {
  TerrainSettings settings;
  settings.marsh_runoff_threshold = 2.0f;
  settings.lake_runoff_threshold = 3.0f;
  auto unweighted = basin_inputs(false);
  CHECK_FALSE(uses_precipitation_runoff(unweighted));
  CHECK(unweighted.local_runoff->at(10) == 1.0f);
  CHECK(unweighted.initial_accumulated_runoff->at(10) == 3.0f);
  CHECK_FALSE(unweighted.local_runoff->contains(50));
  TerrainState dry_basins;
  calculate_grid_basins(unweighted, dry_basins, settings);
  CHECK(dry_basins.terminal_basins->empty()); // Native unit thresholds are 24 and 80.

  auto weighted = basin_inputs(true);
  CHECK(uses_precipitation_runoff(weighted));
  CHECK_FALSE(weighted.initial_routing->at(10).downstream);
  calculate_grid_basins(weighted, weighted, settings);
  REQUIRE(weighted.terminal_basins->size() == 1);
  CHECK(weighted.terminal_basins->front().type == TerminalBasinType::Lake);
  CHECK(weighted.terminal_basins->front().overflow == std::vector<int>{10, 20});
  CHECK_FALSE(weighted.base_hydrology->at(10).water);
  CHECK(weighted.final_hydrology->at(10).water);
  CHECK_FALSE(weighted.initial_routing->at(10).downstream);
  CHECK(weighted.basin_routing->at(10).downstream == 20);
  CHECK(weighted.accumulated_runoff->at(10) == 3.0f);
  CHECK(weighted.accumulated_runoff->at(20) == 4.0f);
  CHECK(weighted.accumulated_runoff->at(50) == 0.0f);
  CHECK(weighted.water_levels->at(10) == 1.0f);
  CHECK(weighted.water_levels->at(50) == 0.0f);
  CHECK(*weighted.wet_tiles == TileIdSet{10, 30, 40, 50});
  settings.channel_runoff_threshold = 1.0f;
  select_grid_channels(weighted, weighted, settings);
  CHECK(weighted.selected_channels->at(10).river);
  CHECK(weighted.selected_channels->at(20).river);
  CHECK_FALSE(weighted.selected_channels->at(30).river);
  CHECK_FALSE(weighted.selected_channels->at(40).river);
  CHECK(weighted.selected_channels->at(10).downstream == 20);
  CHECK(weighted.river_proximity->at(10) == 1.0f);
  CHECK(weighted.shore_proximity->at(50) == 1.0f);
}

TEST_CASE("Water helpers include lake surfaces and marsh wet tiles") {
  const HydrologyTerrain base{{10, {0, true, false, {}}}, {20, {1, false, false, {}}},
                              {30, {0, false, false, {}}}};
  const WaterFeatures water{{}, {{WaterBodyType::Ocean, {10}, "ocean"}, {WaterBodyType::Lake, {20}, "lake"}}};
  const std::vector<TerminalBasin> basins{
      {TerminalBasinType::Lake, 20, 4.0f, {20}, {}},
      {TerminalBasinType::Marsh, 30, 0.1f, {30}, {}},
  };
  const auto levels = calculate_water_levels(base, water, basins);
  CHECK(levels.at(10) == 0.0f);
  CHECK(levels.at(20) == 4.0f);
  CHECK_FALSE(levels.contains(30));
  CHECK(wet_tile_order(water, basins) == std::vector<TileId>{10, 20, 30});
}

TEST_CASE("Empty and all-water typed hydrology remains well formed") {
  TerrainSettings settings;
  for (const auto& terrain : {HydrologyTerrain{}, HydrologyTerrain{{7, {0, true, true, {}}}}}) {
    TerrainState state;
    state.base_hydrology = terrain;
    state.topology = TerrainTopology::Bounded;
    state.initial_water_classification = classify_water_features(terrain, *state.topology);
    calculate_grid_drainage(state, state);
    calculate_grid_basins(state, state, settings);
    select_grid_channels(state, state, settings);
    CHECK(state.initial_routing->empty());
    CHECK(state.terminal_basins->empty());
    CHECK(state.selected_channels->empty());
    CHECK(state.accumulated_runoff->size() == terrain.size());
    CHECK(state.river_proximity->size() == terrain.size());
    if (!terrain.empty()) {
      CHECK(state.river_proximity->at(7) == 0.0f);
      CHECK(state.shore_proximity->at(7) == 1.0f);
    }
  }
}
