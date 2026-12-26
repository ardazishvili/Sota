#pragma once

#include "ridge_impl/terrain_sites.h"
#include "tal/node.h"

namespace sota {

void setup_mountain_settlement(Node3D* settlement, const Ref<Curve3D>& channel, const Dictionary& cover,
                               const Ref<TerrainSites>& sites);

}  // namespace sota
