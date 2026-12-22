#include <doctest/doctest.h>

#include "terrain/terrain_surface.h"

using namespace sota;

TEST_CASE("Surface attributes preserve sparse edge slots, exposed water substrate and snow bounds") {
  TerrainState state;
  state.base_geometry = BaseTerrainGeometry{
      {3, BaseTerrainTile{.corners = {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}}}},
      {17, BaseTerrainTile{.corners = {{1, 0, 0}, {2, 0, 0}, {2, 0, 1}, {1, 0, 1}}}},
  };
  state.final_geometry = TerrainGeometry{
      {3, {{{geometry::Point{0, 2, 0}, {1, 4, 0}, {1, 3, 1}}}}},
      {17, {}},
  };
  state.base_biomes = TileBiomeField{{3, Biome::MOUNTAIN}, {17, Biome::WATER}};
  state.land_cover = LandCoverField{{3, LandCover::TUNDRA}, {17, LandCover::NONE}};
  state.temperature = TileTemperatureField{{3, 0.1f}, {17, 0.5f}};
  state.local_moisture = TileMoistureField{{3, 0.4f}, {17, 0.4f}};
  state.snow_potential = TileFlagField{{3, true}, {17, false}};
  TerrainSettings settings;
  settings.tile_diameter = 1.0f;
  settings.surface_blend_width = 0.16f;
  const auto attributes = calculate_grid_surface_attributes(state, settings, {3, 17});
  REQUIRE(attributes.size() == 2);
  CHECK(attributes.at(3).surface_cover == LandCover::TUNDRA);
  CHECK(attributes.at(17).surface_cover == LandCover::GRASSLAND);
  CHECK(attributes.at(3).blend_neighbours[1] == 17);
  CHECK(attributes.at(17).blend_neighbours[3] == 3);
  CHECK_FALSE(attributes.at(3).blend_neighbours[0]);
  CHECK(attributes.at(3).blend_inner_radius == doctest::Approx(0.2730127f));
  CHECK(attributes.at(3).blend_outer_radius == doctest::Approx(0.5930127f));
  CHECK(attributes.at(3).snow_coverage);
  REQUIRE(attributes.at(3).mountain_snowline);
  CHECK(attributes.at(3).mountain_snowline->at(0) == doctest::Approx(2.86f));
  CHECK(attributes.at(3).mountain_snowline->at(1) == doctest::Approx(3.52f));
  CHECK_FALSE(attributes.at(17).mountain_snowline);

  state.land_cover.reset();
  state.temperature.reset();
  state.local_moisture.reset();
  state.snow_potential.reset();
  const auto fallback = calculate_grid_surface_attributes(state, settings, {3, 17});
  CHECK(fallback.at(3).surface_cover == LandCover::GRASSLAND);
  CHECK_FALSE(fallback.at(3).snow_coverage);
  CHECK_FALSE(fallback.at(3).mountain_snowline);
}
