#include <doctest/doctest.h>

#include <algorithm>
#include <set>
#include <type_traits>

#include "terrain_catalog.generated.h"

using namespace sota;

TEST_CASE("Generated validation rules follow profile-specific producers") {
  const auto rule = std::ranges::find(terrain_rules, TerrainRuleId::TemperatureDifference, &TerrainRule::id);
  REQUIRE(rule != terrain_rules.end());
  CHECK(rule->identifier == "temperature_difference");
  CHECK(rule->severity == TerrainSeverity::Warning);
  CHECK(rule->threshold.maximum == 0.25);
  REQUIRE(rule->schedule.size() == 2);
  for (const auto& entry : rule->schedule) {
    CHECK(entry.after == (entry.profile == TerrainExecutionProfileId::RidgeGrid ? TerrainPassId::Temperature
                                                                                : TerrainPassId::LandCover));
  }
}

TEST_CASE("Generated terrain pass descriptors describe stable IDs and dependencies") {
  REQUIRE(terrain_passes.size() == 11);
  CHECK(static_cast<int>(TerrainPassId::BaseTerrain) == 1);
  CHECK(static_cast<int>(TerrainPassId::RenderingAndVegetation) == 11);
  const auto channel = std::ranges::find(terrain_passes, TerrainPassId::RiverChannelSelection, &TerrainPass::id);
  REQUIRE(channel != terrain_passes.end());
  CHECK(channel->identifier == "river_channel_selection");
  CHECK(channel->execute == "select_river_channels");
  CHECK(channel->kind == TerrainPassKind::Analysis);
  CHECK(std::ranges::find(channel->requires_data, TerrainDataId::ACCUMULATED_RUNOFF) != channel->requires_data.end());
  CHECK(std::ranges::find(channel->parameters, TerrainParameterId::RiverDensity) != channel->parameters.end());
  CHECK(std::ranges::find(channel->produces, TerrainDataId::SELECTED_CHANNELS) != channel->produces.end());
  REQUIRE(channel->dependencies.size() == 3);
  CHECK(std::ranges::find(channel->dependencies, TerrainPassId::Basins) != channel->dependencies.end());

  const auto atmosphere = std::ranges::find(terrain_passes, TerrainPassId::Atmosphere, &TerrainPass::id);
  REQUIRE(atmosphere != terrain_passes.end());
  CHECK(std::ranges::find(atmosphere->dependencies, TerrainPassId::Temperature) != atmosphere->dependencies.end());
  CHECK(std::ranges::find(atmosphere->dependencies, TerrainPassId::InitialWaterBodies) !=
        atmosphere->dependencies.end());
}

TEST_CASE("Generated execution profiles describe conditions and fallbacks") {
  const auto drainage = std::ranges::find(terrain_passes, TerrainPassId::DrainageAndRunoff, &TerrainPass::id);
  REQUIRE(drainage != terrain_passes.end());
  REQUIRE(drainage->optional_requires.size() == 1);
  CHECK(drainage->optional_requires.front().data == TerrainDataId::PRECIPITATION);
  CHECK(drainage->optional_requires.front().fallback == TerrainFallbackId::UnitRunoff);
  CHECK(drainage->execution == TerrainExecutionId::CalculateDrainageAndRunoff);
  CHECK(std::ranges::find(drainage->dependencies, TerrainPassId::Atmosphere) != drainage->dependencies.end());
  const auto temperature = std::ranges::find(terrain_passes, TerrainPassId::Temperature, &TerrainPass::id);
  REQUIRE(temperature != terrain_passes.end());
  CHECK(temperature->condition == TerrainParameterId::ClimateEnabled);
  const auto polyhedron = std::ranges::find(terrain_execution_profiles, TerrainExecutionProfileId::Polyhedron,
                                            &TerrainExecutionProfile::id);
  REQUIRE(polyhedron != terrain_execution_profiles.end());
  CHECK(polyhedron->passes.size() == 7);
  const auto base = std::ranges::find(polyhedron->passes, TerrainPassId::BaseTerrain, &TerrainPass::id);
  REQUIRE(base != polyhedron->passes.end());
  CHECK(std::ranges::find(base->parameters, TerrainParameterId::PolyhedronMeshStyle) != base->parameters.end());
  CHECK(std::ranges::find(base->parameters, TerrainParameterId::PrismMountainHeight) != base->parameters.end());
  const auto settings = make_terrain_settings(TerrainSettingsProfile::Polyhedron);
  CHECK(settings.polyhedron_mesh_style == PolyhedronMeshStyle::Prism);
  CHECK(settings.prism_mountain_height == doctest::Approx(0.15f));
  const auto routing = std::ranges::find(polyhedron->passes, TerrainPassId::DrainageAndRunoff, &TerrainPass::id);
  REQUIRE(routing != polyhedron->passes.end());
  CHECK(routing->execution == TerrainExecutionId::RoutePolyhedronRivers);
  CHECK(routing->optional_requires.empty());
  const auto climate = std::ranges::find(polyhedron->passes, TerrainPassId::LandCover, &TerrainPass::id);
  REQUIRE(climate != polyhedron->passes.end());
  CHECK(climate->optional_produces.size() == 2);
  CHECK(climate->condition == TerrainParameterId::ClimateEnabled);
}

TEST_CASE("Generated data traits access typed optional state members") {
  REQUIRE(terrain_data.size() == 32);
  using Routing = TerrainDataTraits<TerrainDataId::SELECTED_CHANNELS>;
  static_assert(std::is_same_v<Routing::Value, RiverRouting>);
  TerrainState state;
  CHECK_FALSE((state.*Routing::member).has_value());
  (state.*Routing::member).emplace();
  REQUIRE(state.selected_channels);
  CHECK(state.selected_channels->empty());

  const auto channels = std::ranges::find(terrain_data, TerrainDataId::SELECTED_CHANNELS, &TerrainDataDescriptor::id);
  REQUIRE(channels != terrain_data.end());
  CHECK_FALSE(channels->external);
  CHECK(channels->producer == TerrainPassId::RiverChannelSelection);

  const auto authored = std::ranges::find(terrain_data, TerrainDataId::AUTHORED_RIVERS, &TerrainDataDescriptor::id);
  REQUIRE(authored != terrain_data.end());
  CHECK(authored->external);
  CHECK_FALSE(authored->producer.has_value());
}

TEST_CASE("Generated data visitor follows DSL order and optional availability") {
  TerrainState state;
  state.base_geometry.emplace();
  state.selected_channels.emplace();
  std::size_t visited = 0;
  std::vector<TerrainDataId> available;
  visit_terrain_data(state, [&](const TerrainDataDescriptor& descriptor, const auto& field) {
    REQUIRE(visited < terrain_data.size());
    CHECK(descriptor.id == terrain_data[visited++].id);
    if (field) {
      available.push_back(descriptor.id);
    }
  });
  CHECK(visited == terrain_data.size());
  REQUIRE(available.size() == 2);
  CHECK(available[0] == TerrainDataId::BASE_GEOMETRY);
  CHECK(available[1] == TerrainDataId::SELECTED_CHANNELS);
}

TEST_CASE("Generated parameter traits create the YAML settings profiles") {
  const auto native = make_terrain_settings();
  const auto polyhedron = make_terrain_settings(TerrainSettingsProfile::Polyhedron);
  const auto demo = make_terrain_settings(TerrainSettingsProfile::Demo);
  REQUIRE(native.is_valid());
  REQUIRE(polyhedron.is_valid());
  REQUIRE(demo.is_valid());

  CHECK(native.layout == TerrainLayout::HexagonalGrid);
  CHECK_FALSE(native.biome_noise);
  CHECK(native.river_density == doctest::Approx(1.0f));
  CHECK(native.climate_sampling == ClimateSamplingSettings{});
  CHECK(native.climate_thresholds == ClimateThresholds{});

  CHECK(polyhedron.layout == TerrainLayout::Polyhedron);
  CHECK(polyhedron.divisions == 1);
  CHECK(polyhedron.hill_level_ratio == doctest::Approx(0.45f));
  CHECK(polyhedron.ridge.variation_max_bound == doctest::Approx(0.02f));
  CHECK(polyhedron.marsh_runoff_threshold == doctest::Approx(24.0f));
  CHECK(polyhedron.lake_runoff_threshold == doctest::Approx(80.0f));

  CHECK(demo.grid_size == 4);
  CHECK(demo.divisions == 6);
  CHECK(demo.biome_thresholds.water == doctest::Approx(0.32f));
  REQUIRE(demo.biome_noise);
  CHECK(demo.biome_noise->algorithm == NoiseAlgorithm::Perlin);
  CHECK(demo.biome_noise->seed == 155);
  CHECK(demo.biome_noise->frequency == doctest::Approx(0.21f));
  CHECK(demo.biome_noise->fractal_octaves == 5);
  CHECK(demo.biome_noise->domain_warp_frequency == doctest::Approx(0.05f));
  CHECK(demo.climate_sampling.temperature_frequency == doctest::Approx(0.22f));
  CHECK(demo.climate_thresholds.dry_moisture == doctest::Approx(0.68f));
  CHECK(demo.climate_thresholds.wet_moisture == doctest::Approx(0.85f));
  CHECK(demo.hex_edge_rivers);
  CHECK(demo.render_rivers);
  CHECK_FALSE(native.render_rivers);
  CHECK(demo.shore_banks_enabled);
  CHECK(demo.climate_surface_enabled);
  CHECK(demo.vegetation_enabled);
  CHECK(demo.surface_blend_width == doctest::Approx(0.16f));
  CHECK_FALSE(native.shore_banks_enabled);
  CHECK_FALSE(native.climate_surface_enabled);
  CHECK_FALSE(native.vegetation_enabled);
  CHECK_FALSE(polyhedron.vegetation_enabled);

  auto settings = native;
  TerrainParameterTraits<TerrainParameterId::MoistureCutoffs>::apply(settings, {0.1f, 0.9f});
  CHECK(settings.climate_thresholds.dry_moisture == doctest::Approx(0.1f));
  CHECK(settings.climate_thresholds.wet_moisture == doctest::Approx(0.9f));

  const auto adapter = make_terrain_adapter_settings(TerrainSettingsProfile::Demo);
  CHECK_FALSE(adapter.shader);
  CHECK(adapter.surface_profiles.empty());
  REQUIRE(adapter.vegetation_assets.size() == 10);
  CHECK_FALSE(adapter.vegetation_assets.at("palm"));
  REQUIRE(adapter.biome_textures.size() == 4);
  CHECK_FALSE(adapter.biome_textures.at("water"));
}

TEST_CASE("Generated parameter metadata preserves validation and Inspector hints") {
  CHECK(terrain_parameters.size() == 62);
  CHECK(terrain_noise_fields.size() == 21);
  const auto density =
      std::ranges::find(terrain_parameters, TerrainParameterId::RiverDensity, &TerrainParameterDescriptor::id);
  REQUIRE(density != terrain_parameters.end());
  CHECK(density->value.kind == TerrainValueKind::Float);
  REQUIRE(density->value.range);
  REQUIRE(density->value.range->minimum);
  CHECK(*density->value.range->minimum == doctest::Approx(0.25));
  CHECK(density->value.range->maximum == 4.0);
  CHECK_FALSE(density->adapter_owned);

  const auto vegetation =
      std::ranges::find(terrain_parameters, TerrainParameterId::VegetationDensity, &TerrainParameterDescriptor::id);
  REQUIRE(vegetation != terrain_parameters.end());
  CHECK_FALSE(vegetation->value.range);
  REQUIRE(vegetation->value.inspector_range);
  CHECK(vegetation->value.inspector_range->maximum == 3.0);

  const auto profiles =
      std::ranges::find(terrain_parameters, TerrainParameterId::SurfaceProfiles, &TerrainParameterDescriptor::id);
  REQUIRE(profiles != terrain_parameters.end());
  CHECK(profiles->adapter_owned);
  CHECK(profiles->value.kind == TerrainValueKind::AssetMap);
  REQUIRE(terrain_parameter_constraints.size() == 2);
  CHECK(terrain_parameter_constraints.front().less_or_equal == TerrainParameterId::MarshRunoffThreshold);
  CHECK(terrain_parameter_constraints.front().greater_or_equal == TerrainParameterId::LakeRunoffThreshold);
}

TEST_CASE("Generated descriptors expose parameter-dependent downstream passes") {
  // Review the impact of a setting using only declarative metadata. No
  // generation algorithms are required to walk the dependency graph.
  const auto affected = [](TerrainParameterId parameter) {
    std::set<TerrainPassId> invalid;
    bool changed = true;
    while (changed) {
      changed = false;
      for (const auto& pass : terrain_passes) {
        const bool consumes = std::ranges::find(pass.parameters, parameter) != pass.parameters.end();
        const bool dependent = std::ranges::any_of(pass.dependencies, [&](auto id) { return invalid.contains(id); });
        if (consumes || dependent) {
          changed |= invalid.insert(pass.id).second;
        }
      }
    }
    return invalid;
  };
  CHECK(affected(TerrainParameterId::RiverDensity) ==
        std::set<TerrainPassId>{TerrainPassId::RiverChannelSelection, TerrainPassId::LocalMoisture,
                                TerrainPassId::LandCover, TerrainPassId::ClimateRelief,
                                TerrainPassId::RenderingAndVegetation});
  CHECK(affected(TerrainParameterId::RiverWidthScale) ==
        std::set<TerrainPassId>{TerrainPassId::ClimateRelief, TerrainPassId::RenderingAndVegetation});
  CHECK(affected(TerrainParameterId::SurfaceBlendWidth) ==
        std::set<TerrainPassId>{TerrainPassId::RenderingAndVegetation});
  CHECK(affected(TerrainParameterId::VegetationAssets) ==
        std::set<TerrainPassId>{TerrainPassId::RenderingAndVegetation});
  CHECK(affected(TerrainParameterId::VegetationDensity) ==
        std::set<TerrainPassId>{TerrainPassId::RenderingAndVegetation});
}
