#include "ridge_impl/river_ribbon.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <vector>

#include "core/mesh.h"
#include "tal/color.h"
#include "tal/godot_core.h"
#include "tal/material.h"
#include "tal/reference.h"

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/classes/array_mesh.hpp"
#include "godot_cpp/classes/standard_material3d.hpp"
using godot::ArrayMesh;
using godot::BaseMaterial3D;
using godot::Mesh;
using godot::StandardMaterial3D;
#else
#include "scene/resources/mesh.h"
#endif

namespace sota {
namespace {

struct RiverPort {
  Edge banks;
  std::size_t crossing;
  Vector3 outward;
  Vector3 across;
  float half_width;
  float diameter;
  bool upstream;
};

struct RiverCrossing {
  Vector3 normal;
  Vector3 radial;
  Vector3 across;
  std::vector<Vector3> upstream;
  std::vector<Vector3> downstream;
};

std::optional<Edge> shared_edge(const SotaMesh& upstream, const SotaMesh& downstream) {
  const auto from = upstream.base().points();
  const auto to = downstream.base().points();
  for (std::size_t i = 0; i < from.size(); ++i) {
    const auto& a = from[i];
    const auto& b = from[(i + 1) % from.size()];
    for (std::size_t j = 0; j < to.size(); ++j) {
      const auto& c = to[j];
      const auto& d = to[(j + 1) % to.size()];
      if ((a.is_equal_approx(c) && b.is_equal_approx(d)) || (a.is_equal_approx(d) && b.is_equal_approx(c))) {
        return Edge{a, b};
      }
    }
  }
  return std::nullopt;
}

void clip_to_plane(std::vector<Vector3>& polygon, const Vector3& normal, const Vector3& origin) {
  std::vector<Vector3> clipped;
  auto previous = polygon.back();
  auto previous_distance = normal.dot(previous - origin);
  for (const auto& current : polygon) {
    const auto distance = normal.dot(current - origin);
    if ((distance <= 0.0) != (previous_distance <= 0.0)) {
      clipped.push_back(previous.lerp(current, previous_distance / (previous_distance - distance)));
    }
    if (distance <= 0.0) {
      clipped.push_back(current);
    }
    previous = current;
    previous_distance = distance;
  }
  polygon.swap(clipped);
}

// On a polyhedron the clip planes pass through the globe center. In either
// projection the output vertices remain on the original terrain triangles.
void append_region(Vector3Array& surface, const Vector3Array& terrain, std::initializer_list<Vector3> corners,
                   const Vector3& up, float lift, bool radial, RiverCrossing* crossing = nullptr,
                   bool upstream = false) {
  auto center = Vector3();
  for (const auto& corner : corners) {
    center += corner;
  }
  center /= corners.size();

  for (int i = 0; i + 2 < terrain.size(); i += 3) {
    std::vector<Vector3> polygon{terrain[i], terrain[i + 1], terrain[i + 2]};
    const auto triangle_normal = (polygon[1] - polygon[0]).cross(polygon[2] - polygon[0]);
    const auto projected_area = triangle_normal.dot(radial ? polygon[0] : up);
    if (std::abs(projected_area) <= triangle_normal.length() * 0.00001) {
      continue;
    }

    auto from = *(corners.end() - 1);
    for (const auto& to : corners) {
      const auto origin = radial ? Vector3() : from;
      auto normal = radial ? from.cross(to) : (to - from).cross(up);
      if (normal.dot(center - origin) > 0) {
        normal = -normal;
      }
      clip_to_plane(polygon, normal, origin);
      if (polygon.size() < 3) {
        break;
      }
      from = to;
    }
    if (polygon.size() < 3) {
      continue;
    }
    for (auto& vertex : polygon) {
      vertex += (radial ? vertex.normalized() : up) * lift;
      if (crossing && std::abs(crossing->normal.dot(vertex)) < 0.00001) {
        (upstream ? crossing->upstream : crossing->downstream).push_back(vertex);
      }
    }
    for (std::size_t j = 1; j + 1 < polygon.size(); ++j) {
      if ((polygon[j] - polygon[0]).cross(polygon[j + 1] - polygon[0]).length_squared() > 0) {
        surface.push_back(polygon[0]);
        surface.push_back(polygon[j]);
        surface.push_back(polygon[j + 1]);
      }
    }
  }
}

void join_crossing(Vector3Array& surface, RiverCrossing& crossing) {
  if (crossing.upstream.size() < 2 || crossing.downstream.size() < 2) {
    return;
  }
  const auto coordinate = [&crossing](const Vector3& point) {
    return crossing.across.dot(point) / crossing.radial.dot(point);
  };
  const auto by_coordinate = [&coordinate](const Vector3& a, const Vector3& b) {
    return coordinate(a) < coordinate(b);
  };
  std::sort(crossing.upstream.begin(), crossing.upstream.end(), by_coordinate);
  std::sort(crossing.downstream.begin(), crossing.downstream.end(), by_coordinate);
  auto samples = crossing.upstream;
  samples.insert(samples.end(), crossing.downstream.begin(), crossing.downstream.end());
  std::sort(samples.begin(), samples.end(), by_coordinate);

  const auto sample_side = [&coordinate, &crossing](const std::vector<Vector3>& side, real_t position) {
    const auto next = std::lower_bound(side.begin(), side.end(), position,
                                       [&coordinate](const Vector3& point, real_t pos) {
                                         return coordinate(point) < pos;
                                       });
    if (next == side.begin()) {
      return side.front();
    }
    if (next == side.end()) {
      return side.back();
    }
    const auto plane = crossing.across - crossing.radial * position;
    const auto previous = *(next - 1);
    const auto delta = *next - previous;
    const auto fraction = -plane.dot(previous) / plane.dot(delta);
    return previous + delta * fraction;
  };

  auto position = coordinate(samples.front());
  auto a = sample_side(crossing.upstream, position);
  auto b = sample_side(crossing.downstream, position);
  for (const auto& point : samples) {
    const auto next = coordinate(point);
    if (next - position < 0.000001) {
      continue;
    }
    const auto c = sample_side(crossing.upstream, next);
    const auto d = sample_side(crossing.downstream, next);
    // A height difference at a prism or biome edge becomes a short drop.
    if (!a.is_equal_approx(b) || !c.is_equal_approx(d)) {
      for (const auto& vertex : {a, b, d, a, d, c}) {
        surface.push_back(vertex);
      }
    }
    position = next;
    a = c;
    b = d;
  }
}

}  // namespace

Vector3Array make_river_network(const RiverRouting& routing, const std::map<int, const SotaMesh*>& tiles,
                                float tile_diameter) {
  Vector3Array surface;
  const bool radial = tile_diameter == 0.0f;
  std::vector<RiverCrossing> crossings;
  std::map<int, std::vector<RiverPort>> ports;
  for (const auto& [id, flow] : routing) {
    if (!flow.river || !flow.downstream) {
      continue;
    }
    const auto upstream = tiles.find(id);
    const auto downstream = tiles.find(*flow.downstream);
    if (upstream == tiles.end() || downstream == tiles.end()) {
      continue;
    }
    const auto edge = shared_edge(*upstream->second, *downstream->second);
    if (!edge) {
      continue;
    }

    const auto across = (edge->b - edge->a).normalized();
    const float diameter = radial ? edge->a.distance_to(edge->b) * 2.0 : tile_diameter;
    const float width_ratio = std::clamp(0.08f * std::sqrt(static_cast<float>(flow.runoff) / 8.0f), 0.08f, 0.20f);
    const float half_width = width_ratio * diameter * 0.5f;
    const auto middle = (edge->a + edge->b) * 0.5;
    const auto crossing_index = crossings.size();
    if (radial) {
      crossings.push_back({edge->a.cross(edge->b).normalized(), middle.normalized(), across, {}, {}});
    }
    for (const int tile_id : {id, *flow.downstream}) {
      const auto center = tiles.at(tile_id)->base().center();
      const auto up = radial ? center.normalized() : Vector3(0, 1, 0);
      const auto outward = (middle - center).slide(up).normalized();
      const auto side = outward.cross(up);
      const auto bank_offset = across * (side.dot(across) < 0.0 ? -half_width : half_width);
      ports[tile_id].push_back({Edge{middle - bank_offset, middle + bank_offset}, crossing_index, outward, side,
                                half_width, diameter, tile_id == id});
    }
  }

  for (auto& [id, tile_ports] : ports) {
    const auto* tile = tiles.at(id);
    const auto center = tile->base().center();
    const auto up = radial ? center.normalized() : Vector3(0, 1, 0);
    const auto terrain = tile->get_vertices();
    const bool water = routing.find(id) == routing.end();
    float hub_radius = 0.0f;
    float diameter = tile_ports.front().diameter;
    for (const auto& port : tile_ports) {
      hub_radius = std::max(hub_radius, 2.0f * port.half_width);
      diameter = std::min(diameter, port.diameter);
    }
    if (water || tile_ports.size() == 1) {
      hub_radius = 0.0f;
    }

    const auto axis = tile_ports.front().outward;
    const auto tangent = axis.cross(up);
    const auto angle = [&axis, &tangent](const RiverPort& port) {
      return std::atan2(port.outward.dot(tangent), port.outward.dot(axis));
    };
    std::sort(tile_ports.begin(), tile_ports.end(), [&angle](const RiverPort& a, const RiverPort& b) {
      return angle(a) < angle(b);
    });

    const float lift = diameter * 0.015f;
    std::vector<Edge> hub_edges;
    for (const auto& port : tile_ports) {
      const auto crossing = (port.banks.a + port.banks.b) * 0.5;
      const auto inner_center = water ? crossing - port.outward * port.diameter * 0.18f
                                      : center + port.outward * hub_radius;
      const auto inner_width = port.across * port.half_width;
      const Edge inner_banks{inner_center - inner_width, inner_center + inner_width};
      auto* seam = radial ? &crossings[port.crossing] : nullptr;
      append_region(surface, terrain, {inner_banks.a, port.banks.a, port.banks.b, inner_banks.b},
                    up, lift, radial, seam, port.upstream);
      if (hub_radius > 0.0f) {
        hub_edges.push_back(inner_banks);
      }
    }
    for (std::size_t i = 0; i < hub_edges.size(); ++i) {
      const auto& edge = hub_edges[i];
      const auto& next = hub_edges[(i + 1) % hub_edges.size()];
      append_region(surface, terrain, {center, edge.a, edge.b}, up, lift, radial);
      if ((edge.b - center).cross(next.a - center).dot(up) < 0.0) {
        append_region(surface, terrain, {center, edge.b, next.a}, up, lift, radial);
      }
    }
  }

  for (auto& crossing : crossings) {
    join_crossing(surface, crossing);
  }
  return surface;
}

void update_river_mesh(Node3D& parent, MeshInstance3D*& instance, const Vector3Array& vertices) {
  if (vertices.is_empty()) {
    if (instance) {
      instance->set_mesh({});
    }
    return;
  }
  if (!instance) {
    instance = memnew(MeshInstance3D);
    instance->set_name("RiverNetwork");
    parent.add_child(instance, false, Node::INTERNAL_MODE_BACK);

    Ref<StandardMaterial3D> material;
    material.instantiate();
    material->set_albedo(Color(0.10f, 0.62f, 0.80f));
    material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
    material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
    instance->set_material_override(material);
    instance->set_cast_shadows_setting(MeshInstance3D::SHADOW_CASTING_SETTING_OFF);
  }

  Array arrays;
  arrays.resize(Mesh::ARRAY_MAX);
  arrays[Mesh::ARRAY_VERTEX] = vertices;
  Ref<ArrayMesh> mesh;
  mesh.instantiate();
  mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
  instance->set_mesh(mesh);
}

}  // namespace sota
