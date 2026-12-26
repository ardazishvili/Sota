#pragma once

#include "tal/arrays.h"
#include "tal/godot_core.h"
#include "tal/noise.h"
#include "tal/reference.h"
#include "tal/wrapped.h"

namespace sota {

class TerrainScatter : public RefCounted {
  GDCLASS(TerrainScatter, RefCounted)

 public:
  // Samples are in placement order: planar x/y, graded elevation, signed bank distance.
  // Cuts use the same indices. The caller applies settlement exclusions to the returned groups.
  Dictionary generate(const Vector4Array& samples, const FloatArray& cuts, const Ref<FastNoiseLite>& noise,
                      double diameter, double vertical_scale, const Dictionary& settings) const;
  Dictionary filter_obstacles(const Dictionary& groups) const;

 protected:
  static void _bind_methods();
};

}  // namespace sota
