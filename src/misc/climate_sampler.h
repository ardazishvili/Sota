#pragma once

#include <cstdint>
#include <optional>

#include "misc/climate_classification.h"
#include "tal/noise.h"
#include "tal/reference.h"
#include "tal/vector3.h"

namespace sota {

struct ClimateSamplingSettings {
  std::int32_t seed = 0;
  float moisture_frequency = 0.10f;
  float temperature_frequency = 0.07f;

  bool is_valid() const;
  constexpr bool operator==(const ClimateSamplingSettings& other) const noexcept {
    return seed == other.seed && moisture_frequency == other.moisture_frequency &&
           temperature_frequency == other.temperature_frequency;
  }
  constexpr bool operator!=(const ClimateSamplingSettings& other) const noexcept { return !(*this == other); }
};

class ClimateSampler {
 public:
  explicit ClimateSampler(const ClimateSamplingSettings& settings);

  // Positions are local to the terrain. Grids sample XZ, while polyhedra sample XYZ.
  std::optional<ClimateSample> sample_grid(Vector3 center) const;
  std::optional<ClimateSample> sample_polyhedron(Vector3 center) const;

 private:
  Ref<FastNoiseLite> _moisture;
  Ref<FastNoiseLite> _temperature;
};

}  // namespace sota
