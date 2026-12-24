#pragma once

#include <cmath>
#include <cstdint>

namespace sota {

struct ClimateSamplingSettings {
  std::int32_t seed = 0;
  float moisture_frequency = 0.10f;
  float temperature_frequency = 0.07f;

  bool is_valid() const {
    return std::isfinite(moisture_frequency) && moisture_frequency > 0.0f && std::isfinite(temperature_frequency) &&
           temperature_frequency > 0.0f;
  }
  constexpr bool operator==(const ClimateSamplingSettings& other) const noexcept {
    return seed == other.seed && moisture_frequency == other.moisture_frequency &&
           temperature_frequency == other.temperature_frequency;
  }
  constexpr bool operator!=(const ClimateSamplingSettings& other) const noexcept { return !(*this == other); }
};

}  // namespace sota
