#include <algorithm>
#include <cmath>
#include <utility>

#include "ridge_impl/ridge_hex_grid.h"
#include "core/mesh.h"
#include "terrain/terrain_snapshot_summary.h"
#include "terrain/terrain_snapshot_conversion.h"

namespace sota {
bool RidgeHexGrid::capture_final_geometry(TerrainState& outputs) const {
  TerrainGeometry geometry;
  for (const auto& row : _tiles_layout) {
    for (const auto* tile : row) {
      const auto mesh = tile->mesh();
      auto triangles = snapshot_triangles(mesh->inner_mesh()->get_vertices());
      if (!triangles || !geometry.emplace(mesh->get_id(), std::move(*triangles)).second) {
        return false;
      }
    }
  }
  outputs.final_geometry = std::move(geometry);
  return true;
}

Dictionary RidgeHexGrid::get_terrain_snapshot_summary() const {
  if (_snapshot_availability.available_through(STAGE_BASE_TERRAIN) && !_executor.running()) {
    return make_terrain_snapshot_summary(_executor.state());
  }
  return make_terrain_snapshot_summary({});
}

}  // namespace sota
