#pragma once

#include "misc/biome_classification.h"
#include "tal/resource.h"
#include "tal/vector2.h"
#include "tal/vector3.h"

namespace sota {

class BiomeSettings : public Resource {
  GDCLASS(BiomeSettings, Resource);

 public:
  // The components are the upper cutoffs for water, plain, and hill.
  void set_thresholds(Vector3 thresholds);
  Vector3 get_thresholds() const;

  void set_elevation_range(Vector2 range);
  Vector2 get_elevation_range() const;

  BiomeThresholds thresholds() const { return _thresholds; }
  BiomeElevationRange elevation_range() const { return _elevation_range; }

 protected:
  static void _bind_methods();

 private:
  BiomeThresholds _thresholds;
  BiomeElevationRange _elevation_range;
};

}  // namespace sota
