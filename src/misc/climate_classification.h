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

  bool is_valid() const;
  constexpr bool operator==(const ClimateThresholds& other) const noexcept {
    return dry_moisture == other.dry_moisture && wet_moisture == other.wet_moisture &&
           cold_temperature == other.cold_temperature && hot_temperature == other.hot_temperature;
  }
  constexpr bool operator!=(const ClimateThresholds& other) const noexcept { return !(*this == other); }
};

struct TileClimate {
  LandCover land_cover = LandCover::NONE;
  std::optional<ClimateSample> sample;
};

// Water has no land cover. Invalid land samples or thresholds have no classification.
std::optional<TileClimate> classify_climate(Biome biome, ClimateSample sample,
                                            const ClimateThresholds& thresholds = {});

// Shared combined climate classification used by closed terrain and overlays.
TileClimate classify_sampled_climate(Biome biome, std::optional<ClimateSample> sample, float summit,
                                     float river_proximity, float river_moisture_boost, float elevation_cooling,
                                     const ClimateThresholds& thresholds);

}  // namespace sota
