#pragma once

#include <cstdint>
#include <vector>

#include "tal/arrays.h"
#include "tal/godot_core.h"
#include "tal/reference.h"
#include "tal/vector2.h"
#include "tal/vector3.h"
#include "tal/wrapped.h"

namespace sota {

class CoastalSegments : public RefCounted {
  GDCLASS(CoastalSegments, RefCounted)

 public:
  void generate(double length, bool closed, int64_t seed_value, Vector2 playa, Vector2 cliff, Vector2 width,
                Vector2 height, double transition, const FloatArray& scores, double midpoint);
  Vector3 sample(double offset) const;
  Array get_runs() const;
  bool get_fallback() const { return fallback; }
  double get_phase() const { return phase; }

 protected:
  static void _bind_methods();

 private:
  struct Run {
    double start;
    double length;
    bool rock;
    double width = 0.0;
    double height = 0.0;

    Vector3 profile() const { return Vector3(width, rock ? 1.0 : 0.0, height); }
  };

  std::vector<Run> runs;
  double total = 0.0;
  double phase = 0.0;
  double transition = 0.0;
  bool closed = false;
  bool fallback = false;
};

}  // namespace sota
