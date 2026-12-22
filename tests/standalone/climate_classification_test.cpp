#include <doctest/doctest.h>

#include <limits>

#include "misc/climate_classification.h"

namespace {
using namespace sota;
}

TEST_CASE("Temperature and moisture jointly determine land cover") {
  const ClimateSample samples[][3] = {
      {{0.10f, 0.10f}, {0.45f, 0.10f}, {0.70f, 0.10f}},
      {{0.10f, 0.40f}, {0.45f, 0.40f}, {0.70f, 0.40f}},
      {{0.10f, 0.90f}, {0.45f, 0.90f}, {0.70f, 0.90f}},
  };
  const LandCover expected[][3] = {
      {LandCover::COLD_DESERT, LandCover::TUNDRA, LandCover::BOREAL_FOREST},
      {LandCover::DESERT, LandCover::GRASSLAND, LandCover::TEMPERATE_FOREST},
      {LandCover::HOT_DESERT, LandCover::SAVANNA, LandCover::TROPICAL_FOREST},
  };
  for (int temperature = 0; temperature < 3; ++temperature) {
    for (int moisture = 0; moisture < 3; ++moisture) {
      CAPTURE(temperature);
      CAPTURE(moisture);
      auto climate = classify_climate(Biome::PLAIN, samples[temperature][moisture]);
      REQUIRE(climate);
      CHECK(climate->land_cover == expected[temperature][moisture]);
    }
  }
}

TEST_CASE("Climate boundaries enter the higher band") {
  auto climate = classify_climate(Biome::HILL, {0.30f, 0.25f});
  REQUIRE(climate);
  CHECK(climate->land_cover == LandCover::GRASSLAND);

  climate = classify_climate(Biome::MOUNTAIN, {0.60f, 0.75f});
  REQUIRE(climate);
  CHECK(climate->land_cover == LandCover::TROPICAL_FOREST);

  climate = classify_climate(Biome::PLAIN, {0.70f, 0.10f});
  REQUIRE(climate);
  CHECK(climate->land_cover == LandCover::BOREAL_FOREST);
}

TEST_CASE("Water bypasses land classification and invalid land data is rejected") {
  auto climate = classify_climate(Biome::WATER, {0.70f, 0.10f});
  REQUIRE(climate);
  CHECK(climate->land_cover == LandCover::NONE);

  CHECK_FALSE(classify_climate(Biome::PLAIN, {-0.01f, 0.50f}));
  CHECK_FALSE(classify_climate(Biome::HILL, {0.50f, std::numeric_limits<float>::quiet_NaN()}));
  CHECK_FALSE(classify_climate(Biome::MOUNTAIN, {0.50f, 0.50f}, {.wet_moisture = 0.10f}));
}

TEST_CASE("Elevation cooling changes temperature while preserving moisture") {
  const ClimateSample desert{0.20f, 0.60f};
  const auto lowland = cool_at_elevation(desert, 0.0f, 0.5f);
  const auto summit = cool_at_elevation(desert, 1.0f, 0.5f);
  CHECK(lowland.temperature == desert.temperature);
  CHECK(summit.moisture == desert.moisture);
  CHECK(cool_at_elevation(desert, -1.0f, 0.5f).temperature == desert.temperature);
  CHECK(cool_at_elevation(desert, 1.0f, 0.0f).temperature == desert.temperature);
  CHECK(cool_at_elevation(desert, 2.0f, 0.5f).temperature == 0.0f);

  const auto lowland_climate = classify_climate(Biome::PLAIN, lowland);
  const auto summit_climate = classify_climate(Biome::MOUNTAIN, summit);
  REQUIRE(lowland_climate);
  REQUIRE(summit_climate);
  CHECK(lowland_climate->land_cover == LandCover::DESERT);
  CHECK(summit_climate->land_cover == LandCover::COLD_DESERT);
}


TEST_CASE("Combined sampled climate preserves river moisture, elevation cooling and water absence") {
  const ClimateThresholds thresholds;
  const auto climate = classify_sampled_climate(Biome::PLAIN, ClimateSample{0.4f, 0.5f},
                                               0.2f, 1.0f, 0.2f, 0.5f, thresholds);
  REQUIRE(climate.sample);
  CHECK(climate.sample->moisture == doctest::Approx(0.6f));
  CHECK(climate.sample->temperature == doctest::Approx(0.4f));
  CHECK(climate.land_cover == LandCover::TEMPERATE_FOREST);
  const auto water = classify_sampled_climate(Biome::WATER, std::nullopt, 0.0f, 0.0f, 0.2f, 0.5f, thresholds);
  CHECK_FALSE(water.sample);
  CHECK(water.land_cover == LandCover::NONE);
}
