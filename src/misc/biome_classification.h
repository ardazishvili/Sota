#pragma once

#include <optional>
#include <vector>

#include "misc/biome.h"

namespace sota {

class BiomeClassifier {
 public:
  BiomeClassifier() = default;
  BiomeClassifier(float water_threshold, float plain_threshold, float hill_threshold);

  std::optional<Biome> classify_biome(float min_z, float max_z, float cur_z) const;
  std::vector<std::vector<Biome>> classify_biomes(float min_z, float max_z,
                                                 const std::vector<std::vector<float>>& altitudes,
                                                 Biome (*on_unclassified)()) const;

 private:
  float _water_threshold = 0.2f;
  float _plain_threshold = 0.65f;
  float _hill_threshold = 0.75f;
};

}  // namespace sota
