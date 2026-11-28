#include "misc/biome_classification.h"

namespace sota {

BiomeClassifier::BiomeClassifier(float water_threshold, float plain_threshold, float hill_threshold)
    : _water_threshold(water_threshold), _plain_threshold(plain_threshold), _hill_threshold(hill_threshold) {}

std::optional<Biome> BiomeClassifier::classify_biome(float min_z, float max_z, float cur_z) const {
  const auto amplitude = max_z - min_z;
  const auto water_max_z = min_z + amplitude * _water_threshold;
  const auto plain_max_z = min_z + amplitude * _plain_threshold;
  const auto hill_max_z = min_z + amplitude * _hill_threshold;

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
