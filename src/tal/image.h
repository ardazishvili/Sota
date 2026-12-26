#pragma once

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/classes/image.hpp"
#include "godot_cpp/classes/image_texture.hpp"

using godot::ImageTexture;

using godot::Image;
#else
#include "core/io/image.h"
#include "scene/resources/image_texture.h"
#endif
