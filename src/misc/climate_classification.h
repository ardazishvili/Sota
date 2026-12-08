#pragma once

#include <optional>

#include "misc/biome.h"

namespace sota {

enum class LandCover {
  NONE,
  COLD_DESERT,
  TUNDRA,
  BOREAL_FOREST,
  DESERT,
  GRASSLAND,
  TEMPERATE_FOREST,
  HOT_DESERT,
  SAVANNA,
  TROPICAL_FOREST,
};

struct ClimateSample {
  float moisture;
  float temperature;
};

// Cooling is measured in normalized temperature per unit above the terrain datum.
ClimateSample cool_at_elevation(ClimateSample sample, float elevation, float cooling);

struct ClimateThresholds {
  float dry_moisture = 0.30f;
  float wet_moisture = 0.60f;
  float cold_temperature = 0.25f;
  float hot_temperature = 0.75f;
  float snow_temperature = 0.25f;

  bool is_valid() const;
  bool operator==(const ClimateThresholds&) const = default;
};

struct TileClimate {
  LandCover land_cover = LandCover::NONE;
  bool snow_covered = false;
};

// Water has no land cover or snow. Invalid land samples or thresholds have no classification.
std::optional<TileClimate> classify_climate(Biome biome, ClimateSample sample,
                                            const ClimateThresholds& thresholds = {});

}  // namespace sota
