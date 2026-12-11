#pragma once

#include "misc/climate_classification.h"
#include "misc/climate_sampler.h"
#include "tal/resource.h"
#include "tal/vector2.h"

namespace sota {

class ClimateSettings : public Resource {
  GDCLASS(ClimateSettings, Resource);

 public:
  void set_seed(std::int32_t seed);
  std::int32_t get_seed() const;
  void set_moisture_frequency(float frequency);
  float get_moisture_frequency() const;
  void set_temperature_frequency(float frequency);
  float get_temperature_frequency() const;

  // X and Y are the lower and upper band cutoffs, respectively.
  void set_moisture_cutoffs(Vector2 cutoffs);
  Vector2 get_moisture_cutoffs() const;
  void set_temperature_cutoffs(Vector2 cutoffs);
  Vector2 get_temperature_cutoffs() const;

  // Temperature reduction per unit above sea level (grids) or the base sphere (polyhedra).
  void set_elevation_cooling(float cooling);
  float get_elevation_cooling() const;

  // Maximum normalized moisture added on river tiles. Zero disables the effect.
  void set_river_moisture_boost(float boost);
  float get_river_moisture_boost() const;

  // Shoreline moisture strength for ridge grids. Zero disables the effect.
  void set_shore_moisture_boost(float boost);
  float get_shore_moisture_boost() const;

  const ClimateSamplingSettings& sampling() const { return _sampling; }
  const ClimateThresholds& thresholds() const { return _thresholds; }

 protected:
  static void _bind_methods();

 private:
  void set_sampling(ClimateSamplingSettings settings);
  void set_thresholds(ClimateThresholds thresholds);

  ClimateSamplingSettings _sampling;
  ClimateThresholds _thresholds;
  float _elevation_cooling = 0.0f;
  float _river_moisture_boost = 0.0f;
  float _shore_moisture_boost = 0.0f;
};

}  // namespace sota
