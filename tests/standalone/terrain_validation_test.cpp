#include <doctest/doctest.h>

#include <algorithm>
#include <limits>

#include "terrain/terrain_hydrology.h"
#include "terrain/terrain_validation.h"
#include "terrain_catalog.generated.h"

using namespace sota;

namespace {

const TerrainRuleResult& result_for(const TerrainValidation& validation, TerrainRuleId id) {
  const auto& results = validation.results();
  const auto result = std::ranges::find(results, id, [](const auto& entry) { return entry.rule.id; });
  REQUIRE(result != results.end());
  return *result;
}

TerrainState two_tiles() {
  TerrainState state;
  state.topology = TerrainTopology::Bounded;
  state.base_hydrology = HydrologyTerrain{{7, {1, false, true, {42}}}, {42, {0, false, true, {7}}}};
  state.base_biomes = TileBiomeField{{7, Biome::HILL}, {42, Biome::PLAIN}};
  const std::vector<geometry::Point> corners{{0, 0, 0}, {1, 0, 0}, {0, 0, 1}};
  const BaseTerrainTile tile{{}, corners, {{corners[0], corners[1], corners[2]}}, 0};
  state.base_geometry = BaseTerrainGeometry{{7, tile}, {42, tile}};
  return state;
}

}  // namespace

TEST_CASE("Base validation accepts empty terrain and sparse tile IDs and reports malformed fields") {
  TerrainValidation validation(TerrainExecutionProfileId::RidgeGrid);
  const auto settings = make_terrain_settings();
  auto state = two_tiles();
  const auto& base = result_for(validation, TerrainRuleId::TerrainState);
  const auto& topology = result_for(validation, TerrainRuleId::TerrainTopology);
  validation.validate(state, settings);
  CHECK(base.status == TerrainRuleStatus::Checked);
  CHECK(base.findings.empty());
  CHECK(topology.findings.empty());
  state.base_geometry->clear();
  state.base_biomes->clear();
  state.base_hydrology->clear();
  validation.validate(state, settings);
  CHECK(base.findings.empty());
  CHECK(topology.findings.empty());
  state = two_tiles();
  state.base_biomes->erase(7);
  state.base_geometry->at(42).triangles.front()[0].y = std::numeric_limits<double>::quiet_NaN();
  state.base_hydrology->at(7).elevation = std::numeric_limits<float>::infinity();
  state.base_hydrology->emplace(91, HydrologyTile{});
  validation.validate(state, settings);
  REQUIRE(base.findings.size() == 4);
  CHECK(base.findings[0].tiles == std::vector<TileId>{7});
  CHECK(base.findings[1].tiles == std::vector<TileId>{42});
  CHECK(base.findings[3].tiles == std::vector<TileId>{91});
  state.base_geometry.reset();
  validation.validate(state, settings);
  CHECK(base.status == TerrainRuleStatus::Unavailable);
  CHECK(base.findings.empty());
  CHECK(base.missing == std::vector<TerrainDataId>{TerrainDataId::BASE_GEOMETRY});
}

TEST_CASE("Topology detects invalid, asymmetric and repeated links and closed boundaries") {
  TerrainValidation validation(TerrainExecutionProfileId::Polyhedron);
  const auto settings = make_terrain_settings(TerrainSettingsProfile::Polyhedron);
  auto state = two_tiles();
  state.topology = TerrainTopology::Closed;
  state.base_hydrology->at(7).boundary = false;
  state.base_hydrology->at(42).boundary = false;
  validation.validate(state, settings);
  const auto& topology = result_for(validation, TerrainRuleId::TerrainTopology);
  CHECK(topology.findings.empty());
  state.base_hydrology->at(7).neighbours = {7, 42, 42, 99};
  state.base_hydrology->at(42).neighbours.clear();
  state.base_hydrology->at(42).boundary = true;
  validation.validate(state, settings);
  REQUIRE(topology.findings.size() == 5);
  CHECK(topology.findings[3].tiles == std::vector<TileId>{7, 99});
  CHECK(topology.findings[4].tiles == std::vector<TileId>{42});
}

TEST_CASE("Hydrology validation allows flat drainage, sinks and documented overflow") {
  auto state = two_tiles();
  state.final_hydrology = *state.base_hydrology;
  state.basin_routing = RiverRouting{{7, {42, 1, true}}, {42, {}}};
  state.selected_channels = *state.basin_routing;
  state.terminal_basins.emplace();
  auto settings = make_terrain_settings();
  settings.tile_diameter = 2.0f;
  TerrainValidation validation(TerrainExecutionProfileId::RidgeGrid);
  const auto& uphill = result_for(validation, TerrainRuleId::UphillFlow);
  const auto& outlets = result_for(validation, TerrainRuleId::BasinOutlet);
  validation.validate(state, settings);
  CHECK(uphill.status == TerrainRuleStatus::Checked);
  CHECK(uphill.findings.empty());
  state.final_hydrology->at(42).elevation = 1.0001f;
  validation.validate(state, settings);
  CHECK(uphill.findings.empty());
  state.final_hydrology->at(42).elevation = 2.0f;
  validation.validate(state, settings);
  REQUIRE(uphill.findings.size() == 1);
  CHECK(uphill.findings.front().measured == 1.0);
  CHECK(uphill.findings.front().threshold == 0.0002);
  CHECK(uphill.findings.front().segments.front().downstream == 42);
  state.final_hydrology->at(7).water = true;
  state.terminal_basins->push_back({TerminalBasinType::Lake, 7, 2.0f, {7}, {7, 42}});
  validation.validate(state, settings);
  CHECK(uphill.findings.empty());
  CHECK(outlets.findings.empty());
  state.terminal_basins->front().overflow = {7, 99};
  validation.validate(state, settings);
  CHECK_FALSE(outlets.findings.empty());
  state.terminal_basins->front().overflow.clear();
  state.final_hydrology->at(7).water = false;
  state.final_hydrology->at(42).water = true;
  state.terminal_basins->front() = {TerminalBasinType::Lake, 42, 1.5f, {42}, {}};
  validation.validate(state, settings);
  REQUIRE(uphill.findings.size() == 1);
  CHECK(uphill.findings.front().measured == 0.5);
}

TEST_CASE("Hydrology validation reports cycles once and locates disconnected channels") {
  auto state = two_tiles();
  state.wet_tiles.emplace();
  state.final_hydrology = *state.base_hydrology;
  state.final_hydrology->at(7).neighbours.push_back(1);
  state.final_hydrology->emplace(1, HydrologyTile{2, false, false, {7}});
  state.basin_routing = RiverRouting{{1, {7, 1, true}}, {7, {42, 2, true}}, {42, {7, 3, true}}};
  state.selected_channels = *state.basin_routing;
  state.terminal_basins.emplace();
  TerrainValidation validation(TerrainExecutionProfileId::RidgeGrid);
  const auto settings = make_terrain_settings();
  const auto& cycles = result_for(validation, TerrainRuleId::RoutingCycle);
  const auto& channels = result_for(validation, TerrainRuleId::ChannelConnectivity);
  validation.validate(state, settings);
  REQUIRE(cycles.findings.size() == 1);
  CHECK(cycles.findings.front().tiles == std::vector<TileId>{7, 42});
  CHECK(channels.findings.empty());
  state.basin_routing->at(42) = {};
  state.selected_channels->at(42) = {};
  state.selected_channels->at(7).river = false;
  validation.validate(state, settings);
  CHECK(cycles.findings.empty());
  REQUIRE(channels.findings.size() == 1);
  CHECK(channels.findings.front().tiles == std::vector<TileId>{1, 7});
  state.selected_channels->at(7).downstream = 99;
  validation.validate(state, settings);
  CHECK_FALSE(channels.findings.empty());
}

TEST_CASE("Grid channels can end at a marsh with a downstream drainage link") {
  auto state = two_tiles();
  state.final_hydrology = HydrologyTerrain{
      {1, {2, false, false, {7}}}, {7, {1, false, false, {1, 42}}}, {42, {0, false, true, {7}}}};
  state.basin_routing = RiverRouting{{1, {7, 8}}, {7, {42, 9}}, {42, {}}};
  state.terminal_basins = std::vector<TerminalBasin>{{TerminalBasinType::Marsh, 42, 0.01f, {7, 42}, {}}};
  state.final_water_classification.emplace();
  state.wet_tiles = TileIdSet{7, 42};
  state.accumulated_runoff = TileScalarField{{1, 8}, {7, 9}, {42, 10}};
  auto settings = make_terrain_settings();
  settings.river_density = 1.0f;
  select_grid_channels(state, state, settings);
  REQUIRE(state.selected_channels->at(1).river);
  REQUIRE_FALSE(state.selected_channels->at(7).river);
  REQUIRE(state.selected_channels->at(7).downstream == 42);
  TerrainValidation validation(TerrainExecutionProfileId::RidgeGrid);
  const auto& channels = result_for(validation, TerrainRuleId::ChannelConnectivity);
  validation.validate(state, settings);
  CHECK(channels.status == TerrainRuleStatus::Checked);
  CHECK(channels.findings.empty());
  state.wet_tiles->clear();
  validation.validate(state, settings);
  REQUIRE(channels.findings.size() == 1);
  CHECK(channels.findings.front().tiles == std::vector<TileId>{1, 7});
}

TEST_CASE("Missing crossings depend on the submerged tiles used to render the ribbon") {
  auto state = two_tiles();
  state.final_hydrology = *state.base_hydrology;
  state.final_hydrology->at(42).water = true;
  state.terminal_basins = std::vector<TerminalBasin>{{TerminalBasinType::Marsh, 7, 1.01f, {7}, {}}};
  state.wet_tiles = TileIdSet{7, 42};
  state.selected_channels = RiverRouting{{7, {42, 1, true}}};
  state.river_surface_geometry.emplace();
  auto& diagnostics = state.river_geometry_diagnostics.emplace();
  auto settings = make_terrain_settings();
  settings.render_rivers = true;
  settings.hex_edge_rivers = true;
  TerrainValidation validation(TerrainExecutionProfileId::RidgeGrid);
  const auto& geometry = result_for(validation, TerrainRuleId::RiverGeometryConnectivity);
  diagnostics.submerged_tiles = *state.wet_tiles;
  validation.validate(state, settings);
  CHECK(geometry.status == TerrainRuleStatus::Checked);
  CHECK(geometry.findings.empty());
  diagnostics.submerged_tiles = {42};
  validation.validate(state, settings);
  REQUIRE(geometry.findings.size() == 1);
  CHECK(geometry.findings.front().tiles == std::vector<TileId>{7, 42});
}

TEST_CASE("River validation uses native arm directions and flags missing crossings") {
  auto state = two_tiles();
  state.final_hydrology = *state.base_hydrology;
  state.selected_channels = RiverRouting{{7, {42, 1, true}}, {42, {}}};
  state.terminal_basins.emplace();
  state.river_surface_geometry = state.base_geometry->at(7).triangles;
  auto& diagnostics = state.river_geometry_diagnostics.emplace();
  diagnostics.crossings.push_back({7, 42});
  diagnostics.junctions.push_back({{}, {7}, {{{1, 0, 0}, false, std::nullopt},
                                             {{-1, 0, 0}, true, std::nullopt}}});
  auto settings = make_terrain_settings();
  settings.render_rivers = true;
  TerrainValidation validation(TerrainExecutionProfileId::RidgeGrid);
  const auto& geometry = result_for(validation, TerrainRuleId::RiverGeometryConnectivity);
  const auto& bends = result_for(validation, TerrainRuleId::RiverBend);
  const auto& confluences = result_for(validation, TerrainRuleId::RiverConfluence);
  validation.validate(state, settings);
  CHECK(geometry.findings.empty());
  CHECK(bends.findings.empty());
  CHECK(confluences.findings.empty());
  auto& arms = diagnostics.junctions.front().arms;
  arms.push_back({{1, 0, 0}, false, std::nullopt});
  validation.validate(state, settings);
  REQUIRE(confluences.findings.size() == 1);
  CHECK(confluences.findings.front().measured == 0.0);
  CHECK(confluences.findings.front().threshold == 30.0);
  CHECK(confluences.findings.front().location.has_value());
  CHECK(validation.set_warning_threshold(TerrainRuleId::RiverConfluence, 0.0));
  CHECK_FALSE(validation.set_warning_threshold(TerrainRuleId::RiverConfluence, 181.0));
  arms.pop_back();
  arms[1].outward = {1, 0, 0};
  diagnostics.crossings.clear();
  validation.validate(state, settings);
  REQUIRE(bends.findings.size() == 1);
  CHECK(bends.findings.front().measured == 180.0);
  REQUIRE(geometry.findings.size() == 1);
  CHECK(geometry.findings.front().segments.front().upstream == 7);
  settings.render_rivers = false;
  validation.validate(state, settings);
  CHECK(geometry.findings.empty());
  CHECK(bends.findings.empty());
}

TEST_CASE("Climate warnings use each shared edge once and respect the configured temperature limit") {
  for (const auto profile : {TerrainExecutionProfileId::RidgeGrid, TerrainExecutionProfileId::Polyhedron}) {
    auto state = two_tiles();
    state.temperature = TileTemperatureField{{7, 0.25f}, {42, 0.5f}};
    state.land_cover = LandCoverField{{7, LandCover::COLD_DESERT}, {42, LandCover::DESERT}};
    TerrainValidation validation(profile);
    const auto settings = make_terrain_settings();
    const auto& desert = result_for(validation, TerrainRuleId::DesertAdjacency);
    const auto& temperature = result_for(validation, TerrainRuleId::TemperatureDifference);
    validation.validate(state, settings);
    CHECK(desert.findings.empty());
    CHECK(temperature.findings.empty());
    state.temperature->at(42) = 0.75f;
    state.land_cover->at(42) = LandCover::HOT_DESERT;
    validation.validate(state, settings);
    REQUIRE(desert.findings.size() == 1);
    CHECK(desert.findings.front().tiles == std::vector<TileId>{7, 42});
    REQUIRE(temperature.findings.size() == 1);
    CHECK(temperature.findings.front().measured == 0.5);
    CHECK(temperature.findings.front().threshold == 0.25);
    CHECK(validation.set_warning_threshold(TerrainRuleId::TemperatureDifference, 0.5));
    CHECK_FALSE(validation.set_warning_threshold(TerrainRuleId::TemperatureDifference, 1.5));
    validation.validate(state, settings);
    CHECK(temperature.findings.empty());
    state.temperature.reset();
    state.land_cover.reset();
    validation.validate(state, settings);
    CHECK(temperature.status == TerrainRuleStatus::Unavailable);
    CHECK(desert.status == TerrainRuleStatus::Unavailable);
  }
}

TEST_CASE("Terrain geometry compares shared edges at both tiles' samples") {
  auto state = two_tiles();
  const geometry::Point a{0, 0, 0}, b{1, 0, 0}, c{0, 0, 1}, d{0, 0, -1}, middle{0.5, 0, 0};
  state.base_geometry->at(42).corners = {b, a, d};
  state.final_geometry = TerrainGeometry{{7, {{a, b, c}}}, {42, {{b, middle, d}, {middle, a, d}}}};
  auto settings = make_terrain_settings();
  settings.tile_diameter = 1.0f;
  TerrainValidation validation(TerrainExecutionProfileId::RidgeGrid);
  const auto& edges = result_for(validation, TerrainRuleId::SharedTerrainEdges);
  const auto& triangles = result_for(validation, TerrainRuleId::TerrainTriangles);
  validation.validate(state, settings);
  CHECK(edges.findings.empty());
  CHECK(triangles.findings.empty());
  auto& mesh = state.final_geometry->at(42);
  mesh[0][1].y = mesh[1][0].y = 0.00005;
  validation.validate(state, settings);
  CHECK(edges.findings.empty());
  mesh[0][1].y = mesh[1][0].y = 0.25;
  validation.validate(state, settings);
  REQUIRE(edges.findings.size() == 1);
  CHECK(edges.findings.front().tiles == std::vector<TileId>{7, 42});
  CHECK(edges.findings.front().measured == 0.25);
  CHECK(edges.findings.front().threshold == 0.0001);
  mesh.push_back({a, a, d});
  mesh.push_back({a, b, {0, 0, std::numeric_limits<double>::quiet_NaN()}});
  validation.validate(state, settings);
  REQUIRE(triangles.findings.size() == 2);
  CHECK(triangles.findings.front().measured == 0.0);
  CHECK(triangles.findings.back().tiles == std::vector<TileId>{42});
}

TEST_CASE("Closed terrain compares radii and accepts prism walls with a shared lower rim") {
  auto state = two_tiles();
  state.topology = TerrainTopology::Closed;
  const geometry::Point a{1, 0, 0}, b{0, 1, 0}, c{0, 0, 1}, d{0, 0, -1};
  state.base_geometry->at(7).corners = {a, b, c};
  state.base_geometry->at(42).corners = {b, a, d};
  state.final_geometry = TerrainGeometry{{7, {{a, b, c}}}, {42, {{b, a, d}}}};
  auto settings = make_terrain_settings(TerrainSettingsProfile::Polyhedron);
  TerrainValidation validation(TerrainExecutionProfileId::Polyhedron);
  const auto& edges = result_for(validation, TerrainRuleId::SharedTerrainEdges);
  validation.validate(state, settings);
  CHECK(edges.findings.empty());
  auto& mesh = state.final_geometry->at(42);
  mesh[0][0].y = 1.25;
  validation.validate(state, settings);
  REQUIRE(edges.findings.size() == 1);
  CHECK(edges.findings.front().measured == 0.25);
  mesh.push_back({a, b, mesh.front().front()});
  validation.validate(state, settings);
  CHECK(edges.findings.empty());
}

TEST_CASE("Grid lakes use the common spill elevation and require connected rendered surfaces") {
  auto state = two_tiles();
  const geometry::Point a{0, 0, 0}, b{1, 0, 0}, c{0, 0, 1}, d{0, 0, -1};
  state.base_geometry->at(42).corners = {b, a, d};
  state.final_geometry = TerrainGeometry{{7, {{a, b, c}}}, {42, {{b, a, d}}}};
  state.final_water_classification = WaterFeatures{{}, {{WaterBodyType::Lake, {7, 42}, "Lake"}}};
  state.terminal_basins = std::vector<TerminalBasin>{{TerminalBasinType::Lake, 7, 0.25f, {7}, {}},
                                                    {TerminalBasinType::Lake, 42, 0.5f, {42}, {}}};
  auto& water = state.water_surface_geometry.emplace().water;
  water = *state.final_geometry;
  for (auto& [id, mesh] : water) {
    for (auto& point : mesh.front()) {
      point.y = 0.25;
    }
  }
  TerrainValidation validation(TerrainExecutionProfileId::RidgeGrid);
  const auto settings = make_terrain_settings();
  const auto& levels = result_for(validation, TerrainRuleId::LakeLevels);
  const auto& connectivity = result_for(validation, TerrainRuleId::WaterSurfaceConnectivity);
  validation.validate(state, settings);
  CHECK(levels.status == TerrainRuleStatus::Unavailable);
  CHECK(levels.missing == std::vector<TerrainDataId>{TerrainDataId::WATER_LEVELS});
  state.water_levels = TileScalarField{{7, 0.25f}, {42, 0.25f}};
  validation.validate(state, settings);
  CHECK(levels.status == TerrainRuleStatus::Checked);
  CHECK(levels.findings.empty());
  CHECK(connectivity.findings.empty());
  state.water_levels->at(42) = 0.5f;
  water.at(42).front()[0].y = 0.5;
  water.at(42).front()[0].x = 0.8;
  validation.validate(state, settings);
  REQUIRE(levels.findings.size() == 2);
  CHECK(levels.findings.front().measured == 0.25);
  CHECK(levels.findings.back().location.has_value());
  REQUIRE(connectivity.findings.size() == 1);
  CHECK(connectivity.findings.front().tiles == std::vector<TileId>{7, 42});
  water.erase(42);
  validation.validate(state, settings);
  REQUIRE(connectivity.findings.size() == 1);
  CHECK(connectivity.findings.front().tiles == std::vector<TileId>{42});
}

TEST_CASE("Ocean surface checks detect height gaps between matching edge endpoints") {
  auto state = two_tiles();
  const geometry::Point a{0, 0, 0}, b{1, 0, 0}, c{0, 0, 1}, d{0, 0, -1}, middle{0.5, 0, 0};
  state.base_geometry->at(42).corners = {b, a, d};
  state.final_geometry = TerrainGeometry{{7, {{a, b, c}}}, {42, {{b, middle, d}, {middle, a, d}}}};
  state.final_water_classification = WaterFeatures{{}, {{WaterBodyType::Ocean, {7, 42}, "Ocean"}}};
  state.terminal_basins.emplace();
  state.water_levels = TileScalarField{{7, 0}, {42, 0}};
  auto& water = state.water_surface_geometry.emplace().water;
  water = *state.final_geometry;
  TerrainValidation validation(TerrainExecutionProfileId::RidgeGrid);
  auto settings = make_terrain_settings();
  settings.tile_diameter = 1.0f;
  const auto& connectivity = result_for(validation, TerrainRuleId::WaterSurfaceConnectivity);
  validation.validate(state, settings);
  CHECK(connectivity.findings.empty());
  auto& mesh = water.at(42);
  mesh[0][1].y = mesh[1][0].y = 0.25;
  validation.validate(state, settings);
  REQUIRE(connectivity.findings.size() == 1);
  CHECK(connectivity.findings.front().measured == 0.25);
  CHECK(connectivity.findings.front().threshold == 0.0001);
  CHECK(result_for(validation, TerrainRuleId::LakeLevels).findings.empty());
  for (auto& triangle : mesh) {
    for (auto& point : triangle) {
      point.y = 0.5;
    }
  }
  validation.validate(state, settings);
  REQUIRE(connectivity.findings.size() == 1);
  CHECK(connectivity.findings.front().measured == 0.5);
}

TEST_CASE("Radial water seams compare levels after removing each tile's rendering lift") {
  auto state = two_tiles();
  state.topology = TerrainTopology::Closed;
  const geometry::Point a{1, 0, 0}, b{0, 1, 0}, c{0, 0, 1}, d{0, 0, -1};
  state.base_geometry->at(7).corners = {a, b, c};
  state.base_geometry->at(42).corners = {b, a, d};
  state.base_geometry->at(42).center = {0, 0.5, 0};
  state.final_geometry = TerrainGeometry{{7, {{a, b, c}}}, {42, {{b, a, d}}}};
  state.final_water_classification = WaterFeatures{{}, {{WaterBodyType::Lake, {7, 42}, "Lake"}}};
  state.terminal_basins = std::vector<TerminalBasin>{{TerminalBasinType::Lake, 7, 0.25f, {7, 42}, {}}};
  auto& water = state.water_surface_geometry.emplace().water;
  const double left = 1.25 + basin_surface_lift_factor;
  const double right = 1.25 + 0.5 * basin_surface_lift_factor;
  water[7].push_back({geometry::Point{left, 0, 0}, geometry::Point{0, left, 0}, geometry::Point{0, 0, left}});
  water[42].push_back({geometry::Point{0, right, 0}, geometry::Point{right, 0, 0}, geometry::Point{0, 0, -right}});
  TerrainValidation validation(TerrainExecutionProfileId::Polyhedron);
  auto settings = make_terrain_settings(TerrainSettingsProfile::Polyhedron);
  settings.render_rivers = true;
  const auto& connectivity = result_for(validation, TerrainRuleId::WaterSurfaceConnectivity);
  validation.validate(state, settings);
  CHECK(connectivity.findings.empty());
  water.at(42).front()[0].y += 0.1;
  validation.validate(state, settings);
  REQUIRE(connectivity.findings.size() == 1);
  CHECK(*connectivity.findings.front().measured == doctest::Approx(0.1));
}

TEST_CASE("Polyhedron water accounts for rendering lift, clipping and disabled rendering") {
  auto state = two_tiles();
  state.topology = TerrainTopology::Closed;
  const geometry::Point a{1, 0, 0}, b{0, 1, 0}, c{0, 0, 1};
  state.base_geometry->at(7).corners = {a, b, c};
  const TerrainTriangle dry{geometry::Point{2, 0, 0}, geometry::Point{0, 2, 0}, geometry::Point{0, 0, 2}};
  state.final_geometry = TerrainGeometry{{7, {{a, b, c}}}, {42, {dry}}};
  state.final_water_classification = WaterFeatures{{}, {{WaterBodyType::Lake, {7, 42}, "Lake"}}};
  state.terminal_basins = std::vector<TerminalBasin>{{TerminalBasinType::Lake, 7, 0.25f, {7, 42}, {}}};
  auto& water = state.water_surface_geometry.emplace().water;
  const double radius = 1.25 + basin_surface_lift_factor;
  water[7].push_back({geometry::Point{radius, 0, 0}, geometry::Point{0, radius, 0}, geometry::Point{0, 0, radius}});
  TerrainValidation validation(TerrainExecutionProfileId::Polyhedron);
  auto settings = make_terrain_settings(TerrainSettingsProfile::Polyhedron);
  settings.render_rivers = true;
  const auto& levels = result_for(validation, TerrainRuleId::LakeLevels);
  const auto& connectivity = result_for(validation, TerrainRuleId::WaterSurfaceConnectivity);
  validation.validate(state, settings);
  CHECK(levels.status == TerrainRuleStatus::Checked);
  CHECK(levels.findings.empty());
  CHECK(connectivity.findings.empty());
  water.at(7).front()[0].x += 0.1;
  validation.validate(state, settings);
  REQUIRE(levels.findings.size() == 1);
  CHECK(*levels.findings.front().measured == doctest::Approx(0.1));
  water.clear();
  validation.validate(state, settings);
  REQUIRE(connectivity.findings.size() == 1);
  settings.render_rivers = false;
  validation.validate(state, settings);
  CHECK(connectivity.findings.empty());
}

TEST_CASE("Snapshot validation distinguishes missing inputs, unbound rules and checked empty results") {
  for (const auto profile : {TerrainExecutionProfileId::RidgeGrid, TerrainExecutionProfileId::Polyhedron}) {
    TerrainValidation validation(profile);
    validation.bind(TerrainRuleId::TemperatureDifference, {});
    TerrainState state;
    auto settings = make_terrain_settings();
    const auto& results = validation.validate(state, settings);
    const auto rule = std::ranges::find(results, TerrainRuleId::TemperatureDifference,
                                        [](const auto& result) { return result.rule.id; });
    REQUIRE(rule != results.end());
    CHECK(rule->status == TerrainRuleStatus::Unavailable);
    CHECK(rule->missing.size() == 2);
    state.temperature.emplace();
    state.base_hydrology.emplace();
    validation.validate(state, settings);
    CHECK(rule->status == TerrainRuleStatus::Unbound);
    CHECK(rule->missing.empty());

    int calls = 0;
    validation.bind(rule->rule.id, [&](const TerrainRule& descriptor, const TerrainState& snapshot,
                                      const TerrainSettings& resolved) {
      ++calls;
      CHECK(&snapshot == &state);
      CHECK(&resolved == &settings);
      std::vector<TerrainFinding> findings;
      if (!snapshot.temperature->empty()) {
        TerrainFinding finding;
        finding.tiles = {10, 30};
        finding.measured = 0.5;
        finding.threshold = descriptor.threshold.maximum;
        finding.explanation = "Fixture finding";
        findings.push_back(finding);
      }
      return findings;
    });
    validation.validate(state, settings);
    CHECK(rule->status == TerrainRuleStatus::Checked);
    CHECK(rule->findings.empty());
    state.temperature->emplace(10, 0.5f);
    validation.validate(state, settings);
    REQUIRE(rule->findings.size() == 1);
    CHECK(rule->rule.identifier == "temperature_difference");
    CHECK(rule->rule.severity == TerrainSeverity::Warning);
    CHECK(rule->after == (profile == TerrainExecutionProfileId::RidgeGrid ? TerrainPassId::Temperature
                                                                         : TerrainPassId::LandCover));
    CHECK(rule->findings.front().threshold == 0.25);
    CHECK(rule->findings.front().measured == 0.5);
    CHECK(state.temperature->at(10) == 0.5f);
    state.temperature.reset();
    validation.validate(state, settings);
    CHECK(rule->status == TerrainRuleStatus::Unavailable);
    CHECK(rule->findings.empty());
    CHECK(calls == 2);
  }
}
