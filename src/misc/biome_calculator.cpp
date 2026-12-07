#include "biome_calculator.h"

#include "tal/godot_core.h"
#include "tal/godot_string.h"

namespace sota {
namespace {

BiomeThresholds resolve_thresholds(BiomeThresholds thresholds) {
  if (thresholds.is_valid()) {
    return thresholds;
  }

  printerr(String("Invalid biome thresholds (water: ") + String::num(thresholds.water) +
           ", plain: " + String::num(thresholds.plain) + ", hill: " + String::num(thresholds.hill) +
           "). Using the default biome thresholds.");
  return {};
}

Biome report_unclassified_altitude() {
  printerr("Non reachable: unknown biome");
  return Biome::WATER;
}

}  // namespace

BiomeCalculator::BiomeCalculator() = default;

BiomeCalculator::BiomeCalculator(BiomeThresholds thresholds, BiomeElevationRange shared_range)
    : _classifier(resolve_thresholds(thresholds), shared_range) {}

BiomeCalculator::BiomeCalculator(float water_threshold, float plain_threshold, float hill_threshold)
    : BiomeCalculator(BiomeThresholds{.water = water_threshold, .plain = plain_threshold, .hill = hill_threshold}) {}

Biome BiomeCalculator::calculate_biome(float min_z, float max_z, float cur_z) const {
  const auto biome = _classifier.classify_biome(min_z, max_z, cur_z);
  return biome ? *biome : report_unclassified_altitude();
}

std::vector<std::vector<Biome>> BiomeCalculator::calculate_biomes(float min_z, float max_z,
                                                               std::vector<std::vector<float>> altitudes) {
  return _classifier.classify_biomes(min_z, max_z, altitudes, report_unclassified_altitude);
}

}  // namespace sota
