#include "water_mesh.h"

#include <algorithm>
#include <limits>
#include <utility>
#include <vector>

#include "core/utils.h"
#include "misc/tile.h"
#include "primitives/edge.h"

namespace sota {
namespace {

constexpr float bottom_y_offset = 0.5f;

real_t distance_squared_to_shore(Vector3 point, const Edge& shore, bool radial) {
  if (radial) {
    const auto normal = shore.a.cross(shore.b).normalized();
    const auto projected = point.slide(normal).normalized();
    if (shore.a.cross(projected).dot(normal) >= 0.0 && projected.cross(shore.b).dot(normal) >= 0.0) {
      return point.distance_squared_to(projected);
    }
    return std::min(point.distance_squared_to(shore.a), point.distance_squared_to(shore.b));
  }

  const auto edge = shore.b - shore.a;
  const auto fraction = std::clamp((point - shore.a).dot(edge) / edge.length_squared(), real_t(0), real_t(1));
  return point.distance_squared_to(shore.a + edge * fraction);
}

}  // namespace

void WaterMesh::calculate_final_heights(DiscreteVertexToDistance& distance_map, float diameter, int divisions) {
  calculate_ridge_based_heights(cosrp, bottom_y_offset, distance_map, divisions);
  if (_mesh->get_orientation() == Orientation::Plane) {
    submerge_interior_edges(diameter, _mesh->base().center().y - diameter * 0.01f);
  }
}

void WaterMesh::submerge_interior_edges(float diameter, float submerged_height) {
  const auto neighbours = tile()->neighbours();
  if (neighbours.empty() || diameter <= 0.0f) {
    return;
  }

  const bool radial = _mesh->get_orientation() == Orientation::Polyhedron;
  const auto project = [radial](Vector3 point) {
    return radial ? point.normalized() : Vector3(point.x, 0, point.z);
  };
  std::vector<Edge> shoreline;
  auto append_shoreline = [&shoreline, &project](const WaterMesh& mesh) {
    const auto corners = mesh.inner_mesh()->base().points();
    const auto interior_edges = mesh.get_exclude_border_set();
    for (int i = 0; i < static_cast<int>(corners.size()); ++i) {
      if (!interior_edges.contains(i)) {
        const auto& start = corners[i];
        const auto& end = corners[(i + 1) % corners.size()];
        shoreline.push_back({project(start), project(end)});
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
  auto vertices = _mesh->get_vertices();
  for (auto& vertex : vertices) {
    const auto height = radial ? vertex.length() : vertex.y;
    if (height <= submerged_height) {
      continue;
    }

    auto distance_squared = std::numeric_limits<real_t>::infinity();
    const auto point = project(vertex);
    for (const auto& edge : shoreline) {
      distance_squared = std::min(distance_squared, distance_squared_to_shore(point, edge, radial));
    }
    const auto weight = std::clamp((std::sqrt(distance_squared) - shore_tolerance) / shore_width, real_t(0), real_t(1));
    const auto blend = weight * weight * (3 - 2 * weight);
    const auto blended_height = std::lerp(height, static_cast<real_t>(submerged_height), blend);
    if (radial) {
      vertex = point * blended_height;
    } else {
      vertex.y = blended_height;
    }
  }
  _mesh->set_vertices(vertices);
}

}  // namespace sota
