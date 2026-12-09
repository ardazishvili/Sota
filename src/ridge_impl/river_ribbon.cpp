#include "ridge_impl/river_ribbon.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <vector>

#include "algo/constants.h"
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
  std::size_t runoff;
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
  auto minimum = *corners.begin();
  auto maximum = minimum;
  for (const auto& corner : corners) {
    center += corner;
    minimum.x = std::min(minimum.x, corner.x);
    minimum.z = std::min(minimum.z, corner.z);
    maximum.x = std::max(maximum.x, corner.x);
    maximum.z = std::max(maximum.z, corner.z);
  }
  center /= corners.size();

  for (int i = 0; i + 2 < terrain.size(); i += 3) {
    const Vector3 a = terrain[i];
    const Vector3 b = terrain[i + 1];
    const Vector3 c = terrain[i + 2];
    if (!radial && (std::min({a.x, b.x, c.x}) > maximum.x || std::max({a.x, b.x, c.x}) < minimum.x ||
                    std::min({a.z, b.z, c.z}) > maximum.z || std::max({a.z, b.z, c.z}) < minimum.z)) {
      continue;
    }
    std::vector<Vector3> polygon{a, b, c};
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

constexpr int bend_samples = 8;
constexpr int junction_samples = 4;
const Vector3 plane_up(0, 1, 0);

struct RiverCurve {
  Vector3 start;
  Vector3 first_control;
  Vector3 last_control;
  Vector3 end;

  Vector3 point(real_t t) const {
    const auto first = start.lerp(first_control, t);
    const auto middle = first_control.lerp(last_control, t);
    const auto last = last_control.lerp(end, t);
    return first.lerp(middle, t).lerp(middle.lerp(last, t), t);
  }

  Vector3 tangent(real_t t) const {
    return (first_control - start)
        .lerp(last_control - first_control, t)
        .lerp((last_control - first_control).lerp(end - last_control, t), t)
        .normalized();
  }
};

Vector3 midpoint(const Edge& edge) {
  return (edge.a + edge.b) * 0.5;
}

void append_flat_curve(Vector3Array& surface, const Vector3Array& terrain, const RiverCurve& curve,
                       const Edge& incoming, const Edge& outgoing, float lift, int samples) {
  const auto first_width = incoming.a.distance_to(incoming.b) * 0.5;
  const auto last_width = outgoing.a.distance_to(outgoing.b) * 0.5;
  auto previous = incoming;
  for (int i = 1; i < samples; ++i) {
    const auto t = static_cast<real_t>(i) / samples;
    const auto center = curve.point(t);
    const auto offset = curve.tangent(t).cross(plane_up) * std::lerp(first_width, last_width, t);
    const Edge next{center - offset, center + offset};
    append_region(surface, terrain, {previous.a, next.a, next.b, previous.b}, plane_up, lift, false);
    previous = next;
  }
  append_region(surface, terrain, {previous.a, outgoing.a, outgoing.b, previous.b}, plane_up, lift, false);
}

void append_flat_bow(Vector3Array& surface, const Vector3Array& terrain, const Edge& entry, const Edge& exit,
                     int tile_id, float bend_scale, float lift) {
  const auto start = midpoint(entry);
  const auto end = midpoint(exit);
  const auto direction = (end - start).normalized();
  const auto across = direction.cross(plane_up);
  const auto distance = start.distance_to(end);

  // Vary the side and depth of the bend without moving either crossing.
  const std::uint32_t pattern = static_cast<std::uint32_t>(tile_id) * 0x9E3779B9u;
  const auto variation = static_cast<real_t>((pattern >> 24) & 127u) / 127;
  const auto sign = (pattern >> 31) != 0 ? 1 : -1;
  const auto center = start.lerp(end, 0.5) + across * (distance * bend_scale * (0.10 + variation * 0.08) * sign);
  const auto half_width = (entry.a.distance_to(entry.b) + exit.a.distance_to(exit.b)) * 0.25;
  const Edge middle{center - across * half_width, center + across * half_width};

  // Both spans have the same tangent at the middle and at their tile crossings.
  const auto handle = direction * (distance / 6.0);
  append_flat_curve(surface, terrain, {start, start + handle, center - handle, center}, entry, middle,
                    lift, bend_samples / 2);
  append_flat_curve(surface, terrain, {center, center + handle, end - handle, end}, middle, exit,
                    lift, bend_samples / 2);
}

void append_flat_land_tile(Vector3Array& surface, const Vector3Array& terrain, const Vector3& center,
                           const std::vector<RiverPort>& ports, int tile_id, float lift) {
  const RiverPort* outlet = nullptr;
  const RiverPort* main_inlet = nullptr;
  float hub_radius = 0.0f;
  for (const auto& port : ports) {
    if (port.upstream) {
      outlet = &port;
    } else if (!main_inlet || port.runoff > main_inlet->runoff) {
      main_inlet = &port;
    }
    hub_radius = std::max(hub_radius, 2.8f * port.half_width);
  }

  if (ports.size() == 1) {
    const auto& port = ports.front();
    const auto left = center - port.across * port.half_width;
    const auto right = center + port.across * port.half_width;
    append_flat_bow(surface, terrain, {left, right}, port.banks, tile_id, 0.6f, lift);
    auto previous = left;
    for (int i = 1; i <= bend_samples; ++i) {
      const auto angle = PI * i / bend_samples;
      const auto next = i == bend_samples ? right : center + port.half_width *
          (-std::cos(angle) * port.across - std::sin(angle) * port.outward);
      append_region(surface, terrain, {center, previous, next}, plane_up, lift, false);
      previous = next;
    }
    return;
  }

  if (ports.size() == 2 && outlet && main_inlet) {
    const Edge entry{main_inlet->banks.b, main_inlet->banks.a};
    const auto start = midpoint(entry);
    const auto end = midpoint(outlet->banks);
    if (main_inlet->outward.dot(outlet->outward) < -0.999f) {
      append_flat_bow(surface, terrain, entry, outlet->banks, tile_id, 1.0f, lift);
    } else {
      // The control points give a curve that enters and leaves perpendicular to
      // the edges, including when the route takes a sharp turn across adjacent sides.
      append_flat_curve(surface, terrain,
                        {start, start.lerp(center, 2.0 / 3.0), end.lerp(center, 2.0 / 3.0), end},
                        entry, outlet->banks, lift, bend_samples);
    }
    return;
  }

  struct HubArm {
    Edge banks;
    Vector3 outward;
  };
  std::vector<HubArm> hub;
  hub.reserve(ports.size());
  for (const auto& port : ports) {
    const auto* join = port.upstream ? main_inlet : outlet;
    auto direction = port.outward;
    if (join) {
      const auto angle = std::atan2(plane_up.dot(direction.cross(join->outward)), direction.dot(join->outward));
      if (std::abs(angle) < PI - 0.0001) {
        // Keep each arm inside its sector so neighboring ribbons meet only at the hub.
        const real_t limit = (&port == main_inlet || port.upstream) ? 0.08 : 0.13;
        direction = direction.rotated(plane_up, std::clamp(angle * real_t(0.25), -limit, limit));
      }
    }
    const auto start = center + direction * hub_radius;
    const auto end = midpoint(port.banks);
    const auto offset = direction.cross(plane_up) * port.half_width;
    const Edge inner_banks{start - offset, start + offset};
    const auto handle = start.distance_to(end) / 3.0;
    append_flat_curve(surface, terrain, {start, start + direction * handle, end - port.outward * handle, end},
                      inner_banks, port.banks, lift, junction_samples);
    hub.push_back({inner_banks, direction});
  }

  for (std::size_t i = 0; i < hub.size(); ++i) {
    const auto& arm = hub[i];
    const auto& next = hub[(i + 1) % hub.size()];
    append_region(surface, terrain, {center, arm.banks.a, arm.banks.b}, plane_up, lift, false);
    const auto start = arm.banks.b;
    const auto end = next.banks.a;
    if ((start - center).cross(end - center).dot(plane_up) >= 0.0) {
      continue;
    }
    // Round the inner bank between branches, with the bank tangent continuing
    // from each arm. These triangles fill the junction without overlapping arms.
    const auto handle = std::min(start.distance_to(end) * 0.35, hub_radius * 0.5);
    const RiverCurve bank{start, start - arm.outward * handle, end - next.outward * handle, end};
    auto previous = start;
    for (int sample = 1; sample <= junction_samples; ++sample) {
      const auto point = bank.point(static_cast<real_t>(sample) / junction_samples);
      append_region(surface, terrain, {center, previous, point}, plane_up, lift, false);
      previous = point;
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
                                half_width, diameter, flow.runoff, tile_id == id});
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
    if (!radial && !water) {
      append_flat_land_tile(surface, terrain, center, tile_ports, id, lift);
      continue;
    }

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
