#pragma once

#include "tal/arrays.h"
#include "tal/node.h"

namespace sota {

void update_mountain_vegetation(Node3D* grid, float diameter, const Dictionary& groups, const Dictionary& models);

}  // namespace sota
