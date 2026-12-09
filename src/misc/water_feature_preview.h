#pragma once

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/variant/dictionary.hpp"
#else
#include "core/variant/dictionary.h"
#endif

#include "misc/river_routing.h"
#include "misc/water_features.h"

namespace sota {

#ifdef SOTA_GDEXTENSION
using godot::Dictionary;
#endif

// Tile indices refer to the order returned by get_biome_preview_tiles().
Dictionary make_water_feature_preview(const WaterFeatures& features, const RiverRouting& routing,
                                      const std::vector<int>& tile_ids);

}  // namespace sota
