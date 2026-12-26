#pragma once

#include <cstdint>

#include "ridge_impl/coastal_profile.h"
#include "tal/arrays.h"
#include "tal/godot_core.h"
#include "tal/reference.h"
#include "tal/surface_tool.h"
#include "tal/vector3.h"
#include "tal/wrapped.h"

namespace sota {

class CoastalWater : public RefCounted {
  GDCLASS(CoastalWater, RefCounted)

 public:
  Vector3Array setup(const Vector3Array& vertices, int p_divisions);
  const Array& water_arrays() const { return arrays; }
  const IntArray& water_sources() const { return sources; }
  Dictionary update(const Ref<CoastalProfile>& profile, int64_t p_seed);

 protected:
  static void _bind_methods();

 private:
  Vector3Array fan;
  int divisions = 0;
  Ref<CoastalProfile> cached_profile;
  uint64_t outline_revision = 0, revision = 0;
  int64_t seed = 0;
  Array arrays;
  IntArray sources;
  Dictionary nearshore;
  Vector3 phase;
  Ref<ArrayMesh> ocean;
  Ref<ArrayMesh> seafloor;
};

}  // namespace sota
