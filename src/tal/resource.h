#pragma once

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/classes/resource.hpp"

using Resource = godot::Resource;
#else

#include "core/io/resource.h"

#endif
