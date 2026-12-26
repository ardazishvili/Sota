#pragma once

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/core/defs.hpp"
#include "godot_cpp/templates/sort_array.hpp"

using godot::SortArray;
#else
#include "core/templates/sort_array.h"
#endif
