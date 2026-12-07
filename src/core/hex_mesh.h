#pragma once

#include <memory>

#include "core/mesh.h"       // for SotaMesh, Orientation, Tess...
#include "core/tile_mesh.h"  // for TileMesh
#include "misc/types.h"      // for ClipOptions
#include "primitives/edge.h"
#include "primitives/face.h"
#include "primitives/hexagon.h"
#include "primitives/polygon.h"
#include "primitives/triangle.h"
#include "tal/arrays.h"
#include "tal/material.h"   // for Material
#include "tal/reference.h"  // for Ref
#include "tal/vector3.h"
#include "tal/wrapped.h"

namespace sota {
class Hexagon;

/**
 * @brief Construction settings for a hex mesh built from a supplied Hexagon.
 *
 * The iterative path also uses the clipping and frame settings.
 */
class HexMeshParams {
 public:
  HexMeshParams(int id, int divisions, Orientation orientation, TesselationMode tesselation_mode,
                const Ref<Material>& material = {}, ClipOptions clip_options = {}, bool frame_state = false,
                float frame_offset = 0.0f)
      : _id(id),
        _divisions(divisions),
        _orientation(orientation),
        _tesselation_mode(tesselation_mode),
        _material(material),
        _clip_options(clip_options),
        _frame_state(frame_state),
        _frame_offset(frame_offset) {}

 private:
  friend class HexMeshBase;
  friend class RidgeMesh;

  int _id;
  int _divisions;
  Orientation _orientation;
  TesselationMode _tesselation_mode;
  Ref<Material> _material;
  ClipOptions _clip_options;
  // TODO clarify framing for ridge grids and subclasses.
  bool _frame_state;
  float _frame_offset;
};

/// Shared tessellation and UV mapping for meshes built from hexagonal faces.
class HexMeshBase : public SotaMesh {
  GDCLASS(HexMeshBase, SotaMesh)

 public:
  void set_frame_state(bool state) { _frame_state = state; }
  void set_frame_value(float value) { _frame_offset = value; }

  void set_clip_options(ClipOptions p_options) { _clip_options = p_options; }

 protected:
  HexMeshBase();
  HexMeshBase(Hexagon hex, HexMeshParams params);
  static void _bind_methods();
  void init_impl() override;

  void calculate_vertices_recursion();  // not tested e.g. for clips
  void calculate_vertices_iteration();

  bool _frame_state{false};
  float _frame_offset{0.0};

  ClipOptions _clip_options;

 private:
  void add_frame();
  void calculate_tex_uv1() override;

  void z_clip(float boundary, float half_z_step);
};

/// Regular flat hex mesh. Changing the diameter rebuilds it around its center.
class RegularHexMesh : public HexMeshBase {
  GDCLASS(RegularHexMesh, HexMeshBase)

 public:
  RegularHexMesh();
  RegularHexMesh(Hexagon hex, HexMeshParams params);

  void set_diameter(float diameter);
  float get_diameter() const;

 protected:
  static void _bind_methods();

 private:
  float _diameter{1.0f};
};

/// Mesh built from the existing corners of a polyhedron face.
class IrregularHexMesh : public HexMeshBase {
  GDCLASS(IrregularHexMesh, HexMeshBase)

 public:
  IrregularHexMesh() = default;
  IrregularHexMesh(Hexagon hex, HexMeshParams params) : HexMeshBase(hex, params) {}

 protected:
  static void _bind_methods() {}
};

/**
 * @brief TileMesh implementation used for plain hex-grid tiles.
 *
 * Holds a reference to an initialized RegularHexMesh and uses that mesh as the source of the tile ID.
 */
class SimpleMesh : public TileMesh {
  GDCLASS(SimpleMesh, TileMesh)
 public:
  SimpleMesh() = default;  // required by godot
  int get_id() override;
  RegularHexMesh* inner_mesh() const override { return _hex_mesh.ptr(); }
  SimpleMesh(Hexagon hex, HexMeshParams params);

 protected:
  static void _bind_methods() {}

 private:
  Ref<RegularHexMesh> _hex_mesh;
};

}  // namespace sota
