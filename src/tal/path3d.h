#pragma once

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/classes/curve.hpp"
#include "godot_cpp/classes/curve3d.hpp"
#include "godot_cpp/classes/path3d.hpp"
#include "godot_cpp/variant/node_path.hpp"

using godot::Curve;
using godot::Curve3D;
using godot::NodePath;
using godot::Path3D;
#else
#include "core/string/node_path.h"
#include "scene/3d/path_3d.h"
#include "scene/resources/curve.h"
#endif
