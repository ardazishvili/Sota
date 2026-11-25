#pragma once

#include <map>      // for map
#include <utility>  // for pair

#include "primitives/hexagon.h"     // for Hexagon
#include "primitives/pentagon.h"    // for Pentagon
#include "ridge_impl/ridge_mesh.h"  // for RidgeMesh, RidgeHexMeshParams
#include "tal/wrapped.h"  // for GDCLASS

namespace sota {

class WaterMesh : public RidgeMesh {
  GDCLASS(WaterMesh, RidgeMesh)
 public:
  WaterMesh() = default;  // existence is 'must' for Godot
  WaterMesh(const WaterMesh& other) = delete;
  WaterMesh(WaterMesh&& other) = delete;
  // copying operator= defined inside GDCLASS
  WaterMesh& operator=(WaterMesh&& rhs) = delete;

  WaterMesh(Hexagon hex, RidgeHexMeshParams params) : RidgeMesh(hex, params) {}
  WaterMesh(Pentagon pentagon, RidgePentagonMeshParams params) : RidgeMesh(pentagon, params) {}
  void calculate_final_heights(DiscreteVertexToDistance& distance_map, float diameter, int divisions) override;

  void submerge_interior_edges(float diameter, float submerged_height);

 protected:
  static void _bind_methods() {}

};

}  // namespace sota
