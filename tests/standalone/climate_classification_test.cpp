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

TEST_CASE("Climate boundaries enter the higher band and snow is independent") {
  auto climate = classify_climate(Biome::HILL, {0.30f, 0.25f});
  REQUIRE(climate);
  CHECK(climate->land_cover == LandCover::GRASSLAND);
  CHECK(climate->snow_covered);

  climate = classify_climate(Biome::MOUNTAIN, {0.60f, 0.75f});
  REQUIRE(climate);
  CHECK(climate->land_cover == LandCover::TROPICAL_FOREST);
  CHECK_FALSE(climate->snow_covered);

  climate = classify_climate(Biome::PLAIN, {0.70f, 0.10f});
  REQUIRE(climate);
  CHECK(climate->land_cover == LandCover::BOREAL_FOREST);
  CHECK(climate->snow_covered);
}

TEST_CASE("Water bypasses land classification and invalid land data is rejected") {
  auto climate = classify_climate(Biome::WATER, {0.70f, 0.10f});
  REQUIRE(climate);
  CHECK(climate->land_cover == LandCover::NONE);
  CHECK_FALSE(climate->snow_covered);

  CHECK_FALSE(classify_climate(Biome::PLAIN, {-0.01f, 0.50f}));
  CHECK_FALSE(classify_climate(Biome::HILL, {0.50f, std::numeric_limits<float>::quiet_NaN()}));
  CHECK_FALSE(classify_climate(Biome::MOUNTAIN, {0.50f, 0.50f}, {.wet_moisture = 0.10f}));
}
