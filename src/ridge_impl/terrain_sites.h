#pragma once

#include <vector>

#include "tal/arrays.h"
#include "tal/godot_core.h"
#include "tal/image.h"
#include "tal/path3d.h"
#include "tal/reference.h"
#include "tal/transform3d.h"
#include "tal/vector2.h"
#include "tal/vector3.h"
#include "tal/vector4.h"
#include "tal/wrapped.h"

namespace sota {

class TerrainSites : public RefCounted {
  GDCLASS(TerrainSites, RefCounted)

 public:
  void setup(const Vector3Array& sites, const Array& paths, Vector2 origin, float extent);
  Vector4Array grade(const Vector4Array& samples, float vertical_factor) const;
  void paint(const Ref<Image>& field) const;
  Dictionary clear_sites(const Dictionary& groups) const;
  Transform3D bridge_transform(const Ref<Curve3D>& channel, Vector3 hint, float deck_height) const;

 protected:
  static void _bind_methods();

 private:
  struct Segment {
    Vector2 start;
    Vector2 end;
  };

  Vector3Array _sites;
  std::vector<Segment> _segments;
  Vector2 _origin;
  float _extent = 0.0f;
  Vector2 _minimum;
  Vector2 _maximum;

  bool in_bounds(Vector2 point, float radius) const;
  float trail_distance(Vector2 point) const;
  bool clear_of_road(const Transform3D& item) const;
};

}  // namespace sota
