#pragma once

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/variant/transform3d.hpp"

using godot::Transform3D;
#else
#include "core/math/transform_3d.h"
#endif
