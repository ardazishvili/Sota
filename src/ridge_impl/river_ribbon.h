#pragma once

#include <map>

#include "misc/river_routing.h"
#include "tal/arrays.h"
#include "tal/mesh.h"
#include "tal/node.h"

namespace sota {

class SotaMesh;

// A zero diameter uses the local geometry of polyhedron tiles.
Vector3Array make_river_network(const RiverRouting& routing, const std::map<int, const SotaMesh*>& tiles,
                                float tile_diameter = 0.0f);

void update_river_mesh(Node3D& parent, MeshInstance3D*& instance, const Vector3Array& vertices);

}  // namespace sota
