#pragma once

#include <vector>

#include "ridge_impl/coastal_segments.h"
#include "tal/curve2d.h"
#include "tal/vector4.h"

namespace sota {

// One profile per grid. Each disconnected coast has its own distance origin and wet side.
class CoastalProfile : public RefCounted {
  GDCLASS(CoastalProfile, RefCounted)

 public:
  void setup(const Array& paths, const Dictionary& banks, const Vector2Array& water_centers, double level,
             double diameter, int divisions);
  void authored(int mode, double height, const Vector4Array& beaches, Vector3 widths, Vector3 axis, Vector2 taper);
  void procedural(int64_t seed, Vector2 playa, Vector2 cliff, Vector2 width, Vector2 height, double transition);
  bool rebuild(double p_displacement);
  uint64_t outline_version() const { return outline_revision; }
  uint64_t version() const { return revision; }
  double tile_diameter() const { return diameter; }
  Vector2 ground_offset() const;
  Array curves() const;
  Vector2Array sides() const;
  Ref<CoastalSegments> segments(int index) const;
  Dictionary targets() const { return mapping; }
  Vector3Array slopes() const { return strip; }
  Vector3 shore(Vector2 p) const;
  Vector3 mainland(Vector2 p) const;
  Vector4 land(Vector2 p) const;
  bool sheltered(Vector2 p) const;
  Vector2 closest(Vector2 p) const;

 protected:
  static void _bind_methods();

 private:
  struct Coast {
    Ref<Curve2D> curve;
    Ref<CoastalSegments> segments;
    Vector2 side;
    bool closed;
    Vector2Array samples;
    Vector3Array sections;
  };
  struct Location {
    const Coast* coast;
    Vector2 point;
  };
  Location nearest(Vector2 p) const;
  double exposure(const Coast& coast, double offset) const;
  Vector3 section(const Coast& coast, Vector2 p, double distance = 0) const;
  void sample_segments(Coast& coast) const;

  std::vector<Coast> coasts;
  Array paths;
  Vector2Array centers;
  Vector3Array tops;
  Dictionary mapping;
  Vector3Array strip;
  int divisions = 0;
  double level = 0, diameter = 1;
  uint64_t outline_revision = 0, revision = 0;
  double displacement = 0;
  bool generated = false;
  int mode = 0;
  double cliff_height = 0;
  Vector4Array beaches;
  Vector3 widths, axis;
  Vector2 taper;
  int64_t seed = 0;
  Vector2 playa, cliff, width, height;
  double transition = 0;
};

}  // namespace sota
