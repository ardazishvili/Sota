#pragma once

#include <limits>
#include <vector>

#include "tal/arrays.h"
#include "tal/godot_core.h"
#include "tal/noise.h"
#include "tal/reference.h"
#include "tal/transform3d.h"
#include "tal/vector2.h"
#include "tal/vector3.h"
#include "tal/wrapped.h"

namespace sota {

class River;

class MountainSurface : public RefCounted {
  GDCLASS(MountainSurface, RefCounted)

 public:
  void generate(const Array& surfaces, const Array& ranges, const Dictionary& settings,
                const Ref<FastNoiseLite>& noise);
  void carve_river(River* path, const Transform3D& to_grid, bool tributary);

  // Samples and cuts follow first vertex occurrence across all input surfaces.
  // Samples store normalized x/z, elevation and signed distance to the nearest bank.
  Vector4Array get_samples() const;
  FloatArray get_cuts() const;
  Array apply_samples(const Vector4Array& samples) const;
  Array apply_heights(const FloatArray& heights) const;

  Vector3Array shape_profile(const Vector3Array& vertices, const Vector3& center, const Dictionary& settings,
                             const Ref<FastNoiseLite>& noise) const;

 protected:
  static void _bind_methods();

 private:
  struct Sample {
    Vector2 position;
    double elevation = 0.0;
    double bank_distance = std::numeric_limits<double>::infinity();
    double cut = 0.0;
  };

  struct Surface {
    Vector3Array vertices;
    std::vector<size_t> indices;
  };

  struct Drainage;
  struct ChainSettings;
  static void erode(std::vector<Sample>& samples, std::vector<Drainage>& drainage, const ChainSettings& settings);

  double _diameter = 0.0;
  std::vector<Sample> _samples;
  std::vector<Surface> _surfaces;
};

}  // namespace sota
