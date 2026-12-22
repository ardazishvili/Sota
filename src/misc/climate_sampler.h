#pragma once

#include <optional>

#include "misc/climate_classification.h"
#include "misc/climate_sampling_settings.h"
#include "tal/noise.h"
#include "tal/reference.h"
#include "tal/vector3.h"

namespace sota {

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
