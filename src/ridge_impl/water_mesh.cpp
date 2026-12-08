#include "water_mesh.h"

#include <algorithm>
#include <limits>
#include <utility>
#include <vector>

#include "core/utils.h"
#include "misc/tile.h"
#include "tal/vector2.h"

namespace sota {
namespace {

constexpr float bottom_y_offset = 0.5f;

float distance_squared_to_segment(Vector2 point, Vector2 start, Vector2 end) {
  const Vector2 edge = end - start;
  const auto fraction = std::clamp((point - start).dot(edge) / edge.length_squared(), real_t(0), real_t(1));
  return point.distance_squared_to(start + edge * fraction);
}

}  // namespace

void WaterMesh::calculate_final_heights(DiscreteVertexToDistance& distance_map, float diameter, int divisions) {
  calculate_ridge_based_heights(cosrp, bottom_y_offset, distance_map, divisions);
  if (_mesh->get_orientation() == Orientation::Plane) {
    submerge_interior_edges(diameter);
  }
}

void WaterMesh::submerge_interior_edges(float diameter) {
  const auto neighbours = tile()->neighbours();
  if (neighbours.empty() || diameter <= 0.0f) {
    return;
  }

  std::vector<std::pair<Vector2, Vector2>> shoreline;
  auto append_shoreline = [&shoreline](const WaterMesh& mesh) {
    const auto corners = mesh.inner_mesh()->base().points();
    const auto interior_edges = mesh.get_exclude_border_set();
    for (int i = 0; i < static_cast<int>(corners.size()); ++i) {
      if (!interior_edges.contains(i)) {
        const auto& start = corners[i];
        const auto& end = corners[(i + 1) % corners.size()];
        shoreline.emplace_back(Vector2(start.x, start.z), Vector2(end.x, end.z));
      }
    }
  };

  append_shoreline(*this);
  // A shoreline corner can constrain a shared edge even when it lies on the neighboring tile.
  for (const auto* neighbour : neighbours) {
    append_shoreline(*static_cast<const WaterMesh*>(neighbour));
  }

  // Blend over a narrow strip at the shoreline and keep deeper parts of the basin.
  const float shore_width = diameter / 16.0f;
  const float shore_tolerance = diameter * 0.00001f;
  const auto submerged_height = _mesh->base().center().y - diameter * 0.01f;
  auto vertices = _mesh->get_vertices();
  for (auto& vertex : vertices) {
    if (vertex.y <= submerged_height) {
      continue;
    }

    auto distance_squared = std::numeric_limits<real_t>::infinity();
    const Vector2 point(vertex.x, vertex.z);
    for (const auto& [start, end] : shoreline) {
      distance_squared = std::min(distance_squared, distance_squared_to_segment(point, start, end));
    }
    const auto weight = std::clamp((std::sqrt(distance_squared) - shore_tolerance) / shore_width, real_t(0), real_t(1));
    const auto blend = weight * weight * (3 - 2 * weight);
    vertex.y = std::lerp(vertex.y, submerged_height, blend);
  }
  _mesh->set_vertices(vertices);
}

}  // namespace sota
