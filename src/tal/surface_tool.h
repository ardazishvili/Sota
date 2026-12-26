#pragma once

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/classes/array_mesh.hpp"
#include "godot_cpp/classes/surface_tool.hpp"

using godot::ArrayMesh;
using godot::SurfaceTool;
#else
#include "scene/resources/mesh.h"
#include "scene/resources/surface_tool.h"
#endif
