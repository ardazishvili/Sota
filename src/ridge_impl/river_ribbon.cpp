#include "ridge_impl/river_ribbon.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <set>
#include <vector>

#include "algo/constants.h"
#include "core/mesh.h"
#include "core/utils.h"
#include "ridge_impl/hex_river_paths.h"
#include "ridge_impl/river_mesh.h"
#include "tal/godot_core.h"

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
  TerrainRiverSegment segment;
};

geometry::Point diagnostic_point(const Vector3& point) {
  return {point.x, point.y, point.z};
}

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
                   const Vector3& up, float lift, bool radial) {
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

void append_curve(Vector3Array& surface, const Vector3Array& terrain, const RiverCurve& curve,
                       const Edge& incoming, const Edge& outgoing, const Vector3& up, float lift, bool radial, int samples) {
  const auto first_width = incoming.a.distance_to(incoming.b) * 0.5;
  const auto last_width = outgoing.a.distance_to(outgoing.b) * 0.5;
  auto previous = incoming;
  for (int i = 1; i < samples; ++i) {
    const auto t = static_cast<real_t>(i) / samples;
    const auto center = curve.point(t);
    const auto offset = curve.tangent(t).cross(up) * std::lerp(first_width, last_width, t);
    const Edge next{center - offset, center + offset};
    append_region(surface, terrain, {previous.a, next.a, next.b, previous.b}, up, lift, radial);
    previous = next;
  }
  append_region(surface, terrain, {previous.a, outgoing.a, outgoing.b, previous.b}, up, lift, radial);
}

void append_bow(Vector3Array& surface, const Vector3Array& terrain, const Edge& entry, const Edge& exit,
                     int tile_id, float bend_scale, const Vector3& up, float lift, bool radial) {
  const auto start = midpoint(entry);
  const auto end = midpoint(exit);
  const auto direction = (end - start).normalized();
  const auto across = direction.cross(up);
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
  append_curve(surface, terrain, {start, start + handle, center - handle, center}, entry, middle,
                    up, lift, radial, bend_samples / 2);
  append_curve(surface, terrain, {center, center + handle, end - handle, end}, middle, exit,
                    up, lift, radial, bend_samples / 2);
}

Vector3Array ribbon_terrain(const SotaMesh& mesh, const std::map<int, Vector3Array>& geometry, int id) {
  const auto it = geometry.find(id);
  return it == geometry.end() ? mesh.get_vertices() : it->second;
}


void append_land_tile(Vector3Array& surface, const Vector3Array& terrain, const Vector3& center,
                      const std::vector<RiverPort>& ports, int tile_id, const Vector3& up, float lift, bool radial,
                      RiverGeometryDiagnostics* diagnostics) {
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
    append_bow(surface, terrain, {left, right}, port.banks, tile_id, 0.6f, up, lift, radial);
    auto previous = left;
    for (int i = 1; i <= bend_samples; ++i) {
      const auto angle = PI * i / bend_samples;
      const auto next = i == bend_samples ? right : center + port.half_width *
          (-std::cos(angle) * port.across - std::sin(angle) * port.outward);
      append_region(surface, terrain, {center, previous, next}, up, lift, radial);
      previous = next;
    }
    return;
  }

  RiverJunction* junction = nullptr;
  if (diagnostics) {
    junction = &diagnostics->junctions.emplace_back();
    junction->position = diagnostic_point(center);
    junction->tiles = {tile_id};
  }
  if (ports.size() == 2 && outlet && main_inlet) {
    if (junction) {
      for (const auto& port : ports) {
        junction->arms.push_back({diagnostic_point(port.outward), port.upstream, port.segment});
      }
    }
    const Edge entry{main_inlet->banks.b, main_inlet->banks.a};
    const auto start = midpoint(entry);
    const auto end = midpoint(outlet->banks);
    if (main_inlet->outward.dot(outlet->outward) < -0.999f) {
      append_bow(surface, terrain, entry, outlet->banks, tile_id, 1.0f, up, lift, radial);
    } else {
      // The control points give a curve that enters and leaves perpendicular to
      // the edges, including when the route takes a sharp turn across adjacent sides.
      append_curve(surface, terrain,
                        {start, start.lerp(center, 2.0 / 3.0), end.lerp(center, 2.0 / 3.0), end},
                        entry, outlet->banks, up, lift, radial, bend_samples);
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
      const auto angle = std::atan2(up.dot(direction.cross(join->outward)), direction.dot(join->outward));
      if (std::abs(angle) < PI - 0.0001) {
        // Keep each arm inside its sector so neighboring ribbons meet only at the hub.
        const real_t limit = (&port == main_inlet || port.upstream) ? 0.08 : 0.13;
        const auto axis = up.normalized();
        const auto rotation = std::clamp(angle * real_t(0.25), -limit, limit);
        direction = direction * std::cos(rotation) + axis.cross(direction) * std::sin(rotation) +
                    axis * axis.dot(direction) * (1.0f - std::cos(rotation));
      }
    }
    const auto start = center + direction * hub_radius;
    const auto end = midpoint(port.banks);
    const auto offset = direction.cross(up) * port.half_width;
    const Edge inner_banks{start - offset, start + offset};
    const auto handle = start.distance_to(end) / 3.0;
    append_curve(surface, terrain, {start, start + direction * handle, end - port.outward * handle, end},
                      inner_banks, port.banks, up, lift, radial, junction_samples);
    hub.push_back({inner_banks, direction});
    if (junction) {
      junction->arms.push_back({diagnostic_point(direction), port.upstream, port.segment});
    }
  }

  for (std::size_t i = 0; i < hub.size(); ++i) {
    const auto& arm = hub[i];
    const auto& next = hub[(i + 1) % hub.size()];
    append_region(surface, terrain, {center, arm.banks.a, arm.banks.b}, up, lift, radial);
    const auto start = arm.banks.b;
    const auto end = next.banks.a;
    if ((start - center).cross(end - center).dot(up) >= 0.0) {
      continue;
    }
    // Round the inner bank between branches, with the bank tangent continuing
    // from each arm. These triangles fill the junction without overlapping arms.
    const auto handle = std::min(start.distance_to(end) * 0.35, hub_radius * 0.5);
    const RiverCurve bank{start, start - arm.outward * handle, end - next.outward * handle, end};
    auto previous = start;
    for (int sample = 1; sample <= junction_samples; ++sample) {
      const auto point = bank.point(static_cast<real_t>(sample) / junction_samples);
      append_region(surface, terrain, {center, previous, point}, up, lift, radial);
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

// A midpoint is shared by the two tile perimeters at each drainage crossing.
struct HexRiverNode {
  Vector3 position;
  std::vector<int> land_tiles;
  std::map<std::size_t, std::size_t> neighbours;
  bool corner = false;
  bool terminal = false;
  bool mouth = false;
};

bool is_interior_river_node(const HexRiverNode& node) {
  return node.land_tiles.size() >= (node.corner ? 3 : 2);
}

void smooth_river_paths(std::vector<HexRiverNode>& nodes, float diameter) {
  std::vector<Vector3> anchors;
  anchors.reserve(nodes.size());
  for (const auto& node : nodes) {
    anchors.push_back(node.position);
  }
  auto positions = anchors;
  constexpr int passes = 5;
  for (int pass = 0; pass < passes; ++pass) {
    for (std::size_t id = 0; id < nodes.size(); ++id) {
      const auto& node = nodes[id];
      if (node.terminal || node.neighbours.size() != 2 || !is_interior_river_node(node)) {
        continue;
      }

      // Relax the centerline across consecutive edges, with a bounded
      // excursion from the hex perimeter. Junctions and outlets pin each reach.
      const auto& previous = nodes[node.neighbours.begin()->first].position;
      const auto& next = nodes[node.neighbours.rbegin()->first].position;
      const auto desired = node.position.lerp((previous + next) * 0.5f, 0.58f);
      const auto offset = desired - anchors[id];
      const auto limit = diameter * (node.corner ? 0.26f : 0.19f);
      positions[id] = anchors[id] + offset.limit_length(limit);
    }
    for (std::size_t id = 0; id < nodes.size(); ++id) {
      nodes[id].position = positions[id];
    }
  }
}

bool is_river_reach_anchor(const HexRiverNode& node) {
  return node.terminal || node.neighbours.size() != 2 || !is_interior_river_node(node);
}

Vector3 sample_river_guide(const std::vector<Vector3>& guide, const std::vector<real_t>& distances, real_t distance) {
  distance = std::clamp(distance, real_t(0), distances.back());
  const auto next = std::upper_bound(distances.begin(), distances.end(), distance);
  if (next == distances.end()) {
    return guide.back();
  }
  const auto i = next - distances.begin();
  return guide[i - 1].lerp(guide[i], (distance - distances[i - 1]) / (distances[i] - distances[i - 1]));
}

template <typename LandContains>
void bend_river_reach(std::vector<HexRiverNode>& nodes, const std::vector<std::size_t>& reach, float diameter,
                      const LandContains& land_contains) {
  std::vector<Vector3> guide{nodes[reach.front()].position};
  std::vector<real_t> distances{0};
  for (std::size_t i = 1; i < reach.size(); ++i) {
    const auto point = nodes[reach[i]].position;
    distances.push_back(distances.back() + guide.back().distance_to(point));
    guide.push_back(point);
  }
  const auto length = distances.back();
  if (length < diameter || reach.front() == reach.back()) {
    return;
  }

  // Space the controls by reach length so the broad bends do not repeat
  // at hex corners. Fade the meander into the junctions and outlets.
  const int span_count = std::max(2, static_cast<int>(std::ceil(length / (diameter * 0.9f))));
  const auto spacing = length / span_count;
  const auto source = guide.front() / diameter;
  const auto phase = source.x * 2.1 + source.z * 1.7;
  std::vector<Vector3> controls{guide.front()};
  for (int i = 1; i < span_count; ++i) {
    const auto distance = spacing * i;
    const auto point = sample_river_guide(guide, distances, distance);
    const auto before = sample_river_guide(guide, distances, distance - spacing);
    const auto after = sample_river_guide(guide, distances, distance + spacing);
    const auto across = (after - before).normalized().cross(plane_up);
    const auto envelope = std::min<real_t>(1, std::min(distance, length - distance) / diameter);
    const auto wave = std::sin(distance / diameter * 2.3 + phase) +
                      0.24 * std::sin(distance / diameter * 1.15 - phase);
    const auto proposed = point + across * (wave * envelope * diameter * 0.33f);
    controls.push_back(land_contains(proposed) ? proposed : point);
  }
  controls.push_back(guide.back());

  for (std::size_t i = 1; i + 1 < reach.size(); ++i) {
    const auto parameter = distances[i] / spacing;
    const int span = std::min(static_cast<int>(parameter), span_count - 1);
    const auto& start = controls[span];
    const auto& end = controls[span + 1];
    const auto& before = controls[std::max(0, span - 1)];
    const auto& after = controls[std::min(span + 2, span_count)];
    const RiverCurve curve{start, start + (end - before) / 6.0f, end - (after - start) / 6.0f, end};
    const auto point = curve.point(parameter - span);
    if (land_contains(point)) {
      nodes[reach[i]].position = point;
    }
  }
}

template <typename LandContains>
void meander_hex_rivers(std::vector<HexRiverNode>& nodes, float diameter, const LandContains& land_contains) {
  std::set<std::pair<std::size_t, std::size_t>> visited;
  for (std::size_t id = 0; id < nodes.size(); ++id) {
    if (!is_river_reach_anchor(nodes[id])) {
      continue;
    }
    for (const auto& [first, runoff] : nodes[id].neighbours) {
      if (!visited.emplace(std::min(id, first), std::max(id, first)).second) {
        continue;
      }
      std::vector<std::size_t> reach{id, first};
      auto next = first;
      while (!is_river_reach_anchor(nodes[next])) {
        const auto previous = reach[reach.size() - 2];
        const auto& neighbours = nodes[next].neighbours;
        const auto following = neighbours.begin()->first == previous ? neighbours.rbegin()->first
                                                                      : neighbours.begin()->first;
        if (!visited.emplace(std::min(next, following), std::max(next, following)).second) {
          break;
        }
        next = following;
        reach.push_back(next);
      }
      bend_river_reach(nodes, reach, diameter, land_contains);
    }
  }
}

float hex_river_half_width(std::size_t runoff, float diameter, float scale) {
  const auto width = 0.026f * std::sqrt(static_cast<float>(runoff) / 8.0f) * scale;
  return std::clamp(width, 0.004f, 0.048f) * diameter;
}

struct HexRiverSection {
  Vector3 direction;
  Edge banks;
};

HexRiverSection hex_river_section(const HexRiverNode& node, const HexRiverNode& neighbour,
                                  std::size_t runoff, float diameter, float scale) {
  const auto reach = neighbour.position - node.position;
  const auto direction = reach.normalized();
  const bool end = node.neighbours.size() == 1;
  const auto trim = std::min<real_t>(diameter * (node.corner ? 0.115f : 0.095f), reach.length() * 0.42f);
  const auto center = node.position + direction * (end ? 0.0f : trim);
  const auto width = hex_river_half_width(runoff, diameter, scale);
  const auto offset = direction.cross(plane_up) * (end && !node.mouth ? width * 0.12f : width);
  return {direction, {center - offset, center + offset}};
}

void append_hex_river_reach(Vector3Array& surface, const Vector3Array& terrain, const Edge& entry,
                            const Edge& exit, float diameter, float lift) {
  const auto start = midpoint(entry);
  const auto end = midpoint(exit);
  const auto center = start.lerp(end, 0.5f);
  const auto reach = end - start;
  const auto direction = reach.normalized();
  const auto across = direction.cross(plane_up);
  const auto x = center.x / diameter;
  const auto z = center.z / diameter;
  const Vector3 drift(std::sin(5.2 * x + 3.1 * z), 0, std::cos(3.7 * x - 4.3 * z));
  const auto bend = across * drift.dot(across) * std::min<real_t>(reach.length() * 0.15f, diameter * 0.023f);
  const auto width_variation = 0.97 + 0.15 * std::sin(4.4 * x + 5.3 * z);
  const auto half_width = (entry.a.distance_to(entry.b) + exit.a.distance_to(exit.b)) * 0.25f * width_variation;
  const auto middle = center + bend;
  const auto offset = across * half_width;
  const Edge banks{middle - offset, middle + offset};
  const auto handle = reach / 6.0f;

  append_curve(surface, terrain, {start, start + handle, middle - handle, middle}, entry, banks,
               plane_up, lift, false, bend_samples / 2);
  append_curve(surface, terrain, {middle, middle + handle, end - handle, end}, banks, exit,
               plane_up, lift, false, bend_samples / 2);
}

void append_hex_river_join(Vector3Array& surface, const Vector3Array& terrain, const HexRiverNode& node,
                           const std::vector<HexRiverSection>& sections, float lift) {
  const auto& first = sections.front();
  if (sections.size() == 2) {
    const auto start = midpoint(first.banks);
    const auto& last = sections.back();
    const auto end = midpoint(last.banks);
    const auto start_handle = start.distance_to(node.position) * (2.0f / 3.0f);
    const auto end_handle = end.distance_to(node.position) * (2.0f / 3.0f);
    append_curve(surface, terrain,
                 {start, start - first.direction * start_handle, end - last.direction * end_handle, end},
                 {first.banks.b, first.banks.a}, last.banks, plane_up, lift, false, bend_samples);
    return;
  }

  // Curve the bank between adjacent arms, matching their tangents where
  // they enter the junction.
  for (std::size_t i = 0; i < sections.size(); ++i) {
    const auto& arm = sections[i];
    const auto& next = sections[(i + 1) % sections.size()];
    const auto start = arm.banks.b;
    const auto end = next.banks.a;
    const auto handle = std::min({start.distance_to(end) * 0.4f,
                                  midpoint(arm.banks).distance_to(node.position) * 0.5f,
                                  midpoint(next.banks).distance_to(node.position) * 0.5f});
    const RiverCurve bank{start, start - arm.direction * handle, end - next.direction * handle, end};
    append_region(surface, terrain, {node.position, arm.banks.a, start}, plane_up, lift, false);
    auto previous = start;
    for (int sample = 1; sample <= junction_samples; ++sample) {
      const auto point = bank.point(static_cast<real_t>(sample) / junction_samples);
      append_region(surface, terrain, {node.position, previous, point}, plane_up, lift, false);
      previous = point;
    }
  }
}

}  // namespace

Vector3Array project_river_ribbon(const Vector3Array& strip, const std::vector<Vector3Array>& terrain, float lift) {
  Vector3Array surface;
  for (const auto& vertices : terrain) {
    if (vertices.is_empty()) continue;
    Vector3 minimum = vertices[0];
    Vector3 maximum = minimum;
    for (const auto& vertex : vertices) {
      minimum.x = std::min(minimum.x, vertex.x);
      minimum.z = std::min(minimum.z, vertex.z);
      maximum.x = std::max(maximum.x, vertex.x);
      maximum.z = std::max(maximum.z, vertex.z);
    }
    for (int i = 0; i + 2 < strip.size(); ++i) {
      const Vector3 a = strip[i];
      const Vector3 b = strip[i + 1];
      const Vector3 c = strip[i + 2];
      if (std::min({a.x, b.x, c.x}) > maximum.x || std::max({a.x, b.x, c.x}) < minimum.x ||
          std::min({a.z, b.z, c.z}) > maximum.z || std::max({a.z, b.z, c.z}) < minimum.z ||
          std::abs((b - a).cross(c - a).dot(plane_up)) < 1e-8f) {
        continue;
      }
      append_region(surface, vertices, {a, b, c}, plane_up, lift, false);
    }
  }
  return surface;
}

Vector3Array make_river_network(const RiverRouting& routing, const std::map<int, const SotaMesh*>& tiles,
                                float tile_diameter, const std::unordered_set<int>& submerged_tiles,
                                float width_scale, const std::map<int, Vector3Array>& geometry,
                                RiverGeometryDiagnostics* diagnostics) {
  if (diagnostics) {
    diagnostics->submerged_tiles = TileIdSet(submerged_tiles.begin(), submerged_tiles.end());
  }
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
    const float half_width = width_ratio * width_scale * diameter * 0.5f;
    const auto middle = (edge->a + edge->b) * 0.5;
    const auto crossing_index = crossings.size();
    const TerrainRiverSegment segment{id, *flow.downstream};
    if (diagnostics && (!submerged_tiles.contains(id) || !submerged_tiles.contains(*flow.downstream))) {
      diagnostics->crossings.push_back(segment);
    }
    if (radial) {
      crossings.push_back({edge->a.cross(edge->b).normalized(), middle.normalized(), across, {}, {}});
    }
    for (const int tile_id : {id, *flow.downstream}) {
      if (submerged_tiles.contains(tile_id)) {
        continue;
      }
      const auto center = tiles.at(tile_id)->base().center();
      const auto up = radial ? center.normalized() : Vector3(0, 1, 0);
      const auto outward = (middle - center).slide(up).normalized();
      const auto side = outward.cross(up);
      const auto bank_offset = across * (side.dot(across) < 0.0 ? -half_width : half_width);
      ports[tile_id].push_back({Edge{middle - bank_offset, middle + bank_offset}, crossing_index, outward, side,
                                half_width, diameter, flow.runoff, tile_id == id, segment});
    }
  }

  for (auto& [id, tile_ports] : ports) {
    const auto* tile = tiles.at(id);
    const auto center = tile->base().center();
    const auto up = radial ? center.normalized() : Vector3(0, 1, 0);
    const auto terrain = ribbon_terrain(*tile, geometry, id);
    const bool water = routing.find(id) == routing.end();
    float diameter = tile_ports.front().diameter;
    for (const auto& port : tile_ports) {
      diameter = std::min(diameter, port.diameter);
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
    const auto first_vertex = surface.size();
    if (water) {
      for (const auto& port : tile_ports) {
        const auto inner_center = midpoint(port.banks) - port.outward * port.diameter * 0.18f;
        const auto inner_width = port.across * port.half_width;
        append_region(surface, terrain, {inner_center - inner_width, port.banks.a, port.banks.b,
                                         inner_center + inner_width}, up, lift, radial);
      }
    } else if (tile_ports.size() == 1 && !routing.at(id).downstream) {
      // A river ending on land narrows into the sink instead of stopping at a blunt bank.
      const auto& port = tile_ports.front();
      append_region(surface, terrain, {center, port.banks.a, port.banks.b}, up, lift, radial);
    } else {
      append_land_tile(surface, terrain, center, tile_ports, id, up, lift, radial, diagnostics);
    }

    if (radial) {
      // Collect the projected banks where each ribbon meets a shared tile edge.
      for (const auto& port : tile_ports) {
        auto& crossing = crossings[port.crossing];
        auto& samples = port.upstream ? crossing.upstream : crossing.downstream;
        for (auto i = first_vertex; i < surface.size(); ++i) {
          const auto vertex = surface[i];
          if (std::abs(crossing.normal.dot(vertex)) < 0.00001) {
            samples.push_back(vertex);
          }
        }
      }
    }
  }

  for (auto& crossing : crossings) {
    join_crossing(surface, crossing);
  }
  return surface;
}

Vector3Array make_hex_edge_river_network(const RiverRouting& routing,
                                        const std::map<int, const SotaMesh*>& tiles, float tile_diameter,
                                        const std::unordered_set<int>& submerged_tiles, float width_scale,
                                        const std::map<int, Vector3Array>& geometry,
                                        RiverGeometryDiagnostics* diagnostics) {
  if (diagnostics) {
    diagnostics->submerged_tiles = TileIdSet(submerged_tiles.begin(), submerged_tiles.end());
  }
  if (tile_diameter <= 0.0f) {
    return {};
  }

  using GridPoint = std::pair<long, long>;
  std::map<GridPoint, std::size_t> point_ids;
  std::vector<HexRiverNode> nodes;
  std::map<int, HexRiverTile> land;
  const float x_step = small_radius(tile_diameter) * 0.5f;
  const float z_step = tile_diameter * 0.125f;
  // Hex vertices and edge midpoints lie on this lattice. Snap coincident
  // points to the same ID even when neighbouring tiles computed them separately.
  const auto point_id = [&](const Vector3& point) {
    const GridPoint key{std::lround(point.x / x_step), std::lround(point.z / z_step)};
    const auto [it, inserted] = point_ids.try_emplace(key, nodes.size());
    if (inserted) {
      nodes.push_back({Vector3(key.first * x_step, 0, key.second * z_step), {}, {}});
    }
    return it->second;
  };
  for (const auto& [id, tile] : tiles) {
    if (!routing.contains(id) || submerged_tiles.contains(id)) {
      continue;
    }
    const auto points = tile->base().points();
    if (points.size() != 6) {
      continue;
    }
    auto& ring = land[id].ring;
    for (std::size_t i = 0; i < points.size(); ++i) {
      ring[2 * i] = point_id(points[i]);
      nodes[ring[2 * i]].corner = true;
      ring[2 * i + 1] = point_id((points[i] + points[(i + 1) % points.size()]) * 0.5f);
    }
    for (const auto vertex : ring) {
      nodes[vertex].land_tiles.push_back(id);
    }
  }

  Vector3Array surface;
  for (const auto& [id, flow] : routing) {
    if (!flow.river || !flow.downstream || !tiles.contains(id) || !tiles.contains(*flow.downstream)) {
      continue;
    }
    const bool from_land = land.contains(id);
    const bool to_land = land.contains(*flow.downstream);
    if (!from_land && !to_land) {
      continue;
    }
    const auto edge = shared_edge(*tiles.at(id), *tiles.at(*flow.downstream));
    if (!edge) {
      continue;
    }
    const auto crossing = point_id(midpoint(*edge));
    if (diagnostics) {
      diagnostics->crossings.push_back({id, *flow.downstream});
    }
    if (from_land) {
      land.at(id).outlet = crossing;
    }
    if (to_land) {
      land.at(*flow.downstream).inlets.emplace_back(crossing, flow.runoff);
    }
    if (!from_land || !to_land) {
      nodes[crossing].terminal = true;
      nodes[crossing].mouth = true;
    }
  }

  HexRiverDirections directions;
  build_hex_river_paths(nodes, land, routing, diagnostics ? &directions : nullptr);
  // Broader bends can enter tiles beyond the original pair of banks.
  const auto bucket = [tile_diameter](const Vector3& point) {
    return GridPoint{static_cast<long>(std::floor(point.x / tile_diameter)),
                     static_cast<long>(std::floor(point.z / tile_diameter))};
  };
  std::map<GridPoint, std::vector<const SotaMesh*>> terrain_buckets;
  for (const auto& [id, tile] : land) {
    const auto* mesh = tiles.at(id);
    terrain_buckets[bucket(mesh->base().center())].push_back(mesh);
  }
  const auto nearby_terrain = [&](const Vector3& point) {
    const auto [x, z] = bucket(point);
    std::vector<const SotaMesh*> nearby;
    for (long dx = -1; dx <= 1; ++dx) {
      for (long dz = -1; dz <= 1; ++dz) {
        if (const auto it = terrain_buckets.find({x + dx, z + dz}); it != terrain_buckets.end()) {
          nearby.insert(nearby.end(), it->second.begin(), it->second.end());
        }
      }
    }
    return nearby;
  };
  const auto land_contains = [&](const Vector3& point) {
    const auto nearby = nearby_terrain(point);
    return std::any_of(nearby.begin(), nearby.end(), [&](const SotaMesh* mesh) {
      const auto offset = point - mesh->base().center();
      const auto x = std::abs(offset.x);
      const auto z = std::abs(offset.z);
      return x <= small_radius(tile_diameter) && z + x / std::sqrt(3.0) <= tile_diameter * 0.5;
    });
  };

  smooth_river_paths(nodes, tile_diameter);
  meander_hex_rivers(nodes, tile_diameter, land_contains);
  const float lift = tile_diameter * 0.015f;
  for (std::size_t id = 0; id < nodes.size(); ++id) {
    const auto& node = nodes[id];
    std::vector<HexRiverSection> sections;
    RiverJunction junction;
    for (const auto& [neighbour_id, runoff] : node.neighbours) {
      const auto& neighbour = nodes[neighbour_id];
      const auto section = hex_river_section(node, neighbour, runoff, tile_diameter, width_scale);
      sections.push_back(section);
      if (diagnostics && node.neighbours.size() >= 2) {
        const auto outlet = directions.find(id);
        junction.arms.push_back({diagnostic_point(section.direction),
                                 outlet != directions.end() && outlet->second == neighbour_id, std::nullopt});
      }
      if (id >= neighbour_id) {
        continue;
      }
      const auto other = hex_river_section(neighbour, node, runoff, tile_diameter, width_scale);
      const auto center = node.position.lerp(neighbour.position, 0.5f);
      const auto reach_radius = node.position.distance_to(neighbour.position) * 0.5f + tile_diameter * 0.58f;
      for (const auto* tile : nearby_terrain(center)) {
        if (tile->base().center().distance_to(center) <= reach_radius) {
          append_hex_river_reach(surface, ribbon_terrain(*tile, geometry, tile->get_id()), section.banks,
                                 {other.banks.b, other.banks.a}, tile_diameter, lift);
        }
      }
    }
    if (sections.size() < 2) {
      continue;
    }
    if (diagnostics) {
      junction.position = diagnostic_point(node.position);
      junction.tiles = node.land_tiles;
      diagnostics->junctions.push_back(std::move(junction));
    }
    std::sort(sections.begin(), sections.end(), [](const HexRiverSection& a, const HexRiverSection& b) {
      return std::atan2(a.direction.z, a.direction.x) < std::atan2(b.direction.z, b.direction.x);
    });
    for (const auto* tile : nearby_terrain(node.position)) {
      if (tile->base().center().distance_to(node.position) <= tile_diameter * 0.68f) {
        append_hex_river_join(surface, ribbon_terrain(*tile, geometry, tile->get_id()), node, sections, lift);
      }
    }
  }
  return surface;
}

BasinSurfaces make_basin_surfaces(const std::vector<TerminalBasin>& basins,
                                  const std::map<int, const SotaMesh*>& tiles, bool include_lakes,
                                  const std::map<int, Vector3Array>& geometry) {
  BasinSurfaces surfaces;
  for (const auto& basin : basins) {
    if (basin.type == TerminalBasinType::Lake && !include_lakes) {
      continue;
    }
    auto& surface = basin.type == TerminalBasinType::Lake ? surfaces.lakes : surfaces.marshes;
    auto& tile_surfaces = basin.type == TerminalBasinType::Lake ? surfaces.lake_tiles : surfaces.marsh_tiles;
    for (const int id : basin.tiles) {
      Vector3Array tile_surface;
      const auto* tile = tiles.at(id);
      const auto vertices = ribbon_terrain(*tile, geometry, id);
      const bool radial = tile->get_orientation() == Orientation::Polyhedron;
      const real_t level = basin.surface_elevation + (radial ? 1.0 : 0.0);
      const real_t lift = tile->get_R() * basin_surface_lift_factor;
      const auto height = [radial](const Vector3& point) { return radial ? point.length() : point.y; };
      for (int i = 0; i + 2 < vertices.size(); i += 3) {
        const Vector3 triangle[] = {vertices[i], vertices[i + 1], vertices[i + 2]};
        std::vector<Vector3> wet;
        auto previous = triangle[2];
        auto previous_depth = level - height(previous);
        for (const auto& point : triangle) {
          const auto depth = level - height(point);
          if ((depth >= 0.0) != (previous_depth >= 0.0)) {
            wet.push_back(previous.lerp(point, previous_depth / (previous_depth - depth)));
          }
          if (depth >= 0.0) {
            wet.push_back(point);
          }
          previous = point;
          previous_depth = depth;
        }
        for (auto& point : wet) {
          if (basin.type == TerminalBasinType::Lake) {
            point = radial ? point.normalized() * (level + lift) : Vector3(point.x, level + lift, point.z);
          } else {
            point += (radial ? point.normalized() : plane_up) * lift;
          }
        }
        for (std::size_t j = 1; j + 1 < wet.size(); ++j) {
          tile_surface.push_back(wet[0]);
          tile_surface.push_back(wet[j]);
          tile_surface.push_back(wet[j + 1]);
        }
      }
      surface.append_array(tile_surface);
      if (!tile_surface.is_empty()) {
        tile_surfaces[id].append_array(tile_surface);
      }
    }
  }
  return surfaces;
}

void update_river_mesh(Node3D& parent, RiverMesh*& instance, const Vector3Array& vertices,
                       const BasinSurfaces& basins, const Ref<Texture>& water_texture, bool radial) {
  if (vertices.is_empty() && basins.lakes.is_empty() && basins.marshes.is_empty()) {
    if (instance) {
      instance->set_mesh({});
    }
    return;
  }
  if (!instance) {
    instance = memnew(RiverMesh);
    instance->set_name("RiverNetwork");
    parent.add_child(instance, false, Node::INTERNAL_MODE_BACK);
  }

  instance->set_network(vertices, basins.lakes, basins.marshes, water_texture, radial);
}

}  // namespace sota
