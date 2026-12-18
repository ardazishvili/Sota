#pragma once

#include "tal/arrays.h"
#include "tal/mesh.h"
#include "tal/reference.h"
#include "tal/texture.h"

namespace sota {

class RiverMesh : public MeshInstance3D {
  GDCLASS(RiverMesh, MeshInstance3D);

 public:
  RiverMesh();

  // An authored channel in local XZ coordinates. Widths are full widths,
  // with one value per centerline point. Elevation comes from the centerline.
  void set_channel(const Vector3Array& centerline, const FloatArray& widths);
  void set_braided_channel(const Vector3Array& centerline, const FloatArray& widths, const FloatArray& gaps,
                          const FloatArray& gap_offsets);
  void set_channel_triangles(const Vector3Array& vertices);
  void set_network(const Vector3Array& channels, const Vector3Array& lakes, const Vector3Array& marshes,
                   const Ref<Texture>& water_texture, bool radial);

 protected:
  static void _bind_methods();
};

}  // namespace sota
