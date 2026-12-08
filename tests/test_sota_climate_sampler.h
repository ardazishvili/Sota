#pragma once

#include <array>
#include <limits>

#include "misc/climate_sampler.h"
#include "tests/test_macros.h"

namespace sota::tests {

TEST_CASE("[Sota][SceneTree] Seeded climate samples are stable across traversal order") {
  const ClimateSamplingSettings settings{.seed = 137};
  const ClimateSampler first(settings);
  const ClimateSampler repeated(settings);
  const ClimateSampler different_seed({.seed = 138});

  const std::array<Vector3, 3> centers{
      Vector3(3.0, -5.0, 7.0), Vector3(-11.0, 8.0, 4.0), Vector3(21.0, 3.0, -9.0),
  };
  const std::array grid{first.sample_grid(centers[0]), first.sample_grid(centers[1]), first.sample_grid(centers[2])};
  const std::array globe{first.sample_polyhedron(centers[0]), first.sample_polyhedron(centers[1]),
                         first.sample_polyhedron(centers[2])};
  bool seed_changes_grid = false;
  bool seed_changes_globe = false;
  for (int i = static_cast<int>(centers.size()) - 1; i >= 0; --i) {
    const auto flat = repeated.sample_grid(centers[i] + Vector3(0, 10, 0));
    const auto sphere = repeated.sample_polyhedron(centers[i]);
    const auto other_flat = different_seed.sample_grid(centers[i]);
    const auto other_sphere = different_seed.sample_polyhedron(centers[i]);
    REQUIRE(grid[i]);
    REQUIRE(globe[i]);
    REQUIRE(flat);
    REQUIRE(sphere);
    REQUIRE(other_flat);
    REQUIRE(other_sphere);
    CHECK(flat->moisture == grid[i]->moisture);
    CHECK(flat->temperature == grid[i]->temperature);
    CHECK(sphere->moisture == globe[i]->moisture);
    CHECK(sphere->temperature == globe[i]->temperature);
    CHECK(classify_climate(Biome::PLAIN, *flat).has_value());
    CHECK(classify_climate(Biome::PLAIN, *sphere).has_value());
    seed_changes_grid |= other_flat->moisture != flat->moisture || other_flat->temperature != flat->temperature;
    seed_changes_globe |=
        other_sphere->moisture != sphere->moisture || other_sphere->temperature != sphere->temperature;
  }
  CHECK(seed_changes_grid);
  CHECK(seed_changes_globe);

  const ClimateSampler invalid({.moisture_frequency = 0.0f});
  CHECK_FALSE(invalid.sample_grid(centers[0]));
  CHECK_FALSE(first.sample_polyhedron(Vector3(0, std::numeric_limits<float>::infinity(), 0)));
}

}  // namespace sota::tests
