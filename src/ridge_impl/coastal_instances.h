#pragma once

#include <cstdint>

#include "ridge_impl/coastal_profile.h"
#include "tal/arrays.h"
#include "tal/godot_core.h"
#include "tal/material.h"
#include "tal/node.h"
#include "tal/reference.h"
#include "tal/wrapped.h"

namespace sota {

class CoastalInstances : public RefCounted {
  GDCLASS(CoastalInstances, RefCounted)

 public:
  Dictionary replace_land(const Array& tiles, const Array& meshes, const Ref<Material>& material) const;
  void palms(Node3D* layer, const Array& transforms, const Array& meshes) const;
  void scale_palms(Node3D* layer, double ratio) const;
  Dictionary vegetation(Node3D* layer, Node3D* palms, const Dictionary& surfaces, int64_t seed, double level,
                        const Ref<CoastalProfile>& profile, const Dictionary& models) const;

 protected:
  static void _bind_methods();
};

}  // namespace sota
