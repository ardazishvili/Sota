#include "misc/biome_classification.h"

#include <algorithm>
#include <cmath>

namespace sota {

bool BiomeThresholds::is_valid() const {
  return std::isfinite(water) && std::isfinite(plain) && std::isfinite(hill) &&
         0.0f <= water && water <= plain && plain <= hill && hill <= 1.0f;
}

bool BiomeElevationRange::is_valid() const {
  return std::isfinite(min) && std::isfinite(max) && min < max && std::isfinite(max - min);
}

BiomeClassifier::BiomeClassifier(BiomeThresholds thresholds, BiomeElevationRange shared_range)
    : _thresholds(thresholds.is_valid() ? std::optional{thresholds} : std::nullopt),
      _shared_range(shared_range.is_valid() ? std::optional{shared_range} : std::nullopt) {}

BiomeClassifier::BiomeClassifier(float water_threshold, float plain_threshold, float hill_threshold)
    : BiomeClassifier(BiomeThresholds{.water = water_threshold, .plain = plain_threshold, .hill = hill_threshold}) {}

std::optional<Biome> BiomeClassifier::classify_biome(float min_z, float max_z, float cur_z) const {
  if (!_thresholds) {
    return std::nullopt;
  }

  if (_shared_range && std::isfinite(cur_z)) {
    min_z = _shared_range->min;
    max_z = _shared_range->max;
    cur_z = std::clamp(cur_z, min_z, max_z);
  }

  if (min_z == max_z) {
    if (std::isfinite(min_z) && cur_z == min_z) {
      return Biome::WATER;
    }
    return std::nullopt;
  }

  const auto amplitude = max_z - min_z;
  const auto water_max_z = min_z + amplitude * _thresholds->water;
  const auto plain_max_z = min_z + amplitude * _thresholds->plain;
  const auto hill_max_z = min_z + amplitude * _thresholds->hill;

  if (min_z <= cur_z && cur_z <= water_max_z) {
    return Biome::WATER;
  }
  if (water_max_z < cur_z && cur_z <= plain_max_z) {
    return Biome::PLAIN;
  }
  if (plain_max_z < cur_z && cur_z <= hill_max_z) {
    return Biome::HILL;
  }
  if (hill_max_z < cur_z && cur_z <= max_z) {
    return Biome::MOUNTAIN;
  }
  return std::nullopt;
}

std::vector<std::vector<Biome>> BiomeClassifier::classify_biomes(float min_z, float max_z,
                                                                const std::vector<std::vector<float>>& altitudes,
                                                                Biome (*on_unclassified)()) const {
  std::vector<std::vector<Biome>> biomes;
  biomes.reserve(altitudes.size());
  for (const auto& row : altitudes) {
    auto& biome_row = biomes.emplace_back();
    biome_row.reserve(row.size());
    for (float altitude : row) {
      const auto biome = classify_biome(min_z, max_z, altitude);
      biome_row.push_back(biome ? *biome : on_unclassified());
    }
  }
  return biomes;
}

}  // namespace sota
