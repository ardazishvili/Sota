#pragma once

#include <optional>
#include <vector>

#include "misc/biome.h"

namespace sota {

struct BiomeThresholds {
  bool operator==(const BiomeThresholds&) const = default;

  float water = 0.2f;
  float plain = 0.65f;
  float hill = 0.75f;

  /// Equal cutoffs are allowed and leave the intervening band empty.
  bool is_valid() const;
};

struct BiomeElevationRange {
  bool operator==(const BiomeElevationRange&) const = default;

  float min = 0.0f;
  float max = 0.0f;

  bool is_valid() const;
};

class BiomeClassifier {
 public:
  BiomeClassifier() = default;
  explicit BiomeClassifier(BiomeThresholds thresholds, BiomeElevationRange shared_range = {});
  BiomeClassifier(float water_threshold, float plain_threshold, float hill_threshold);

  /// A sample at the sole elevation of flat terrain is classified as water.
  /// Returns no biome for invalid thresholds or an unclassified altitude.
  std::optional<Biome> classify_biome(float min_z, float max_z, float cur_z) const;
  std::vector<std::vector<Biome>> classify_biomes(float min_z, float max_z,
                                                 const std::vector<std::vector<float>>& altitudes,
                                                 Biome (*on_unclassified)()) const;

 private:
  std::optional<BiomeThresholds> _thresholds{BiomeThresholds{}};
  std::optional<BiomeElevationRange> _shared_range;
};

}  // namespace sota
