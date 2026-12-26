#pragma once

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/variant/vector4.hpp"

using godot::Vector4;
#else
#include "core/math/vector4.h"
#endif
