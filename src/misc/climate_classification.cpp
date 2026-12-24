#include "misc/climate_classification.h"

#include <algorithm>
#include <array>

namespace sota {
namespace {

constexpr std::array land_cover_table{
    std::array{LandCover::COLD_DESERT, LandCover::TUNDRA, LandCover::BOREAL_FOREST},
    std::array{LandCover::DESERT, LandCover::GRASSLAND, LandCover::TEMPERATE_FOREST},
    std::array{LandCover::HOT_DESERT, LandCover::SAVANNA, LandCover::TROPICAL_FOREST},
};

bool is_normalized(float value) {
  return 0.0f <= value && value <= 1.0f;
}

int climate_band(float value, float first_threshold, float second_threshold) {
  if (value < first_threshold) {
    return 0;
  }
  return value < second_threshold ? 1 : 2;
}

}  // namespace

ClimateSample cool_at_elevation(ClimateSample sample, float elevation, float cooling) {
  // Avoid promoting an invalid temperature into the valid range.
  if (is_normalized(sample.temperature) && elevation > 0.0f && cooling > 0.0f) {
    sample.temperature = std::max(sample.temperature - elevation * cooling, 0.0f);
  }
  return sample;
}

bool ClimateThresholds::is_valid() const {
  return is_normalized(dry_moisture) && is_normalized(wet_moisture) && dry_moisture < wet_moisture &&
         is_normalized(cold_temperature) && is_normalized(hot_temperature) && cold_temperature < hot_temperature;
}

std::optional<TileClimate> classify_climate(Biome biome, ClimateSample sample, const ClimateThresholds& thresholds) {
  if (biome == Biome::WATER) {
    return TileClimate{};
  }
  if (!thresholds.is_valid() || !is_normalized(sample.moisture) || !is_normalized(sample.temperature)) {
    return std::nullopt;
  }

  const auto temperature_band = climate_band(sample.temperature, thresholds.cold_temperature, thresholds.hot_temperature);
  const auto moisture_band = climate_band(sample.moisture, thresholds.dry_moisture, thresholds.wet_moisture);
  return TileClimate{land_cover_table[temperature_band][moisture_band], sample};
}

TileClimate classify_sampled_climate(Biome biome, std::optional<ClimateSample> sample, float summit,
                                     float river_proximity, float river_moisture_boost, float elevation_cooling,
                                     const ClimateThresholds& thresholds) {
  if (!sample) {
    return {};
  }
  sample->moisture = std::min(1.0f, sample->moisture + river_proximity * river_moisture_boost);
  if (elevation_cooling > 0.0f) {
    *sample = cool_at_elevation(*sample, summit, elevation_cooling);
  }
  return classify_climate(biome, *sample, thresholds).value_or(TileClimate{});
}

}  // namespace sota
