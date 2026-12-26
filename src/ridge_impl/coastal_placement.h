#pragma once

#include <cstdint>

#include "ridge_impl/coastal_profile.h"
#include "tal/arrays.h"
#include "tal/curve2d.h"
#include "tal/godot_core.h"
#include "tal/reference.h"
#include "tal/vector2.h"
#include "tal/vector3.h"
#include "tal/wrapped.h"

namespace sota {

class CoastalPlacement : public RefCounted {
  GDCLASS(CoastalPlacement, RefCounted)

 public:
  Array palms(const Dictionary& surfaces, int64_t seed, const Vector2Array& centers, double radius, double palm_scale,
              Vector3 terrain_scale) const;
  Dictionary vegetation(const Dictionary& surfaces, int64_t seed, double level, const Vector3Array& palms,
                        Vector3 terrain_scale, const Dictionary& variants, const Ref<CoastalProfile>& profile) const;
  Vector2 moor_boat(Vector2 fallback, const Ref<Curve2D>& curve, const Array& runs, double diameter, int rings,
                    const Array& water, const IntArray& sources, const Ref<CoastalProfile>& coast) const;
  Dictionary beach_boat(const Dictionary& surfaces, const Ref<Curve2D>& curve, Vector2 water_side, Vector2 mooring,
                        double level, Vector3 terrain_scale, const Ref<CoastalProfile>& coast) const;

 protected:
  static void _bind_methods();
};

}  // namespace sota
