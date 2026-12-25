#include <doctest/doctest.h>

#include <algorithm>
#include <stdexcept>

#include "terrain/terrain_executor.h"
#include "terrain_catalog.generated.h"

using namespace sota;

namespace {

bool fake_pass(const TerrainPass& pass, const TerrainState&, TerrainState& outputs, const TerrainSettings&) {
  visit_terrain_data(outputs, [&](const auto& descriptor, auto& field) {
    if (std::ranges::find(pass.produces, descriptor.id) != pass.produces.end()) {
      field.emplace();
    }
  });
  return true;
}

TerrainExecutor make_executor() {
  TerrainExecutor executor(TerrainExecutionProfileId::RidgeGrid);
  for (const auto& pass : profile_ridge_grid_passes) {
    executor.bind(pass.execution, fake_pass);
  }
  return executor;
}

TerrainPassStatus status(const TerrainExecutor& executor, TerrainPassId id) {
  const auto found = std::ranges::find(executor.trace(), id, &TerrainPassTrace::id);
  REQUIRE(found != executor.trace().end());
  return found->status;
}

const TerrainRuleResult& result_for(const TerrainExecutor& executor, TerrainRuleId id) {
  REQUIRE(executor.validation());
  const auto& results = executor.validation()->results();
  const auto result = std::ranges::find(results, id, [](const auto& entry) { return entry.rule.id; });
  REQUIRE(result != results.end());
  return *result;
}

}  // namespace

TEST_CASE("Terrain validation follows publication and invalidation without rerunning reused checks") {
  auto executor = make_executor();
  auto settings = make_terrain_settings();
  settings.climate_enabled = true;
  TerrainValidation validation(TerrainExecutionProfileId::RidgeGrid);
  int calls = 0;
  validation.bind(TerrainRuleId::TemperatureDifference,
                  [&](const TerrainRule&, const TerrainState& snapshot, const TerrainSettings&) {
    ++calls;
    CHECK(snapshot.temperature.has_value());
    CHECK(snapshot.base_hydrology.has_value());
    CHECK_FALSE(snapshot.atmospheric_moisture);
    CHECK_FALSE(executor.set_validation(std::nullopt));
    return std::vector<TerrainFinding>(1);
  });
  REQUIRE(executor.set_validation(std::move(validation), TerrainValidationMode::StopOnError));
  REQUIRE(executor.execute(2, settings));
  const auto& result = result_for(executor, TerrainRuleId::TemperatureDifference);
  CHECK(result.status == TerrainRuleStatus::Unavailable);
  REQUIRE(result.missing.size() == 1);
  CHECK(result.missing.front() == TerrainDataId::TEMPERATURE);
  CHECK(calls == 0);
  REQUIRE(executor.execute(4, settings));
  CHECK(calls == 1);
  CHECK(result.status == TerrainRuleStatus::Checked);
  CHECK(result.findings.size() == 1);
  REQUIRE(executor.execute(4, settings));
  CHECK(calls == 1);
  executor.invalidate(TerrainPassId::Atmosphere);
  REQUIRE(executor.execute(4, settings));
  CHECK(calls == 1);
  REQUIRE(executor.execute(2, settings));
  CHECK(result.findings.empty());
  CHECK(result.status == TerrainRuleStatus::Unavailable);
  REQUIRE(executor.execute(4, settings));
  CHECK(calls == 2);
  settings.climate_enabled = false;
  REQUIRE(executor.execute(4, settings));
  CHECK(result.status == TerrainRuleStatus::Unavailable);
  CHECK(result.findings.empty());
  CHECK(calls == 2);
  settings.climate_enabled = true;
  REQUIRE(executor.execute(4, settings));
  CHECK(calls == 3);
}

TEST_CASE("Batch validation stops at an error while report-only validation preserves generation") {
  auto executor = make_executor();
  auto settings = make_terrain_settings();
  REQUIRE(executor.execute(11, settings));
  CHECK_FALSE(executor.validation());
  CHECK_FALSE(executor.set_validation(TerrainValidation(TerrainExecutionProfileId::Polyhedron)));
  TerrainValidation validation(TerrainExecutionProfileId::RidgeGrid);
  int calls = 0;
  validation.bind(TerrainRuleId::RoutingCycle,
                  [&](const TerrainRule&, const TerrainState& snapshot, const TerrainSettings&) {
    ++calls;
    CHECK(snapshot.basin_routing.has_value());
    return std::vector<TerrainFinding>(1);
  });
  REQUIRE(executor.set_validation(validation, TerrainValidationMode::StopOnError));
  CHECK_FALSE(executor.execute(11, settings));
  CHECK(executor.trace().back().id == TerrainPassId::Basins);
  CHECK(executor.trace().back().status == TerrainPassStatus::Reused);
  CHECK_FALSE(executor.execute(11, settings));
  CHECK(calls == 1);
  executor.invalidate(TerrainPassId::Basins);
  CHECK_FALSE(executor.execute(11, settings));
  CHECK(calls == 2);
  CHECK(executor.trace().back().status == TerrainPassStatus::Executed);
  CHECK_FALSE(executor.state().selected_channels);
  CHECK(result_for(executor, TerrainRuleId::RoutingCycle).findings.size() == 1);
  REQUIRE(executor.set_validation(std::move(validation)));
  REQUIRE(executor.execute(11, settings));
  CHECK(executor.state().final_geometry.has_value());
  CHECK(result_for(executor, TerrainRuleId::RoutingCycle).findings.size() == 1);
  REQUIRE(executor.set_validation(std::nullopt));
  CHECK_FALSE(executor.validation());
}

TEST_CASE("Failed passes never publish validation inputs") {
  auto executor = make_executor();
  std::vector<bool> progress;
  executor.set_progress_handler([&](const TerrainPass& pass, bool completed) {
    CHECK(pass.id == TerrainPassId::BaseTerrain);
    progress.push_back(completed);
  });
  auto settings = make_terrain_settings();
  TerrainValidation validation(TerrainExecutionProfileId::RidgeGrid);
  int calls = 0;
  validation.bind(TerrainRuleId::TerrainState,
                  [&](const TerrainRule&, const TerrainState&, const TerrainSettings&) {
    ++calls;
    return std::vector<TerrainFinding>{};
  });
  REQUIRE(executor.set_validation(std::move(validation)));
  executor.bind(TerrainExecutionId::GenerateBaseTerrain,
                [](const TerrainPass& pass, const TerrainState& state, TerrainState& outputs,
                   const TerrainSettings& cfg) {
    fake_pass(pass, state, outputs, cfg);
    return false;
  });
  CHECK_FALSE(executor.execute(1, settings));
  CHECK(progress == std::vector<bool>{false});
  CHECK(calls == 0);
  CHECK(result_for(executor, TerrainRuleId::TerrainState).status == TerrainRuleStatus::Unavailable);
  executor.bind(TerrainExecutionId::GenerateBaseTerrain, fake_pass);
  REQUIRE(executor.execute(1, settings));
  CHECK(progress == std::vector<bool>{false, false, true});
  CHECK(calls == 1);
  CHECK(result_for(executor, TerrainRuleId::TerrainState).status == TerrainRuleStatus::Checked);
}

TEST_CASE("Terrain executor respects stage limits and reuses completed passes") {
  auto executor = make_executor();
  auto settings = make_terrain_settings();
  settings.climate_enabled = true;
  REQUIRE(executor.execute(4, settings));
  CHECK(executor.state().temperature.has_value());
  CHECK_FALSE(executor.state().initial_routing);
  REQUIRE(executor.execute(11, settings));
  CHECK(status(executor, TerrainPassId::BaseTerrain) == TerrainPassStatus::Reused);
  CHECK(status(executor, TerrainPassId::DrainageAndRunoff) == TerrainPassStatus::Executed);
  CHECK(executor.state().final_geometry.has_value());
  REQUIRE(executor.execute(11, settings));
  for (const auto& entry : executor.trace()) {
    CHECK(entry.status == TerrainPassStatus::Reused);
  }
  REQUIRE(executor.execute(2, settings));
  CHECK_FALSE(executor.state().temperature);
  CHECK_FALSE(executor.state().final_geometry);
  CHECK(executor.state().initial_water_classification.has_value());
  REQUIRE(executor.execute(11, settings));
  CHECK(status(executor, TerrainPassId::Temperature) == TerrainPassStatus::Executed);
}

TEST_CASE("Terrain executor tracks conditional and optional dependencies") {
  auto executor = make_executor();
  auto settings = make_terrain_settings();
  settings.climate_enabled = false;
  bool saw_fallback = false;
  executor.bind(TerrainExecutionId::CalculateDrainageAndRunoff,
                [&](const TerrainPass& pass, const TerrainState& state, TerrainState& outputs, const TerrainSettings& cfg) {
    saw_fallback = !state.precipitation && pass.optional_requires.front().fallback == TerrainFallbackId::UnitRunoff;
    return fake_pass(pass, state, outputs, cfg);
  });
  REQUIRE(executor.execute(11, settings));
  CHECK(saw_fallback);
  CHECK(status(executor, TerrainPassId::Temperature) == TerrainPassStatus::Skipped);
  CHECK_FALSE(executor.state().precipitation);
  CHECK(executor.state().final_geometry.has_value());
  settings.climate_enabled = true;
  REQUIRE(executor.execute(11, settings));
  CHECK_FALSE(saw_fallback);
  CHECK(status(executor, TerrainPassId::BaseTerrain) == TerrainPassStatus::Reused);
  CHECK(status(executor, TerrainPassId::DrainageAndRunoff) == TerrainPassStatus::Executed);
  settings.river_width_scale = 1.0f;
  REQUIRE(executor.execute(11, settings));
  CHECK(status(executor, TerrainPassId::RiverChannelSelection) == TerrainPassStatus::Reused);
  CHECK(status(executor, TerrainPassId::ClimateRelief) == TerrainPassStatus::Executed);
  CHECK(status(executor, TerrainPassId::RenderingAndVegetation) == TerrainPassStatus::Executed);
  executor.set_authored_inputs(std::nullopt, AuthoredRiverPaths{});
  REQUIRE(executor.execute(11, settings));
  CHECK(status(executor, TerrainPassId::RiverChannelSelection) == TerrainPassStatus::Reused);
  CHECK(status(executor, TerrainPassId::LocalMoisture) == TerrainPassStatus::Executed);
}

TEST_CASE("Terrain executor discards failing output and retries dirty passes") {
  auto executor = make_executor();
  auto settings = make_terrain_settings();
  settings.climate_enabled = true;
  REQUIRE(executor.execute(11, settings));
  executor.bind(TerrainExecutionId::CalculateBasins,
                [](const TerrainPass&, const TerrainState&, TerrainState& outputs, const TerrainSettings&) {
    outputs.terminal_basins.emplace();
    return false;
  });
  CHECK_FALSE(executor.state().terminal_basins);
  CHECK_FALSE(executor.state().selected_channels);
  CHECK_FALSE(executor.execute(11, settings));
  CHECK(status(executor, TerrainPassId::Basins) == TerrainPassStatus::Failed);
  CHECK_FALSE(executor.state().terminal_basins);
  executor.bind(TerrainExecutionId::CalculateBasins,
                [](const TerrainPass&, const TerrainState&, TerrainState&, const TerrainSettings&) { return true; });
  CHECK_FALSE(executor.execute(11, settings));
  CHECK_FALSE(executor.state().terminal_basins);
  executor.bind(TerrainExecutionId::CalculateBasins, fake_pass);
  REQUIRE(executor.execute(11, settings));
  CHECK(status(executor, TerrainPassId::DrainageAndRunoff) == TerrainPassStatus::Reused);
  CHECK(status(executor, TerrainPassId::Basins) == TerrainPassStatus::Executed);
  CHECK(executor.state().selected_channels.has_value());
}

TEST_CASE("Terrain executor releases the execution guard on handler exception") {
  auto executor = make_executor();
  auto settings = make_terrain_settings();
  executor.bind(TerrainExecutionId::GenerateBaseTerrain,
                [&](const TerrainPass&, const TerrainState&, TerrainState& outputs, const TerrainSettings&) -> bool {
    CHECK(executor.running());
    CHECK_FALSE(executor.execute(1, settings));
    outputs.base_geometry.emplace();
    throw std::runtime_error("test failure");
  });
  CHECK_THROWS_AS(executor.execute(1, settings), std::runtime_error);
  CHECK_FALSE(executor.running());
  CHECK_FALSE(executor.state().base_geometry);
  executor.bind(TerrainExecutionId::GenerateBaseTerrain, fake_pass);
  REQUIRE(executor.execute(1, settings));
  CHECK(executor.state().base_geometry.has_value());
}

TEST_CASE("Terrain executor uses profile-specific bindings and optional results") {
  TerrainExecutor executor(TerrainExecutionProfileId::Polyhedron);
  auto settings = make_terrain_settings(TerrainSettingsProfile::Polyhedron);
  settings.climate_enabled = true;
  for (const auto& pass : profile_polyhedron_passes) {
    executor.bind(pass.execution, fake_pass);
  }
  TerrainValidation validation(TerrainExecutionProfileId::Polyhedron);
  int calls = 0;
  validation.bind(TerrainRuleId::TemperatureDifference,
                  [&](const TerrainRule&, const TerrainState&, const TerrainSettings&) {
    ++calls;
    return std::vector<TerrainFinding>{};
  });
  REQUIRE(executor.set_validation(std::move(validation)));
  executor.bind(TerrainExecutionId::CalculatePolyhedronClimate,
                [](const TerrainPass&, const TerrainState&, TerrainState& outputs, const TerrainSettings&) {
    outputs.land_cover.emplace();
    return true;
  });
  REQUIRE(executor.execute(11, settings));
  CHECK(executor.trace().size() == 7);
  CHECK_FALSE(executor.state().precipitation);
  CHECK_FALSE(executor.state().temperature);
  CHECK(executor.state().land_cover.has_value());
  CHECK(executor.state().final_geometry.has_value());
  CHECK(calls == 0);
  const auto& result = result_for(executor, TerrainRuleId::TemperatureDifference);
  CHECK(result.status == TerrainRuleStatus::Unavailable);
  executor.bind(TerrainExecutionId::CalculatePolyhedronClimate, fake_pass);
  REQUIRE(executor.execute(9, settings));
  CHECK(calls == 1);
  CHECK(result.status == TerrainRuleStatus::Checked);
}
