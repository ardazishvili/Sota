#pragma once

#include <map>
#include <unordered_set>

#include "misc/terminal_basins.h"
#include "tal/arrays.h"
#include "tal/mesh.h"
#include "tal/node.h"
#include "tal/reference.h"
#include "tal/texture.h"

namespace sota {

class SotaMesh;

// A zero diameter uses the local geometry of polyhedron tiles.
// River ribbons end at the shared edges of submerged tiles.
Vector3Array make_river_network(const RiverRouting& routing, const std::map<int, const SotaMesh*>& tiles,
                                float tile_diameter = 0.0f, const std::unordered_set<int>& submerged_tiles = {},
                                float width_scale = 1.0f);

struct BasinSurfaces {
  Vector3Array lakes;
  Vector3Array marshes;
};

// include_lakes is false for terrain grids, whose lake tiles are promoted to Water biome meshes.
BasinSurfaces make_basin_surfaces(const std::vector<TerminalBasin>& basins,
                                  const std::map<int, const SotaMesh*>& tiles, bool include_lakes = true);

void update_river_mesh(Node3D& parent, MeshInstance3D*& instance, const Vector3Array& vertices,
                       const BasinSurfaces& basins = {}, const Ref<Texture>& water_texture = {}, bool radial = false);

}  // namespace sota
