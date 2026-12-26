#include "ridge_impl/terrain_sites.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "tal/basis.h"
#include "tal/tmath.h"

namespace sota {
namespace {

constexpr float site_clearance = 0.245f;
constexpr float trail_clearance = 0.066f;
constexpr float plant_margin = 0.26f;

Vector2 xz(Vector3 point) { return Vector2(point.x, point.z); }

Vector2 closest_on_segment(Vector2 point, Vector2 start, Vector2 end) {
  const Vector2 direction = end - start;
  const auto length_squared = direction.length_squared();
  if (length_squared == 0) return start;
  const auto t = (point - start).dot(direction) / length_squared;
  if (t <= 0) return start;
  if (t >= 1) return end;
  return start + direction * t;
}

}  // namespace

void TerrainSites::_bind_methods() {
  ClassDB::bind_method(D_METHOD("setup", "sites", "paths", "origin", "extent"), &TerrainSites::setup);
  ClassDB::bind_method(D_METHOD("grade", "samples", "vertical_factor"), &TerrainSites::grade);
  ClassDB::bind_method(D_METHOD("paint", "field"), &TerrainSites::paint);
  ClassDB::bind_method(D_METHOD("clear_sites", "groups"), &TerrainSites::clear_sites);
  ClassDB::bind_method(D_METHOD("bridge_transform", "channel", "hint", "deck_height"),
      &TerrainSites::bridge_transform);
}

void TerrainSites::setup(const Vector3Array& sites, const Array& paths, Vector2 origin, float extent) {
  _sites = sites;
  _segments.clear();
  _origin = origin;
  _extent = extent;

  const float infinity = std::numeric_limits<float>::infinity();
  _minimum = Vector2(infinity, infinity);
  _maximum = Vector2(-infinity, -infinity);
  const auto include = [this](Vector2 point) {
    _minimum = _minimum.min(point);
    _maximum = _maximum.max(point);
  };
  for (int i = 0; i < _sites.size(); ++i) include(xz(_sites[i]));
  for (int i = 0; i < paths.size(); ++i) {
    if (paths[i].get_type() != Variant::PACKED_VECTOR2_ARRAY) continue;
    const Vector2Array path = paths[i];
    for (int j = 1; j < path.size(); ++j) {
      _segments.push_back({path[j - 1], path[j]});
      include(path[j - 1]);
      include(path[j]);
    }
  }
}

bool TerrainSites::in_bounds(Vector2 point, float radius) const {
  const Vector2 margin(radius, radius);
  const Vector2 lower = _minimum - margin;
  const Vector2 upper = _maximum + margin;
  return point.x >= lower.x && point.x <= upper.x && point.y >= lower.y && point.y <= upper.y;
}

float TerrainSites::trail_distance(Vector2 point) const {
  float nearest = std::numeric_limits<float>::infinity();
  for (const auto& segment : _segments) {
    const Vector2 closest = closest_on_segment(point, segment.start, segment.end);
    nearest = std::min(nearest, static_cast<float>(point.distance_squared_to(closest)));
  }
  return std::sqrt(nearest);
}

Vector4Array TerrainSites::grade(const Vector4Array& samples, float vertical_factor) const {
  if (_sites.is_empty() || vertical_factor == 0.0f) return samples;
  Vector4Array graded = samples;
  const Vector3 portal = _sites[0];
  for (int i = 0; i < samples.size(); ++i) {
    Vector4 sample = samples[i];
    const Vector2 point(sample.x, sample.y);
    if (!in_bounds(point, site_clearance)) continue;

    // The apron extends along the rails, leaving the rock behind the portal intact.
    const Vector2 delta = point - xz(portal);
    const float apron = std::max<float>(std::abs(delta.x), std::abs(delta.y - 0.135f) - 0.08f);
    const float height = sample.z * vertical_factor;
    if (apron < 0.19f) {
      const float weight = Math::smoothstep(0.095f, 0.19f, apron);
      sample.z = Math::lerp(static_cast<float>(portal.y), height, weight) / vertical_factor;
      graded.set(i, sample);
      continue;
    }
    for (int j = 1; j < _sites.size(); ++j) {
      const Vector3 site = _sites[j];
      const float distance = point.distance_to(xz(site));
      if (distance < 0.24f) {
        const float weight = Math::smoothstep(0.15f, 0.24f, distance);
        sample.z = Math::lerp(static_cast<float>(site.y), height, weight) / vertical_factor;
        graded.set(i, sample);
        break;
      }
    }
  }
  return graded;
}

void TerrainSites::paint(const Ref<Image>& field) const {
  if (field.is_null() || field->is_empty() || _extent <= 0.0f) return;
  const int width = field->get_width();
  const int height = field->get_height();
  const Vector2 pixel_size(_extent / width, _extent / height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const Vector2 point = _origin + Vector2(x + 0.5f, y + 0.5f) * pixel_size;
      if (!in_bounds(point, site_clearance)) continue;
      float mask = 1.0f - Math::smoothstep(0.015f, 0.095f, trail_distance(point));
      for (int i = 0; i < _sites.size(); ++i) {
        const float distance = point.distance_to(xz(_sites[i]));
        mask = std::max(mask, 0.9f * (1.0f - Math::smoothstep(0.115f, 0.24f, distance)));
      }
      auto color = field->get_pixel(x, y);
      color.a = mask;
      field->set_pixel(x, y, color);
    }
  }
}

bool TerrainSites::clear_of_road(const Transform3D& item) const {
  const Vector2 point = xz(item.origin);
  const float clearance = trail_clearance + plant_margin * item.basis.get_column(0).length();
  if (!in_bounds(point, std::max(site_clearance, clearance))) return true;
  for (int i = 0; i < _sites.size(); ++i) {
    if (point.distance_to(xz(_sites[i])) < site_clearance) return false;
  }
  return trail_distance(point) > clearance;
}

Dictionary TerrainSites::clear_sites(const Dictionary& groups) const {
  Dictionary filtered = groups.duplicate();
  const Array keys = groups.keys();
  for (int i = 0; i < keys.size(); ++i) {
    if (groups[keys[i]].get_type() != Variant::ARRAY) continue;
    const Array items = groups[keys[i]];
    Array kept = items.duplicate();
    kept.clear();
    for (int j = 0; j < items.size(); ++j) {
      if (items[j].get_type() != Variant::TRANSFORM3D || clear_of_road(items[j])) kept.push_back(items[j]);
    }
    filtered[keys[i]] = kept;
  }
  return filtered;
}

Transform3D TerrainSites::bridge_transform(const Ref<Curve3D>& channel, Vector3 hint, float deck_height) const {
  if (channel.is_null() || channel->get_point_count() == 0) return Transform3D();
  const float offset = channel->get_closest_offset(hint);
  const Vector3 crossing = channel->sample_baked(offset);
  const Vector3 tangent = channel->sample_baked(offset + 0.04f) - channel->sample_baked(offset - 0.04f);
  const Vector2 across = Vector2(-tangent.z, tangent.x).normalized();
  const float yaw = std::atan2(across.x, across.y);
  return Transform3D(Basis(Vector3(0, 1, 0), yaw), Vector3(crossing.x, deck_height, crossing.z));
}

}  // namespace sota
