#pragma once

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/classes/random_number_generator.hpp"

using godot::RandomNumberGenerator;
#else
#include "core/math/random_number_generator.h"
#endif
