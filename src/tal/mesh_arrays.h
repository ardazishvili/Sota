#pragma once

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/classes/mesh.hpp"

using godot::Mesh;
#else
#include "scene/resources/mesh.h"
#endif
