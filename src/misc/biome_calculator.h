#pragma once

#include <vector>

#include "misc/biome_classification.h"

namespace sota {

class BiomeCalculator {
 public:
  BiomeCalculator();
  /// Logs invalid thresholds once and uses the default cutoffs.
  explicit BiomeCalculator(BiomeThresholds thresholds, BiomeElevationRange shared_range = {});
  BiomeCalculator(float water_threshold, float plain_threshold, float hill_threshold);
  Biome calculate_biome(float min_z, float max_z, float cur_z) const;
  std::vector<std::vector<Biome>> calculate_biomes(float min_z, float max_z, std::vector<std::vector<float>> altitudes);

 private:
  BiomeClassifier _classifier;
};

}  // namespace sota
