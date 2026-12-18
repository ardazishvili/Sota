#include "ridge_impl/river.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <queue>
#include <tuple>
#include <vector>

#include "algo/constants.h"
#include "core/mesh.h"
#include "misc/biome.h"
#include "primitives/edge.h"
#include "ridge_impl/river_ribbon.h"
#include "tal/callable.h"
#include "tal/godot_core.h"
#include "tal/material.h"
#include "tal/vector2.h"
#include "tal/vector3.h"

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/classes/array_mesh.hpp"
#include "godot_cpp/classes/geometry2d.hpp"
#include "godot_cpp/classes/mesh.hpp"
using godot::ArrayMesh;
using godot::Geometry2D;
using godot::Mesh;
#else
#include "scene/resources/mesh.h"
#include "core/math/geometry_2d.h"
#endif

namespace sota {
namespace {

constexpr float cap_length = 0.24f;
constexpr float point_spacing = 0.08f;
constexpr float tributary_elevation = 0.003f;
constexpr float route_step = 0.15f;
constexpr float width_variation = 0.38f;
const Vector3 up(0, 1, 0);

using Polygon = std::vector<Vector2>;

bool point_in_polygon(const Vector2& point, const Polygon& polygon) {
  bool inside = false;
  for (size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
    const auto& a = polygon[i];
    const auto& b = polygon[j];
    if (((a.y > point.y) != (b.y > point.y)) &&
        (point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x)) inside = !inside;
  }
  return inside;
}

float point_segment_distance_squared(const Vector2& p, const Vector2& a, const Vector2& b) {
  const Vector2 edge = b - a;
  const float length_squared = edge.length_squared();
  const float t = length_squared > 0.0f ? std::clamp((p - a).dot(edge) / length_squared, 0.0f, 1.0f) : 0.0f;
  return p.distance_squared_to(a + edge * t);
}

bool route_point_clear(const Vector2& point, const std::vector<Polygon>& mountains, float clearance) {
  const float limit = clearance * clearance;
  for (const auto& polygon : mountains) {
    if (point_in_polygon(point, polygon)) return false;
    for (size_t i = 0; i < polygon.size(); ++i) {
      if (point_segment_distance_squared(point, polygon[i], polygon[(i + 1) % polygon.size()]) < limit) return false;
    }
  }
  return true;
}

bool route_segment_clear(const Vector2& a, const Vector2& b, const std::vector<Polygon>& mountains, float clearance) {
  const int count = std::max(1, static_cast<int>(std::ceil(a.distance_to(b) / (route_step * 0.25f))));
  for (int i = 0; i <= count; ++i) {
    if (!route_point_clear(a.lerp(b, static_cast<float>(i) / count), mountains, clearance)) return false;
  }
  return true;
}

struct RouteQueueItem {
  float score;
  int index;
  bool operator<(const RouteQueueItem& other) const { return score > other.score; }
};

}  // namespace

River::River() = default;

void River::_bind_methods() {
  ClassDB::bind_method(D_METHOD("set_terrain_path", "path"), &River::set_terrain_path);
  ClassDB::bind_method(D_METHOD("get_terrain_path"), &River::get_terrain_path);
  ClassDB::bind_method(D_METHOD("get_terrain"), &River::get_terrain);
  ClassDB::bind_method(D_METHOD("get_channel"), &River::get_channel);
  ClassDB::bind_method(D_METHOD("get_channel_samples"), &River::get_channel_samples);
  ClassDB::bind_method(D_METHOD("set_downstream_join", "position"), &River::set_downstream_join);
  ClassDB::bind_method(D_METHOD("get_downstream_join"), &River::get_downstream_join);
  ClassDB::bind_method(D_METHOD("set_inlet_width", "width"), &River::set_inlet_width);
  ClassDB::bind_method(D_METHOD("get_inlet_width"), &River::get_inlet_width);
  ClassDB::bind_method(D_METHOD("set_outlet_width", "width"), &River::set_outlet_width);
  ClassDB::bind_method(D_METHOD("get_outlet_width"), &River::get_outlet_width);
  ClassDB::bind_method(D_METHOD("set_width_profile", "profile"), &River::set_width_profile);
  ClassDB::bind_method(D_METHOD("get_width_profile"), &River::get_width_profile);
  ClassDB::bind_method(D_METHOD("set_open_outlet", "enabled"), &River::set_open_outlet);
  ClassDB::bind_method(D_METHOD("get_open_outlet"), &River::get_open_outlet);
  ClassDB::bind_method(D_METHOD("set_follow_hex_edges", "enabled"), &River::set_follow_hex_edges);
  ClassDB::bind_method(D_METHOD("get_follow_hex_edges"), &River::get_follow_hex_edges);
  ClassDB::bind_method(D_METHOD("set_conform_to_terrain", "enabled"), &River::set_conform_to_terrain);
  ClassDB::bind_method(D_METHOD("get_conform_to_terrain"), &River::get_conform_to_terrain);
  ClassDB::bind_method(D_METHOD("_refresh_terrain_projection"), &River::_refresh_terrain_projection);
  ClassDB::bind_method(D_METHOD("refresh_channel"), &River::refresh_channel);
  ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "terrain_path"), "set_terrain_path", "get_terrain_path");
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "join_at", PROPERTY_HINT_RANGE, "0.05,0.95,0.01"),
               "set_downstream_join", "get_downstream_join");
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "inlet_width", PROPERTY_HINT_RANGE, "0.05,1.5,0.01"),
               "set_inlet_width", "get_inlet_width");
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "outlet_width", PROPERTY_HINT_RANGE, "0.05,1.5,0.01"),
               "set_outlet_width", "get_outlet_width");
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "width_profile", PROPERTY_HINT_RESOURCE_TYPE, "Curve"),
               "set_width_profile", "get_width_profile");
  ADD_PROPERTY(PropertyInfo(Variant::BOOL, "open_outlet"), "set_open_outlet", "get_open_outlet");
  ADD_PROPERTY(PropertyInfo(Variant::BOOL, "follow_hex_edges"), "set_follow_hex_edges", "get_follow_hex_edges");
  ADD_PROPERTY(PropertyInfo(Variant::BOOL, "conform_to_terrain"), "set_conform_to_terrain", "get_conform_to_terrain");
  ADD_SIGNAL(MethodInfo("channel_updated"));
}

void River::_notification(int what) {
  if (what == NOTIFICATION_READY) {
    _water = Object::cast_to<RiverMesh>(get_node_or_null(NodePath("Water")));
    connect("curve_changed", Callable(this, "refresh_channel"));
    if (_width_profile.is_valid()) {
      _width_profile->connect("changed", Callable(this, "refresh_channel"));
    }
    if (River* downstream = downstream_river()) {
      downstream->connect("channel_updated", Callable(this, "refresh_channel"));
    }
    if (Node3D* terrain = get_terrain()) {
      if (terrain->has_signal("biome_preview_changed")) {
        terrain->connect("biome_preview_changed", Callable(this, "refresh_channel"));
      }
      if (terrain->has_signal("climate_overlay_changed")) {
        terrain->connect("climate_overlay_changed", Callable(this, "_refresh_terrain_projection"));
      }
    }
    refresh_channel();
  } else if (what == NOTIFICATION_EXIT_TREE) {
    _refresh_pending = false;
  } else if (what == NOTIFICATION_CHILD_ORDER_CHANGED) {
    _queue_refresh();
  }
}

void River::set_terrain_path(const NodePath& path) {
  _terrain_path = path;
  _queue_refresh();
}

NodePath River::get_terrain_path() const { return _terrain_path; }
Node3D* River::get_terrain() const {
  if (!_terrain_path.is_empty()) {
    if (Node3D* terrain = Object::cast_to<Node3D>(get_node_or_null(_terrain_path))) return terrain;
  }
  if (River* downstream = downstream_river()) return downstream->get_terrain();
  return nullptr;
}
Ref<Curve3D> River::get_channel() const { return _channel; }
Array River::get_channel_samples() const {
  Array samples;
  if (_channel.is_valid()) {
    samples.push_back(_channel_points);
    samples.push_back(_channel_widths);
  }
  return samples;
}
void River::set_downstream_join(float position) {
  _join_position = std::clamp(position, 0.05f, 0.95f);
  _queue_refresh();
  if (River* downstream = downstream_river()) downstream->_queue_refresh();
}
float River::get_downstream_join() const { return _join_position; }
void River::set_inlet_width(float width) { _inlet_width = std::max(width, 0.001f); _queue_refresh(); }
float River::get_inlet_width() const { return _inlet_width; }
void River::set_outlet_width(float width) {
  _outlet_width = std::max(width, 0.001f);
  _queue_refresh();
  if (River* downstream = downstream_river()) downstream->_queue_refresh();
}
float River::get_outlet_width() const { return _outlet_width; }
void River::set_open_outlet(bool enabled) { _open_outlet = enabled; _queue_refresh(); }
bool River::get_open_outlet() const { return _open_outlet; }
void River::set_follow_hex_edges(bool enabled) { _align_to_hex_edges = enabled; _queue_refresh(); }
bool River::get_follow_hex_edges() const { return _align_to_hex_edges; }
void River::set_conform_to_terrain(bool enabled) { _conform_to_terrain = enabled; _queue_refresh(); }
bool River::get_conform_to_terrain() const { return _conform_to_terrain; }

void River::set_width_profile(const Ref<Curve>& profile) {
  if (_width_profile == profile) return;
  if (_width_profile.is_valid() && _width_profile->is_connected("changed", Callable(this, "refresh_channel"))) {
    _width_profile->disconnect("changed", Callable(this, "refresh_channel"));
  }
  _width_profile = profile;
  if (is_inside_tree() && _width_profile.is_valid()) {
    _width_profile->connect("changed", Callable(this, "refresh_channel"));
  }
  _queue_refresh();
}

Ref<Curve> River::get_width_profile() const { return _width_profile; }

River* River::downstream_river() const {
  auto* parent = get_parent();
  return parent && parent->is_class("River") ? Object::cast_to<River>(parent) : nullptr;
}

bool River::conforms_to_terrain() const {
  const auto* downstream = downstream_river();
  return _conform_to_terrain || (downstream && downstream->conforms_to_terrain());
}

void River::_refresh_terrain_projection() {
  if (conforms_to_terrain()) _queue_refresh();
}

void River::_queue_refresh() {
  if (!is_inside_tree() || _refresh_pending) return;
  _refresh_pending = true;
  call_deferred("refresh_channel");
}

Ref<Curve3D> River::_snap_channel_to_hex_edges(const Ref<Curve3D>& guide) const {
  Node3D* terrain = get_terrain();
  if (!_align_to_hex_edges || !terrain || guide.is_null() || guide->get_point_count() < 2) return guide;
  Array tiles = terrain->call("get_biome_preview_tiles");
  std::vector<Edge> edges;
  std::map<std::array<int64_t, 4>, std::pair<Edge, int>> edge_counts;
  constexpr float vertex_precision = 10000.0f;
  const auto quantize = [=](float value) { return static_cast<int64_t>(std::llround(value * vertex_precision)); };
  for (int i = 0; i < tiles.size(); ++i) {
    Array tile = tiles[i];
    if (tile.size() < 2) continue;
    Vector3Array corners = tile[1];
    if (corners.size() < 2) continue;
    for (int j = 0; j < corners.size(); ++j) {
      const Vector3 a = to_local(terrain->to_global(corners[j]));
      const Vector3 b = to_local(terrain->to_global(corners[(j + 1) % corners.size()]));
      int64_t ax = quantize(a.x), az = quantize(a.z), bx = quantize(b.x), bz = quantize(b.z);
      if (std::tie(bx, bz) < std::tie(ax, az)) {
        std::swap(ax, bx);
        std::swap(az, bz);
      }
      auto& entry = edge_counts[std::array<int64_t, 4>{ax, az, bx, bz}];
      if (entry.second == 0) entry.first = {a, b};
      ++entry.second;
    }
  }
  for (const auto& entry : edge_counts) {
    if (entry.second.second >= 2) edges.push_back(entry.second.first);
  }
  if (edges.empty()) return guide;

  Vector3Array baked = guide->get_baked_points();
  if (baked.size() < 2) return guide;
  const float diameter = terrain->call("get_diameter");
  const float max_snap_distance = diameter * 0.55f;
  std::vector<Vector3> projected_points;
  projected_points.reserve(baked.size());
  for (int i = 0; i < baked.size(); ++i) {
    const Vector3 point = baked[i];
    float best_distance = max_snap_distance * max_snap_distance;
    Vector3 best_point = point;
    if (i != 0 && i != baked.size() - 1) {
      for (const Edge& edge : edges) {
        const Vector2 a(edge.a.x, edge.a.z);
        const Vector2 b(edge.b.x, edge.b.z);
        const Vector2 p(point.x, point.z);
        const Vector2 segment = b - a;
        const float segment_length_squared = segment.length_squared();
        const float progress = segment_length_squared > 0.0f
                                   ? std::clamp((p - a).dot(segment) / segment_length_squared, 0.0f, 1.0f)
                                   : 0.0f;
        const Vector2 projected = a + segment * progress;
        const float distance = p.distance_squared_to(projected);
        if (distance < best_distance) {
          best_distance = distance;
          best_point = edge.a.lerp(edge.b, progress);
        }
      }
    }
    if (i != 0 && i != baked.size() - 1) best_point.y += 0.02f;
    projected_points.push_back(best_point);
  }

  // Blend the edge attraction over several guide samples. Independent
  // projections can switch between adjacent edges and produce long straight
  // stretches connected by tiny lateral steps.
  const int smoothing_radius = std::clamp(static_cast<int>(std::ceil(diameter * 0.35f /
      std::max<real_t>(guide->get_bake_interval(), 0.001f))), 1, static_cast<int>(baked.size() - 1));
  std::vector<Vector3> snapped;
  snapped.reserve(baked.size());
  for (int i = 0; i < baked.size(); ++i) {
    Vector3 offset;
    float total_weight = 0.0f;
    for (int j = std::max(0, i - smoothing_radius);
         j <= std::min(static_cast<int>(baked.size() - 1), i + smoothing_radius); ++j) {
      const float weight = smoothing_radius + 1 - std::abs(i - j);
      offset += (projected_points[j] - baked[j]) * weight;
      total_weight += weight;
    }
    const float endpoint_fade = std::min(1.0f,
        static_cast<float>(std::min(i, static_cast<int>(baked.size() - 1) - i)) / smoothing_radius);
    Vector3 point = baked[i] + offset * (0.75f * endpoint_fade / total_weight);
    if (snapped.empty() || snapped.back().distance_to(point) > 0.045f) snapped.push_back(point);
  }
  snapped.front() = guide->get_point_position(0);
  snapped.back() = guide->get_point_position(guide->get_point_count() - 1);
  if (snapped.size() < 2) return guide;

  std::vector<Vector3> simplified;
  simplified.push_back(snapped.front());
  for (size_t i = 1; i + 1 < snapped.size(); ++i) {
    const Vector2 incoming(snapped[i].x - simplified.back().x, snapped[i].z - simplified.back().z);
    const Vector2 outgoing(snapped[i + 1].x - snapped[i].x, snapped[i + 1].z - snapped[i].z);
    if (incoming.length() > 0.0f && outgoing.length() > 0.0f &&
        std::abs(incoming.normalized().cross(outgoing.normalized())) < 0.035f && incoming.dot(outgoing) > 0.0f) continue;
    simplified.push_back(snapped[i]);
  }
  simplified.push_back(snapped.back());
  snapped.swap(simplified);

  // Nearest-edge projection can briefly jump to a different edge and back.
  // Drop those short reversals before rounding the remaining corners.
  std::vector<Vector3> forward;
  for (const Vector3& point : snapped) {
    while (forward.size() >= 2) {
      const auto& corner = forward.back();
      const auto& previous = forward[forward.size() - 2];
      const auto incoming = (corner - previous).slide(up);
      const auto outgoing = (point - corner).slide(up);
      if (incoming.dot(outgoing) >= 0.0f ||
          std::min(incoming.length(), outgoing.length()) > diameter * 0.45f) break;
      forward.pop_back();
    }
    if (forward.empty() || !forward.back().is_equal_approx(point)) forward.push_back(point);
  }
  if (forward.size() < 2) return guide;
  snapped.swap(forward);

  std::vector<Vector3> path;
  path.push_back(snapped.front());
  for (size_t i = 1; i + 1 < snapped.size(); ++i) {
    const Vector2 previous(snapped[i - 1].x, snapped[i - 1].z);
    const Vector2 current(snapped[i].x, snapped[i].z);
    const Vector2 next(snapped[i + 1].x, snapped[i + 1].z);
    const Vector2 incoming = current - previous;
    const Vector2 outgoing = next - current;
    if (incoming.length() < 0.04f || outgoing.length() < 0.04f) continue;
    if (std::abs(incoming.normalized().cross(outgoing.normalized())) < 0.025f && incoming.dot(outgoing) > 0.0f) continue;
    const float radius = std::min({diameter * 0.28f, incoming.length() * 0.45f, outgoing.length() * 0.45f});
    const Vector2 entry = current - incoming.normalized() * radius;
    const Vector2 exit = current + outgoing.normalized() * radius;
    const float entry_y = snapped[i].y + (snapped[i - 1].y - snapped[i].y) * radius / incoming.length();
    const float exit_y = snapped[i].y + (snapped[i + 1].y - snapped[i].y) * radius / outgoing.length();
    path.emplace_back(entry.x, entry_y, entry.y);
    for (int sample = 1; sample <= 3; ++sample) {
      const float t = static_cast<float>(sample) / 4.0f;
      const float inverse = 1.0f - t;
      const Vector2 rounded = entry * (inverse * inverse) + current * (2.0f * inverse * t) + exit * (t * t);
      const float height = entry_y * (inverse * inverse) + snapped[i].y * (2.0f * inverse * t) + exit_y * (t * t);
      path.emplace_back(rounded.x, height, rounded.y);
    }
    path.emplace_back(exit.x, exit_y, exit.y);
  }
  path.push_back(snapped.back());
  Ref<Curve3D> edge_channel;
  edge_channel.instantiate();
  edge_channel->set_up_vector_enabled(false);
  edge_channel->set_bake_interval(guide->get_bake_interval());
  for (const Vector3& point : path) edge_channel->add_point(point);
  return edge_channel;
}

Ref<Curve3D> River::_route_around_mountains(const Ref<Curve3D>& guide, float clearance) const {
  Node3D* terrain = get_terrain();
  if (!terrain || guide.is_null()) return guide;
  Array tiles = terrain->call("get_biome_preview_tiles");
  std::vector<Polygon> mountains;
  for (int i = 0; i < tiles.size(); ++i) {
    Array tile = tiles[i];
    if (tile.size() < 2 || static_cast<int>(tile[0]) != 2) continue;
    Vector3Array corners = tile[1];
    Polygon polygon;
    for (int j = 0; j < corners.size(); ++j) {
      const Vector3 local = to_local(terrain->to_global(corners[j]));
      polygon.emplace_back(local.x, local.z);
    }
    if (polygon.size() >= 3) mountains.push_back(std::move(polygon));
  }
  if (mountains.empty()) return guide;

  Vector3Array baked = guide->get_baked_points();
  if (baked.size() < 2) return guide;
  std::vector<Vector2> points;
  points.reserve(baked.size());
  for (int i = 0; i < baked.size(); ++i) points.emplace_back(baked[i].x, baked[i].z);
  int first_blocked = static_cast<int>(points.size());
  int last_blocked = 0;
  for (int i = 1; i < static_cast<int>(points.size()); ++i) {
    if (!route_segment_clear(points[i - 1], points[i], mountains, clearance)) {
      first_blocked = std::min(first_blocked, i - 1);
      last_blocked = i;
    }
  }
  if (first_blocked == static_cast<int>(points.size())) return guide;

  const int first_detour = std::max(0, first_blocked - 8);
  const int last_detour = std::min(static_cast<int>(points.size()) - 1, last_blocked + 8);
  const Vector2 entry = points[first_detour];
  const Vector2 exit = points[last_detour];
  const Vector2 padding = (std::abs(exit.x - entry.x) >= std::abs(exit.y - entry.y)) ? Vector2(0.3f, 3.0f) : Vector2(3.0f, 0.3f);
  const Vector2 minimum = Vector2(std::min(entry.x, exit.x), std::min(entry.y, exit.y)) - padding;
  const Vector2 maximum = Vector2(std::max(entry.x, exit.x), std::max(entry.y, exit.y)) + padding;
  const int width = static_cast<int>(std::ceil((maximum.x - minimum.x) / route_step)) + 1;
  const int height = static_cast<int>(std::ceil((maximum.y - minimum.y) / route_step)) + 1;
  if (width < 2 || height < 2 || width > 1000 || height > 1000) return Ref<Curve3D>();
  const auto point_for = [&](int index) { return minimum + Vector2((index % width) * route_step, (index / width) * route_step); };
  const auto index_for = [&](const Vector2& point) {
    const int x = std::clamp(static_cast<int>(std::round((point.x - minimum.x) / route_step)), 0, width - 1);
    const int y = std::clamp(static_cast<int>(std::round((point.y - minimum.y) / route_step)), 0, height - 1);
    return y * width + x;
  };
  const int total = width * height;
  const int start = index_for(entry);
  const int finish = index_for(exit);
  std::vector<float> costs(total, std::numeric_limits<float>::infinity());
  std::vector<int> previous(total, -1);
  std::priority_queue<RouteQueueItem> open;
  costs[start] = 0.0f;
  open.push({point_for(start).distance_to(point_for(finish)), start});
  constexpr int offsets[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
  while (!open.empty()) {
    const int current = open.top().index;
    open.pop();
    if (current == finish) break;
    const int x = current % width;
    const int y = current / width;
    for (const auto& offset : offsets) {
      const int nx = x + offset[0];
      const int ny = y + offset[1];
      if (nx < 0 || nx >= width || ny < 0 || ny >= height) continue;
      const int next = ny * width + nx;
      const Vector2 candidate = point_for(next);
      if (!route_point_clear(candidate, mountains, clearance) ||
          !route_segment_clear(point_for(current), candidate, mountains, clearance)) continue;
      const float candidate_cost = costs[current] + point_for(current).distance_to(candidate);
      if (candidate_cost >= costs[next]) continue;
      costs[next] = candidate_cost;
      previous[next] = current;
      open.push({candidate_cost + candidate.distance_to(point_for(finish)), next});
    }
  }
  if (previous[finish] < 0 && start != finish) return Ref<Curve3D>();
  std::vector<Vector2> detour;
  for (int index = finish; index != -1; index = previous[index]) {
    detour.push_back(point_for(index));
    if (index == start) break;
  }
  if (detour.empty() || detour.back().distance_squared_to(point_for(start)) > route_step * route_step * 2.0f) return Ref<Curve3D>();
  std::reverse(detour.begin(), detour.end());
  detour.insert(detour.begin(), entry);
  detour.push_back(exit);

  std::vector<Vector2> simplified{detour.front()};
  for (size_t i = 1; i < detour.size();) {
    size_t end = detour.size() - 1;
    while (end > i && !route_segment_clear(simplified.back(), detour[end], mountains, clearance)) --end;
    simplified.push_back(detour[end]);
    i = end + 1;
  }
  Vector3Array combined;
  for (int i = 0; i < first_detour; ++i) combined.push_back(baked[i]);
  for (size_t i = 0; i < simplified.size(); ++i) {
    const float t = static_cast<float>(i) / std::max<size_t>(1, simplified.size() - 1);
    const float height_at = baked[first_detour].y + (baked[last_detour].y - baked[first_detour].y) * t;
    combined.push_back(Vector3(simplified[i].x, height_at, simplified[i].y));
  }
  for (int i = last_detour + 1; i < baked.size(); ++i) combined.push_back(baked[i]);
  if (!combined.is_empty()) {
    combined.set(0, guide->get_point_position(0));
    combined.set(combined.size() - 1, guide->get_point_position(guide->get_point_count() - 1));
  }
  // The baked guide has closely spaced points, while the detour has much
  // longer segments. Merge locally straight runs so the transition corners
  // have enough space to round on both sides.
  Vector3Array controls;
  controls.push_back(combined[0]);
  for (int first = 0; first + 1 < combined.size();) {
    int last = first + 1;
    const Vector2 a(combined[first].x, combined[first].z);
    for (int candidate = last + 1; candidate < combined.size(); ++candidate) {
      const Vector2 b(combined[candidate].x, combined[candidate].z);
      if (a.distance_to(b) > 0.9f || !route_segment_clear(a, b, mountains, clearance)) break;
      bool follows_guide = true;
      for (int j = first + 1; j < candidate; ++j) {
        const Vector2 point(combined[j].x, combined[j].z);
        if (point_segment_distance_squared(point, a, b) > 0.035f * 0.035f) {
          follows_guide = false;
          break;
        }
      }
      if (!follows_guide) break;
      last = candidate;
    }
    controls.push_back(combined[last]);
    first = last;
  }
  combined = controls;
  Ref<Curve3D> routed;
  routed.instantiate();
  routed->set_up_vector_enabled(false);
  routed->set_bake_interval(std::min<real_t>(guide->get_bake_interval(), 0.025f));
  routed->add_point(combined[0]);
  // Round the detour corners over a wider distance than the mesh sampling
  // interval. Keep the river banks clear even when the bend cuts inward.
  const float bend_clearance = std::max(0.0f, clearance - 0.06f);
  for (int i = 1; i + 1 < combined.size(); ++i) {
    const Vector3 corner = combined[i];
    const auto incoming = (corner - combined[i - 1]).slide(up);
    const auto outgoing = (combined[i + 1] - corner).slide(up);
    const auto before = incoming.length();
    const auto after = outgoing.length();
    float trim = std::min({0.7f, static_cast<float>(before * 0.45f), static_cast<float>(after * 0.45f)});
    bool rounded = false;
    while (trim >= 0.025f) {
      const auto bend_entry = corner.lerp(combined[i - 1], trim / before);
      const auto bend_exit = corner.lerp(combined[i + 1], trim / after);
      constexpr int samples = 16;
      bool clear = true;
      auto previous_sample = bend_entry;
      for (int j = 1; j <= samples; ++j) {
        const auto t = static_cast<float>(j) / samples;
        const auto point = bend_entry.lerp(corner, t).lerp(corner.lerp(bend_exit, t), t);
        if (!route_segment_clear(Vector2(previous_sample.x, previous_sample.z), Vector2(point.x, point.z),
                                 mountains, bend_clearance)) {
          clear = false;
          break;
        }
        previous_sample = point;
      }
      if (clear) {
        routed->add_point(bend_entry, Vector3(), (corner - bend_entry) * (2.0f / 3.0f));
        routed->add_point(bend_exit, (corner - bend_exit) * (2.0f / 3.0f), Vector3());
        rounded = true;
        break;
      }
      trim *= 0.5f;
    }
    if (!rounded) routed->add_point(corner);
  }
  routed->add_point(combined[combined.size() - 1]);
  return routed;
}

void River::_clip_open_outlet(const Vector3& outlet) {
  Node3D* terrain = get_terrain();
  if (!_water || !terrain) return;
  Ref<Mesh> source_mesh = _water->get_mesh();
  ArrayMesh* source = Object::cast_to<ArrayMesh>(source_mesh.ptr());
  if (!source || source->get_surface_count() == 0 ||
      source->surface_get_primitive_type(0) != Mesh::PRIMITIVE_TRIANGLE_STRIP) return;
  Array arrays = source->surface_get_arrays(0);
  Vector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
  if (vertices.size() < 4) return;
#ifdef SOTA_GDEXTENSION
  Geometry2D* geometry = Geometry2D::get_singleton();
#endif
  const float diameter = terrain->call("get_diameter");
  const float clip_distance = diameter * 1.5f;
  Array tiles = terrain->call("get_biome_preview_tiles");
  std::vector<Vector2Array> outlines;
  std::vector<std::pair<Vector2, Vector2>> bounds;
  for (int i = 0; i < tiles.size(); ++i) {
    Array tile = tiles[i];
    if (tile.size() < 2) continue;
    Vector3Array corners = tile[1];
    if (corners.size() < 3) continue;
    Vector2Array outline;
    Vector2 minimum(std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity());
    Vector2 maximum(-std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity());
    for (int j = 0; j < corners.size(); ++j) {
      const Vector3 local = _water->to_local(terrain->to_global(corners[j]));
      const Vector2 point(local.x, local.z);
      outline.push_back(point);
      minimum.x = std::min(minimum.x, point.x);
      minimum.y = std::min(minimum.y, point.y);
      maximum.x = std::max(maximum.x, point.x);
      maximum.y = std::max(maximum.y, point.y);
    }
    const Vector3 center = _water->to_local(terrain->to_global((corners[0] + corners[3]) * 0.5f));
    if (Vector2(center.x - outlet.x, center.z - outlet.z).length() > clip_distance + diameter) continue;
    outlines.push_back(outline);
    bounds.emplace_back(minimum, maximum);
  }

  Vector3Array clipped;
  Vector3Array clipped_normals;
  Vector2Array clipped_uvs;
  const auto append_clipped_vertex = [&](const Vector3& vertex) {
    clipped.push_back(vertex);
    clipped_normals.push_back(up);
    clipped_uvs.push_back(Vector2(vertex.x, vertex.z));
  };
  for (int i = 0; i < vertices.size() - 2; ++i) {
    const int second_index = i % 2 ? i + 2 : i + 1;
    const int third_index = i % 2 ? i + 1 : i + 2;
    const Vector3 a = vertices[i];
    const Vector3 b = vertices[second_index];
    const Vector3 c = vertices[third_index];
    if (std::min({a.distance_to(outlet), b.distance_to(outlet), c.distance_to(outlet)}) > clip_distance) {
      append_clipped_vertex(a);
      append_clipped_vertex(b);
      append_clipped_vertex(c);
      continue;
    }
    Vector2Array triangle;
    triangle.push_back(Vector2(a.x, a.z));
    triangle.push_back(Vector2(b.x, b.z));
    triangle.push_back(Vector2(c.x, c.z));
    const Vector2 first_edge = triangle[1] - triangle[0];
    const Vector2 second_edge = triangle[2] - triangle[0];
    const float area = first_edge.cross(second_edge);
    if (std::abs(area) < 1e-8f) continue;
    Vector2 tri_min(std::min({triangle[0].x, triangle[1].x, triangle[2].x}),
                    std::min({triangle[0].y, triangle[1].y, triangle[2].y}));
    Vector2 tri_max(std::max({triangle[0].x, triangle[1].x, triangle[2].x}),
                    std::max({triangle[0].y, triangle[1].y, triangle[2].y}));
    for (size_t j = 0; j < outlines.size(); ++j) {
      if (bounds[j].second.x < tri_min.x || bounds[j].first.x > tri_max.x ||
          bounds[j].second.y < tri_min.y || bounds[j].first.y > tri_max.y) continue;
#ifdef SOTA_GDEXTENSION
      const auto intersections = geometry->intersect_polygons(triangle, outlines[j]);
#else
      const auto intersections = Geometry2D::intersect_polygons(triangle, outlines[j]);
#endif
      for (int polygon_index = 0; polygon_index < intersections.size(); ++polygon_index) {
        Vector2Array polygon = intersections[polygon_index];
#ifdef SOTA_GDEXTENSION
        IntArray indices = geometry->triangulate_polygon(polygon);
#else
        IntArray indices = Geometry2D::triangulate_polygon(polygon);
#endif
        for (int index = 0; index + 2 < indices.size(); index += 3) {
          Vector2 points[3] = {polygon[indices[index]], polygon[indices[index + 1]], polygon[indices[index + 2]]};
          if ((points[1] - points[0]).cross(points[2] - points[0]) * area < 0.0f) std::swap(points[1], points[2]);
          for (const Vector2& point : points) {
            const Vector2 offset = point - triangle[0];
            const float height = a.y + (b.y - a.y) * offset.cross(second_edge) / area +
                                 (c.y - a.y) * first_edge.cross(offset) / area;
            append_clipped_vertex(Vector3(point.x, height, point.y));
          }
        }
      }
    }
  }

  Ref<ArrayMesh> result;
  result.instantiate();
  if (!clipped.is_empty()) {
    Array result_arrays;
    result_arrays.resize(Mesh::ARRAY_MAX);
    result_arrays[Mesh::ARRAY_VERTEX] = clipped;
    result_arrays[Mesh::ARRAY_NORMAL] = clipped_normals;
    result_arrays[Mesh::ARRAY_TEX_UV] = clipped_uvs;
    result->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, result_arrays);
    Ref<Material> material = source->surface_get_material(0);
    if (material.is_valid()) result->surface_set_material(0, material);
  }
  _water->set_mesh(result);
}

void River::_project_channel_to_terrain() {
  Node3D* terrain = get_terrain();
  if (!terrain || !_water) return;
  Ref<Mesh> mesh = _water->get_mesh();
  if (mesh.is_null() || mesh->get_surface_count() == 0) return;
  Array arrays = mesh->surface_get_arrays(0);
  const Vector3Array strip = arrays[Mesh::ARRAY_VERTEX];
  const Array meshes = terrain->call("get_hex_meshes");
  const Array tiles = terrain->call("get_biome_preview_tiles");
  ERR_FAIL_COND_MSG(tiles.size() != meshes.size(), "River terrain tiles and meshes must have matching layouts.");
  const auto transform = _water->get_global_transform().affine_inverse() * terrain->get_global_transform();
  std::vector<Vector3Array> ground;
  ground.reserve(meshes.size());
  for (int i = 0; i < meshes.size(); ++i) {
    const Array preview = tiles[i];
    // Let the existing water surface take over at a river mouth.
    if (static_cast<int>(preview[0]) == static_cast<int>(Biome::WATER)) continue;
    const Ref<SotaMesh> tile = meshes[i];
    if (tile.is_valid()) ground.push_back(transform.xform(tile->get_vertices()));
  }
  const float diameter = terrain->call("get_diameter");
  const float lift = diameter * (downstream_river() ? 0.012f : 0.015f);
  _water->set_channel_triangles(project_river_ribbon(strip, ground, lift));
}

void River::refresh_channel() {
  _refresh_pending = false;
  if (!_water) _water = Object::cast_to<RiverMesh>(get_node_or_null(NodePath("Water")));
  if (!_water) return;
  auto guide = get_curve();
  if (guide.is_null() || guide->get_point_count() < 2) {
    _channel.unref();
    _water->set_channel({}, {});
    emit_signal("channel_updated");
    return;
  }

  // Editing the Path3D resource here would emit curve_changed during refresh.
  if (guide->is_up_vector_enabled()) {
    guide = guide->duplicate();
    guide->set_up_vector_enabled(false);
  }
  Ref<Curve3D> channel = guide;
  River* downstream = downstream_river();
  if (downstream) {
    const auto receiver = downstream->_channel;
    if (receiver.is_null() || receiver->get_baked_length() <= 0.0f) {
      _channel.unref();
      _water->set_channel({}, {});
      emit_signal("channel_updated");
      return;
    }
    channel = guide->duplicate();
    const float distance = receiver->get_baked_length() * _join_position;
    const auto mouth = to_local(downstream->to_global(receiver->sample_baked(distance)));
    const auto ahead = to_local(downstream->to_global(receiver->sample_baked(
        std::min(distance + 0.1f, receiver->get_baked_length()))));
    const auto last = channel->get_point_count() - 1;
    channel->set_point_position(last, mouth - up * tributary_elevation);
    channel->set_point_in(last, (mouth - ahead).normalized() * 0.27f);
  }

  // Use the squared authored outlet width as a proxy for each tributary's
  // discharge. The width grows smoothly as those contributions join the river.
  std::vector<std::pair<float, float>> tributaries;
  float total_contribution = 0.0f;
  for (int i = 0; i < get_child_count(); ++i) {
    const auto* tributary = Object::cast_to<River>(get_child(i));
    if (!tributary) continue;
    const float contribution = tributary->_outlet_width * tributary->_outlet_width;
    tributaries.emplace_back(tributary->_join_position, contribution);
    total_contribution += contribution;
  }
  const float widest_scale = _width_profile.is_valid() ? std::max(0.1f, _width_profile->get_max_value())
                                                       : 1.0f + width_variation;
  const float base_max_width = std::max(_inlet_width, _outlet_width);
  const float requested_max_width = std::sqrt(base_max_width * base_max_width + total_contribution) * widest_scale;
  Node3D* terrain = get_terrain();
  float maximum_width = terrain ? static_cast<float>(terrain->call("get_diameter")) * std::sqrt(3.0f) / 12.0f
                                : std::numeric_limits<float>::infinity();
  if (downstream && !downstream->_channel_widths.is_empty()) {
    // Tributaries stay subordinate to the actual receiving channel, including
    // its local width variation and any width limit inherited from its parent.
    const auto& receiving_widths = downstream->_channel_widths;
    const float index = _join_position * (receiving_widths.size() - 1);
    const int first = static_cast<int>(index);
    const int last = std::min(first + 1, static_cast<int>(receiving_widths.size() - 1));
    const float receiving_width = std::lerp(receiving_widths[first], receiving_widths[last], index - first);
    float largest_outlet = _outlet_width;
    for (int i = 0; i < downstream->get_child_count(); ++i) {
      const auto* sibling = Object::cast_to<River>(downstream->get_child(i));
      if (sibling) largest_outlet = std::max(largest_outlet, sibling->_outlet_width);
    }
    // Scale the cap by relative tributary size so small creeks remain distinct
    // even when several authored widths would otherwise hit the same limit.
    const float relative_width = 0.4f + 0.6f * _outlet_width / largest_outlet;
    maximum_width = std::min(maximum_width, receiving_width * 0.55f * relative_width);
  }
  const float width_scale = requested_max_width > 0.0f ? std::min(1.0f, maximum_width / requested_max_width) : 1.0f;
  const Ref<Curve3D> unsnapped_channel = channel;
  const float clearance = std::min(requested_max_width, maximum_width) * 0.5f + 0.12f;
  channel = _snap_channel_to_hex_edges(channel);
  const bool was_edge_aligned = channel != unsnapped_channel;
  channel = _route_around_mountains(channel, clearance);
  if (channel.is_null() && was_edge_aligned) {
    channel = _route_around_mountains(unsnapped_channel, clearance);
  }
  if (channel.is_null()) {
    _channel.unref();
    _water->set_channel({}, {});
    emit_signal("channel_updated");
    return;
  }
  const float length = channel->get_baked_length();
  if (length <= 0.0f) {
    _channel.unref();
    _water->set_channel({}, {});
    emit_signal("channel_updated");
    return;
  }
  const float spacing = downstream || channel != unsnapped_channel ? 0.035f : point_spacing;
  const int samples = std::max(2, static_cast<int>(std::ceil(length / spacing)));
  Vector3Array points;
  FloatArray widths;
  points.resize(samples + 1);
  widths.resize(samples + 1);
  const auto source = channel->get_point_position(0);
  const float wavelength = terrain ? std::max(0.5f, static_cast<float>(terrain->call("get_diameter")) * 2.4f)
                                   : 2.4f;
  const float phase = source.x * 2.1f + source.z * 1.7f;
  for (int i = 0; i <= samples; ++i) {
    const float progress = static_cast<float>(i) / samples;
    Vector3 center = channel->sample_baked(length * progress, channel == unsnapped_channel);
    if (i == 0) center = channel->get_point_position(0);
    if (i == samples) center = channel->get_point_position(channel->get_point_count() - 1);
    points.set(i, center);
    float multiplier = _width_profile.is_valid() ? std::max(0.1f, _width_profile->sample_baked(progress)) : 1.0f;
    if (_width_profile.is_null()) {
      // Blend broad and narrow reaches at two different wavelengths, fading
      // the variation at the source and outlet to preserve their proportions.
      const auto angle = 2.0f * PI * length * progress / wavelength;
      const auto wave = 0.7f * std::sin(angle + phase) + 0.3f * std::sin(angle * 0.57f - phase);
      const auto variation = downstream ? wave : 0.3f + 0.7f * wave;
      multiplier += width_variation * std::sin(PI * progress) * variation;
    }
    const float base_width = std::lerp(_inlet_width, _outlet_width, progress);
    float accumulated = base_width * base_width;
    for (const auto& [join, contribution] : tributaries) {
      const float blend = std::clamp((progress - join) * length / 0.6f, 0.0f, 1.0f);
      accumulated += contribution * blend * blend * (3.0f - 2.0f * blend);
    }
    float width = std::sqrt(accumulated) * multiplier;
    if (_open_outlet && !downstream) {
      width = std::max(width, _outlet_width * std::clamp((progress - 0.7f) / 0.2f, 0.0f, 1.0f));
    }
    width *= width_scale;
    if (downstream) {
      const float cap = std::min(1.0f, length * progress / cap_length);
      width *= std::sqrt(std::max(0.0f, 1.0f - (1.0f - cap) * (1.0f - cap)));
    }
    widths.set(i, std::clamp(width, std::min(0.001f, maximum_width), maximum_width));
  }
  FloatArray gaps;
  FloatArray gap_offsets;
  const float diameter = terrain ? static_cast<float>(terrain->call("get_diameter")) : 0.0f;
  if (!downstream && diameter > 0.0f) {
    std::vector<float> boundaries{0.0f, length};
    for (const auto& [join, contribution] : tributaries) boundaries.push_back(join * length);
    std::sort(boundaries.begin(), boundaries.end());
    int island_index = 0;

    // Keep islands between confluences and away from the head and mouth.
    for (size_t reach = 1; reach < boundaries.size(); ++reach) {
      const float reach_length = boundaries[reach] - boundaries[reach - 1];
      if (reach_length < diameter * 1.2f) continue;
      const int island_count = std::max(1, static_cast<int>(reach_length / (diameter * 2.8f)));
      const float interval = reach_length / island_count;
      for (int island = 0; island < island_count; ++island) {
        const float pattern = phase + reach * 2.3f + island * 4.7f;
        const float center = boundaries[reach - 1] + interval * (island + 0.5f + 0.1f * std::sin(pattern));
        const int center_index = static_cast<int>(std::round(center / length * samples));
        if (widths[center_index] < diameter * 0.065f) continue;
        // Alternate slender, bowed and S-shaped islands. Each still tapers
        // into the undivided river at both ends.
        const int shape_type = island_index++ % 3;
        const float bend = shape_type == 0 ? 0.08f : 0.5f;
        const float side = std::sin(pattern) < 0.0f ? -1.0f : 1.0f;
        const float half_length = std::min(interval * 0.34f, diameter * (shape_type == 1 ? 0.65f : 1.05f));
        const float gap_width = (shape_type == 0 ? 0.30f : 0.48f) + 0.06f * std::sin(pattern * 1.7f);
        const float start = center - half_length;
        const float end = center + half_length;
        if (gaps.is_empty()) {
          gaps.resize(samples + 1);
          gaps.fill(0.0f);
          gap_offsets.resize(samples + 1);
          gap_offsets.fill(0.0f);
        }
        for (int i = 1; i < samples; ++i) {
          const float distance = length * i / samples;
          if (distance <= start || distance >= end) continue;
          const float t = (distance - start) / (end - start);
          const float shape = std::sin(PI * t);
          const float envelope = shape * shape;
          gaps.set(i, gap_width * envelope);
          const float lateral_shape = shape_type == 2 ? std::sin(2.0f * PI * t) : side;
          gap_offsets.set(i, bend * envelope * lateral_shape);
          // Give curved splits a wider outer bank where the route has room.
          const float widening = shape_type == 0 ? 0.04f : 0.28f;
          widths.set(i, std::min(std::min(requested_max_width, maximum_width),
                                 widths[i] * (1.0f + widening * envelope)));
        }
      }
    }
  }
  _water->set_braided_channel(points, widths, gaps, gap_offsets);
  if (conforms_to_terrain()) {
    _project_channel_to_terrain();
  } else if (_open_outlet && !downstream) {
    _clip_open_outlet(points[samples]);
  }
  _channel_points = points;
  _channel_widths = widths;
  _channel = channel;
  emit_signal("channel_updated");
}

}  // namespace sota
