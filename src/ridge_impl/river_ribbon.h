#pragma once

#include <map>
#include <unordered_set>
#include <vector>

#include "misc/terminal_basins.h"
#include "terrain/terrain_state.h"
#include "tal/arrays.h"
#include "tal/mesh.h"
#include "tal/node.h"
#include "tal/reference.h"
#include "tal/texture.h"

namespace sota {

class RiverMesh;

class SotaMesh;

// A zero diameter uses the local geometry of polyhedron tiles.
// River ribbons end at the shared edges of submerged tiles.
Vector3Array make_river_network(const RiverRouting& routing, const std::map<int, const SotaMesh*>& tiles,
                                float tile_diameter = 0.0f, const std::unordered_set<int>& submerged_tiles = {},
                                float width_scale = 1.0f, const std::map<int, Vector3Array>& geometry = {},
                                RiverGeometryDiagnostics* diagnostics = nullptr);

// Project the existing drainage network onto the perimeter of planar hex tiles.
Vector3Array make_hex_edge_river_network(const RiverRouting& routing,
                                        const std::map<int, const SotaMesh*>& tiles, float tile_diameter,
                                        const std::unordered_set<int>& submerged_tiles, float width_scale,
                                        const std::map<int, Vector3Array>& geometry = {},
                                        RiverGeometryDiagnostics* diagnostics = nullptr);

// Project an authored triangle strip onto planar terrain triangles, preserving
// its bank outline and any gaps between braided channels.
Vector3Array project_river_ribbon(const Vector3Array& strip, const std::vector<Vector3Array>& terrain, float lift);

struct BasinSurfaces {
  Vector3Array lakes;
  Vector3Array marshes;
  std::map<int, Vector3Array> lake_tiles;
  std::map<int, Vector3Array> marsh_tiles;
};

// include_lakes is false for terrain grids, whose lake tiles are promoted to Water biome meshes.
BasinSurfaces make_basin_surfaces(const std::vector<TerminalBasin>& basins,
                                  const std::map<int, const SotaMesh*>& tiles, bool include_lakes = true,
                                  const std::map<int, Vector3Array>& geometry = {});

void update_river_mesh(Node3D& parent, RiverMesh*& instance, const Vector3Array& vertices,
                       const BasinSurfaces& basins = {}, const Ref<Texture>& water_texture = {}, bool radial = false);

}  // namespace sota
