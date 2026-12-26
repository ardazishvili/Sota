#pragma once

#include "tal/arrays.h"

namespace sota {

// Resolve authored tile indices into the normalized summit positions used by MountainSurface.
Array mountain_ranges(const Array& meshes, float diameter, int shape, int connection, const Dictionary& layout);

}  // namespace sota
