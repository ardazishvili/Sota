#pragma once

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/classes/curve2d.hpp"

using godot::Curve2D;
#else
#include "scene/resources/curve.h"
#endif
