#pragma once

#include "tal/arrays.h"
#include "tal/godot_string.h"

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/variant/dictionary.hpp"
#else
#include "core/variant/dictionary.h"
#endif
#include "terrain/terrain_state.h"
#include "terrain/terrain_executor.h"

namespace sota {
#ifdef SOTA_GDEXTENSION
using godot::Dictionary;
#endif
Dictionary make_terrain_snapshot_summary(const TerrainState& state);
Array make_terrain_execution_trace(const TerrainExecutor& executor, TerrainExecutionProfileId profile);
}  // namespace sota
