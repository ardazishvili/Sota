#pragma once

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/variant/basis.hpp"

using godot::Basis;
#else
#include "core/math/basis.h"
#endif
