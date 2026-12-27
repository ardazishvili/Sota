#pragma once

#include "tal/arrays.h"
#include "tal/godot_core.h"
#include "tal/reference.h"
#include "tal/vector2.h"
#include "tal/vector2i.h"
#include "tal/vector3.h"
#include "tal/wrapped.h"

namespace sota {

class SotaShoreline : public RefCounted {
  GDCLASS(SotaShoreline, RefCounted)

 public:
  static Vector2i key(Vector3 point);
  static Array trace(const Array& tiles, const IntArray& pairs);
  static Vector3Array deform(const Vector3Array& vertices, const Dictionary& targets);
  static Vector3Array water_fan(const Vector3Array& vertices, int divisions);
  static Vector3Array water_rings(const Vector3Array& fan, int rings);
  static double clearance(const Vector2Array& curve, int i, int divisions);
  static Vector2Array sample_coast(const Vector2Array& path, int divisions, double amplitude, Dictionary targets);
  static Vector2Array chaikin(const Vector2Array& path, int divisions);
  static double height(double distance, double width, double level, double inland);
  static Vector3Array slope(const Vector2Array& curve, double level, Vector2 water_side);

 protected:
  static void _bind_methods();
};

}  // namespace sota
