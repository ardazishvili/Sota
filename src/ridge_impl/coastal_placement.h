#pragma once

#include <cstdint>

#include "tal/arrays.h"
#include "tal/callable.h"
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
                        Vector3 terrain_scale, const Dictionary& variants, const Callable& sheltered) const;
  Vector2 moor_boat(Vector2 fallback, const Ref<Curve2D>& curve, const Array& runs, double diameter, int rings,
                    const Array& water, const IntArray& sources, const Callable& section) const;
  Dictionary beach_boat(const Dictionary& surfaces, const Ref<Curve2D>& curve, Vector2 water_side, Vector2 mooring,
                        double level, Vector3 terrain_scale, const Callable& section) const;

 protected:
  static void _bind_methods();
};

}  // namespace sota
