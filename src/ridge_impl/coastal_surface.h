#pragma once

#include "ridge_impl/coastal_profile.h"
#include "tal/arrays.h"
#include "tal/godot_core.h"
#include "tal/reference.h"
#include "tal/surface_tool.h"
#include "tal/vector2.h"
#include "tal/vector3.h"
#include "tal/wrapped.h"

namespace sota {

// Builds presentation geometry from the grid snapshot. Profile queries
// return beach width, cliff weight and height in terrain-local coordinates.
class CoastalSurface : public RefCounted {
  GDCLASS(CoastalSurface, RefCounted)
 public:
  Array land(const Array& tiles, const Dictionary& targets, const Ref<CoastalProfile>& profile, double level, int seed,
             double diameter, Vector2 cliff_range) const;
  Ref<ArrayMesh> bank(const Vector3Array& vertices, const Ref<CoastalProfile>& profile) const;
  Ref<ArrayMesh> spray(const Array& curves, const Vector2Array& water_sides, double level,
                       const Ref<CoastalProfile>& profile) const;
  Dictionary water(const Vector3Array& vertices, const Array& curves) const;
  Array seabed(const Array& water, const IntArray& sources, int seed, Vector3 phase, Vector2 shift, double width,
               double ridge_shift) const;

 protected:
  static void _bind_methods();
};

}  // namespace sota
