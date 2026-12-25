#pragma once

#include "tal/node.h"
#include "tal/reference.h"
#include "tal/wrapped.h"
#include "terrain/terrain_snapshot_summary.h"

namespace sota {

// Headless workers own the terrain node and supply the resolved case limits.
class TerrainValidationBridge : public RefCounted {
  GDCLASS(TerrainValidationBridge, RefCounted)

 public:
  void track_passes(Node* terrain);
  Dictionary snapshot(Node* terrain) const;
  Dictionary run(Node* terrain, int maximum_stage, const Dictionary& limits);

 protected:
  static void _bind_methods();
};

}  // namespace sota
