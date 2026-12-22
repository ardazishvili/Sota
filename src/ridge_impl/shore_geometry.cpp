#include "ridge_impl/shore_geometry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <map>
#include <utility>
#include <vector>

#include "primitives/hexagon.h"
#include "tal/vector2.h"
#include "tal/vector3.h"

namespace sota {
namespace {

Vector3 native_point(const geometry::Point& point) {
  return Vector3(point.x, point.y, point.z);
}

geometry::Point typed_point(const Vector3& point) {
  return {point.x, point.y, point.z};
}

Vector2 point_2d(const Vector3& point) {
  return Vector2(point.x, point.z);
}

Vector3 center_of(const std::vector<Vector3>& corners) {
  Vector3 center;
  for (const auto& corner : corners) {
    center += corner;
  }
  return center / static_cast<real_t>(corners.size());
}

bool on_shore_edge(const Vector3& vertex, const std::array<Vector2, 2>& edge, float diameter) {
  const auto point = point_2d(vertex);
  const auto direction = edge[1] - edge[0];
  const auto length_squared = direction.length_squared();
  auto closest = edge[0];
  if (length_squared >= 1e-20f) {
    const auto along = direction.dot(point - edge[0]) / length_squared;
    if (along >= 1.0f) {
      closest = edge[1];
    } else if (along > 0.0f) {
      closest += direction * along;
    }
  }
  return point.distance_to(closest) <= diameter * 0.00005;
}

void append_bank_quad(TerrainTriangleMesh& output, Vector3 first, Vector3 second, real_t level,
                      bool two_sided = true) {
  if ((first.y - level) * (second.y - level) < 0.0) {
    auto crossing = first.lerp(second, (level - first.y) / (second.y - first.y));
    crossing.y = level;
    append_bank_quad(output, first, crossing, level, two_sided);
    append_bank_quad(output, crossing, second, level, two_sided);
    return;
  }
  const Vector3 lower_first(first.x, level, first.z);
  const Vector3 lower_second(second.x, level, second.z);
  for (const auto& triangle : {std::array{first, second, lower_second},
                               std::array{first, lower_second, lower_first}}) {
    if ((triangle[1] - triangle[0]).cross(triangle[2] - triangle[0]).length_squared() > 0.000000000001) {
      const TerrainTriangle typed{typed_point(triangle[0]), typed_point(triangle[1]), typed_point(triangle[2])};
      output.push_back(typed);
      if (two_sided) {
        output.push_back({typed[2], typed[1], typed[0]});
      }
    }
  }
}

}  // namespace

bool prepare_shore_geometry(const TerrainState& inputs, const TerrainTriangleMesh& river,
                            float diameter, WaterSurfaceGeometry& output) {
  if (!inputs.base_geometry || !inputs.final_geometry || !inputs.water_levels ||
      !inputs.final_water_classification || !std::isfinite(diameter) || diameter <= 0.0f) {
    return false;
  }

  TerrainGeometry banks;
  TerrainTriangleMesh mouths;
  for (const auto& shoreline : inputs.final_water_classification->shorelines) {
    const auto land = inputs.base_geometry->find(shoreline.land_tile);
    const auto water = inputs.base_geometry->find(shoreline.water_tile);
    const auto final = inputs.final_geometry->find(shoreline.land_tile);
    const auto level = inputs.water_levels->find(shoreline.water_tile);
    if (land == inputs.base_geometry->end() || water == inputs.base_geometry->end() ||
        final == inputs.final_geometry->end() || level == inputs.water_levels->end() ||
        !std::isfinite(level->second)) {
      return false;
    }

    // These are the same full hexagon corners used by get_biome_preview_tiles,
    // even where the native terrain mesh triangles have been clipped.
    const auto land_corners = make_hexagon_at_position(native_point(land->second.center), diameter).points();
    const auto water_corners = make_hexagon_at_position(native_point(water->second.center), diameter).points();
    const Vector3 drop_offset = (center_of(water_corners) - center_of(land_corners))
        .slide(Vector3(0, 1, 0)).normalized() * diameter * 0.002;
    std::vector<Vector2> shared;
    for (const auto& first : land_corners) {
      for (const auto& second : water_corners) {
        if (first.is_equal_approx(second)) {
          shared.push_back(point_2d(first));
          break;
        }
      }
    }
    if (shared.size() != 2) {
      continue;
    }

    const std::array<Vector2, 2> edge{shared[0], shared[1]};
    const auto direction = edge[1] - edge[0];
    const auto edge_length_squared = direction.length_squared();
    if (edge_length_squared <= 0.0f) {
      continue;
    }
    std::map<int, Vector3> samples;
    for (const auto& triangle : final->second) {
      for (const auto& point : triangle) {
        const auto vertex = native_point(point);
        const auto position = point_2d(vertex);
        const double along = (position - edge[0]).dot(direction) / edge_length_squared;
        if (along >= -0.00001 && along <= 1.00001 &&
            position.distance_to(edge[0] + direction * along) <= diameter * 0.00001) {
          samples[static_cast<int>(std::round(std::clamp(along, 0.0, 1.0) * 100000))] = vertex;
        }
      }
    }
    auto& bank = banks[shoreline.land_tile];
    if (!samples.empty()) {
      auto previous = samples.begin();
      for (auto current = std::next(previous); current != samples.end(); ++previous, ++current) {
        append_bank_quad(bank, previous->second, current->second, level->second);
      }
    }

    for (const auto& triangle : river) {
      for (std::size_t corner = 0; corner < triangle.size(); ++corner) {
        const auto first = native_point(triangle[corner]);
        const auto second = native_point(triangle[(corner + 1) % triangle.size()]);
        if (on_shore_edge(first, edge, diameter) && on_shore_edge(second, edge, diameter)) {
          append_bank_quad(mouths, first + drop_offset, second + drop_offset, level->second, false);
        }
      }
    }
  }
  std::erase_if(banks, [](const auto& item) { return item.second.empty(); });
  output.shore_banks = std::move(banks);
  output.river_mouths = std::move(mouths);
  return true;
}

}  // namespace sota
