#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>
#include <limits>

#include "misc/biome_classification.h"

using sota::Biome;
using sota::BiomeClassifier;
using sota::BiomeThresholds;

TEST_CASE("Biome cutoffs are inclusive at the top of each altitude band") {
  const BiomeClassifier classifier;
  struct Cutoff {
    float altitude;
    Biome lower;
    Biome upper;
  };

  for (const float min_z : {0.0f, 10.0f}) {
    const float max_z = min_z + 100.0f;
    const Cutoff cutoffs[] = {
        {min_z + 20.0f, Biome::WATER, Biome::PLAIN},
        {min_z + 65.0f, Biome::PLAIN, Biome::HILL},
        {min_z + 75.0f, Biome::HILL, Biome::MOUNTAIN},
    };

    CAPTURE(min_z);
    for (const auto& [altitude, lower, upper] : cutoffs) {
      CAPTURE(altitude);
      CHECK(classifier.classify_biome(min_z, max_z, std::nextafter(altitude, min_z)) == lower);
      CHECK(classifier.classify_biome(min_z, max_z, altitude) == lower);
      CHECK(classifier.classify_biome(min_z, max_z, std::nextafter(altitude, max_z)) == upper);
    }
  }
}

TEST_CASE("Biome grid preserves row shapes and agrees with scalar classification") {
  const BiomeClassifier classifier;
  constexpr float min_z = 10.0f;
  constexpr float max_z = 110.0f;
  const std::vector<std::vector<float>> altitudes = {{10.0f, 30.0f, 75.0f}, {}, {110.0f, 85.0f}};
  const auto grid = classifier.classify_biomes(min_z, max_z, altitudes, [] {
    FAIL_CHECK("An in-range altitude was left unclassified");
    return Biome::WATER;
  });

  REQUIRE(grid.size() == altitudes.size());
  for (std::size_t row = 0; row < altitudes.size(); ++row) {
    CAPTURE(row);
    REQUIRE(grid[row].size() == altitudes[row].size());
    for (std::size_t column = 0; column < altitudes[row].size(); ++column) {
      CAPTURE(column);
      CHECK(classifier.classify_biome(min_z, max_z, altitudes[row][column]) == grid[row][column]);
    }
  }
}

TEST_CASE("Custom biome thresholds apply to scalar and grid classification") {
  const BiomeClassifier classifier(BiomeThresholds{.water = 0.125f, .plain = 0.5f, .hill = 0.875f});
  constexpr float min_z = 0.0f;
  constexpr float max_z = 8.0f;
  const std::vector<std::vector<float>> altitudes = {{1.0f, 1.5f, 4.0f, 4.5f, 7.0f, 7.5f}};
  const std::vector<std::vector<Biome>> expected = {
      {Biome::WATER, Biome::PLAIN, Biome::PLAIN, Biome::HILL, Biome::HILL, Biome::MOUNTAIN},
  };

  for (std::size_t column = 0; column < altitudes.front().size(); ++column) {
    CAPTURE(column);
    CHECK(classifier.classify_biome(min_z, max_z, altitudes.front()[column]) == expected.front()[column]);
  }

  const auto grid = classifier.classify_biomes(min_z, max_z, altitudes, [] {
    FAIL_CHECK("An in-range altitude was left unclassified");
    return Biome::WATER;
  });
  CHECK(grid == expected);
}

TEST_CASE("Biome thresholds require finite ordered cutoffs in the unit interval") {
  const BiomeThresholds endpoints{.water = 0.0f, .plain = 1.0f, .hill = 1.0f};
  CHECK(BiomeThresholds{}.is_valid());
  CHECK(endpoints.is_valid());
  const BiomeClassifier classifier(endpoints);
  CHECK(classifier.classify_biome(0.0f, 1.0f, 0.0f) == Biome::WATER);
  CHECK(classifier.classify_biome(0.0f, 1.0f, 1.0f) == Biome::PLAIN);

  const BiomeThresholds invalid[] = {
      {.water = -0.1f},
      {.hill = 1.1f},
      {.water = 0.7f},
      {.plain = 0.8f},
      {.water = std::numeric_limits<float>::quiet_NaN()},
      {.plain = std::numeric_limits<float>::infinity()},
      {.hill = -std::numeric_limits<float>::infinity()},
  };

  for (const auto& thresholds : invalid) {
    CAPTURE(thresholds.water);
    CAPTURE(thresholds.plain);
    CAPTURE(thresholds.hill);
    CHECK_FALSE(thresholds.is_valid());
    CHECK_FALSE(BiomeClassifier(thresholds).classify_biome(0.0f, 1.0f, 0.5f).has_value());
  }
}

TEST_CASE("Flat terrain preserves water at its only elevation") {
  const BiomeClassifier classifier;
  constexpr float elevation = 12.0f;
  CHECK(classifier.classify_biome(elevation, elevation, elevation) == Biome::WATER);
  CHECK_FALSE(classifier.classify_biome(elevation, elevation, elevation - 1.0f).has_value());
  CHECK_FALSE(classifier.classify_biome(elevation, elevation, elevation + 1.0f).has_value());

  const auto grid = classifier.classify_biomes(elevation, elevation, {{elevation, elevation}, {elevation}}, [] {
    FAIL_CHECK("A sample on flat terrain was left unclassified");
    return Biome::MOUNTAIN;
  });
  const std::vector<std::vector<Biome>> expected = {{Biome::WATER, Biome::WATER}, {Biome::WATER}};
  CHECK(grid == expected);
}

TEST_CASE("A shared elevation range makes biome classification independent of chunk bounds") {
  const BiomeClassifier local;
  const BiomeClassifier shared({}, {.min = -1.0f, .max = 1.0f});

  CHECK(local.classify_biome(-1.0f, 0.0f, 0.0f) == Biome::MOUNTAIN);
  CHECK(local.classify_biome(0.0f, 1.0f, 0.0f) == Biome::WATER);
  CHECK(shared.classify_biome(-1.0f, 0.0f, 0.0f) == Biome::PLAIN);
  CHECK(shared.classify_biome(0.0f, 1.0f, 0.0f) == Biome::PLAIN);

  const auto grid = shared.classify_biomes(0.0f, 0.0f, {{-2.0f, 0.0f, 2.0f}}, [] {
    FAIL_CHECK("A finite altitude was left unclassified by the shared range");
    return Biome::WATER;
  });
  const std::vector<std::vector<Biome>> expected = {{Biome::WATER, Biome::PLAIN, Biome::MOUNTAIN}};
  CHECK(grid == expected);
}

TEST_CASE("Shared elevation ranges require finite increasing bounds") {
  using sota::BiomeElevationRange;
  const BiomeElevationRange reversed{.min = 1.0f, .max = -1.0f};
  const BiomeElevationRange non_finite{.min = 0.0f, .max = std::numeric_limits<float>::infinity()};
  CHECK_FALSE(BiomeElevationRange{}.is_valid());
  CHECK_FALSE(reversed.is_valid());
  CHECK_FALSE(non_finite.is_valid());
}
