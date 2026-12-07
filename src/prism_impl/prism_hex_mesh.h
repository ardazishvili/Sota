#pragma once

#include "core/hex_mesh.h"   // for RegularHexMesh, HexMeshParams
#include "core/tile_mesh.h"  // for TileMesh
#include "misc/types.h"
#include "primitives/hexagon.h"  // for Hexagon
#include "tal/godot_core.h"
#include "tal/reference.h"  // for Ref
#include "tal/wrapped.h"

namespace sota {

struct PrismHexMeshParams {
  HexMeshParams hex_mesh_params;
  float height{0.0};
};

class PrismHexMesh : public RegularHexMesh {
  GDCLASS(PrismHexMesh, RegularHexMesh)
 public:
  PrismHexMesh() = default;  // existence is 'must' for Godot
  PrismHexMesh(const PrismHexMesh& other) = delete;
  PrismHexMesh(PrismHexMesh&& other) = delete;
  // copying operator= defined inside GDCLASS
  PrismHexMesh& operator=(PrismHexMesh&& rhs) = delete;

  void set_height(const float p_height);
  float get_height() const;

  PrismHexMesh(Hexagon hex, PrismHexMeshParams params);

 protected:
  static void _bind_methods();
  void init_impl() override;

 private:
  float _height{0.0};
};

class IrregularPrismHexMesh : public IrregularHexMesh {
  GDCLASS(IrregularPrismHexMesh, IrregularHexMesh)

 public:
  IrregularPrismHexMesh() = default;
  IrregularPrismHexMesh(Hexagon hex, PrismHexMeshParams params)
      : IrregularHexMesh(hex, params.hex_mesh_params), _height(params.height) {}

  void set_height(float height);
  float get_height() const { return _height; }

 protected:
  static void _bind_methods();
  void init_impl() override;

 private:
  float _height{0.0f};
};

class PrismHexTile : public TileMesh {
  GDCLASS(PrismHexTile, TileMesh)
 public:
  PrismHexTile() = default;  // required by godot

  int get_id() override { return _prism_hex_mesh->get_id(); }
  IrregularHexMesh* inner_mesh() const override { return _prism_hex_mesh.ptr(); }
  PrismHexTile(Hexagon hex, PrismHexMeshParams params)
      : _prism_hex_mesh(Ref<IrregularPrismHexMesh>(memnew(IrregularPrismHexMesh(hex, params)))) {
    _prism_hex_mesh->init();
  }

 protected:
  static void _bind_methods() {}

 private:
  Ref<IrregularPrismHexMesh> _prism_hex_mesh;
};

Ref<PrismHexMesh> make_prism_mesh(Hexagon hex, PrismHexMeshParams params);

}  // namespace sota
