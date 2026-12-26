#include "ridge_impl/coastal_profile.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "ridge_impl/sota_shoreline.h"
#include "tal/random_number_generator.h"
#include "tal/tmath.h"

namespace sota {

void CoastalProfile::setup(const Array& p_paths, const Dictionary& banks, const Vector2Array& water_centers,
                           double p_level, double p_diameter, int p_divisions) {
  ERR_FAIL_COND(p_diameter <= 0 || p_divisions < 1 || p_paths.is_empty() || water_centers.is_empty());
  ++outline_revision;
  paths = p_paths.duplicate();
  level = p_level;
  diameter = p_diameter;
  divisions = p_divisions;
  centers = water_centers;
  coasts.clear();
  Dictionary unique;
  const Array groups = banks.values();
  for (int i = 0; i < groups.size(); ++i) {
    const Vector3Array vertices = groups[i];
    for (int j = 0; j < vertices.size(); ++j) {
      auto v = vertices[j];
      if (v.y > level) unique[SotaShoreline::key(v)] = v;
    }
  }
  tops.clear();
  const Array values = unique.values();
  for (int i = 0; i < values.size(); ++i) tops.append(values[i]);
}

void CoastalProfile::authored(int p_mode, double p_height, const Vector4Array& p_beaches, Vector3 p_widths,
                              Vector3 p_axis, Vector2 p_taper) {
  ERR_FAIL_COND(p_beaches.size() != 2);
  coasts.clear();
  generated = false;
  mode = p_mode;
  cliff_height = p_height;
  beaches = p_beaches;
  widths = p_widths;
  axis = p_axis;
  taper = p_taper;
}

void CoastalProfile::procedural(int64_t p_seed, Vector2 p_playa, Vector2 p_cliff, Vector2 p_width, Vector2 p_height,
                                double p_transition) {
  ERR_FAIL_COND(p_playa.x <= 0 || p_cliff.x <= 0 || p_playa.x > p_playa.y || p_cliff.x > p_cliff.y);
  coasts.clear();
  generated = true;
  seed = p_seed;
  playa = p_playa;
  cliff = p_cliff;
  width = p_width;
  height = p_height;
  transition = p_transition;
}

bool CoastalProfile::rebuild(double displacement) {
  ERR_FAIL_COND_V(paths.is_empty() || (!generated && beaches.size() != 2), false);
  coasts.clear();
  if (this->displacement != displacement) ++outline_revision;
  this->displacement = displacement;
  ++revision;
  mapping = Dictionary();
  strip.clear();
  bool fallback = false;
  for (int i = 0; i < paths.size(); ++i) {
    const Vector2Array path = paths[i];
    ERR_FAIL_COND_V(path.size() < 2, false);
    auto& coast = coasts.emplace_back();
    coast.closed = path[0] == path[path.size() - 1];
    coast.curve.instantiate();
    const auto points = SotaShoreline::sample_coast(path, divisions, displacement, mapping);
    for (int j = 0; j < points.size(); ++j) coast.curve->add_point(points[j]);
    const Vector2 midpoint = (path[0] + path[1]) * 0.5;
    coast.side = centers[0];
    for (int j = 1; j < centers.size(); ++j) {
      if (midpoint.distance_squared_to(centers[j]) < midpoint.distance_squared_to(coast.side)) coast.side = centers[j];
    }
    if (generated) {
      sample_segments(coast);
      fallback |= coast.segments->get_fallback();
    }
    strip.append_array(SotaShoreline::slope(points, level, coast.side));
  }
  return fallback;
}

void CoastalProfile::sample_segments(Coast& coast) const {
  coast.segments.instantiate();
  const double length = coast.curve->get_baked_length() / diameter;
  const int count = std::max(1, static_cast<int>(std::ceil(length * 6)));
  FloatArray scores;
  for (int i = 0; i < count; ++i) scores.append(exposure(coast, (i + 0.5) * length / count));
  coast.segments->generate(length, coast.closed, seed, playa, cliff, width, height, transition, scores,
                           exposure(coast, length * 0.5));
  const int steps = std::max(1, static_cast<int>(std::ceil(length * 12)));
  const int count_with_end = coast.closed ? steps : steps + 1;
  for (int i = 0; i < count_with_end; ++i) {
    const double offset = i * length / steps;
    coast.samples.append(coast.curve->sample_baked(offset * diameter));
    coast.sections.append(coast.segments->sample(offset));
  }
}

// Compare the coast to a chord spanning two tiles. Exposed bends and steep banks favor cliffs.
double CoastalProfile::exposure(const Coast& coast, double offset) const {
  const auto& curve = coast.curve;
  const double length = curve->get_baked_length();
  const double t = offset * diameter;
  const double radius = std::min(diameter, coast.closed ? length * 0.25 : std::min(t, length - t));
  const auto point = curve->sample_baked(t);
  const auto a = curve->sample_baked(coast.closed ? Math::fposmod(t - radius, length) : t - radius);
  const auto b = curve->sample_baked(coast.closed ? Math::fposmod(t + radius, length) : t + radius);
  const auto first = curve->get_point_position(0);
  const auto facing = (curve->get_point_position(1) - first).orthogonal().dot(coast.side - first);
  const auto outward = (b - a).normalized().orthogonal() * ((facing > 0) - (facing < 0));
  const double bend = (point - (a + b) * 0.5).dot(outward) / diameter;
  double best = std::numeric_limits<double>::infinity(), rise = 0;
  for (int i = 0; i < tops.size(); ++i) {
    const auto top = tops[i];
    const double d = point.distance_squared_to(Vector2(top.x, top.z));
    if (d < best) {
      best = d;
      rise = (top.y - level) / diameter;
    }
  }
  return std::clamp(bend * 2.5 + rise - 0.36, -1.0, 1.0);
}

CoastalProfile::Location CoastalProfile::nearest(Vector2 p) const {
  Location result{};
  double best = std::numeric_limits<double>::infinity();
  for (const auto& coast : coasts) {
    const auto q = coast.curve->get_closest_point(p);
    const double d = p.distance_squared_to(q);
    if (d < best) {
      result = {&coast, q};
      best = d;
    }
  }
  return result;
}

Vector3 CoastalProfile::section(const Coast& coast, Vector2 p, double distance) const {
  if (!generated) {
    auto band = [&](Vector4 limits) {
      return Math::smoothstep(limits.x, limits.y, p.x) * (1.0 - Math::smoothstep(limits.z, limits.w, p.x));
    };
    const double beach = widths.x + widths.y * band(beaches[0]) + widths.z * band(beaches[1]);
    const double ridge = axis.x + axis.z * (p.y - axis.y);
    const double rock = mode == 0   ? 0
                        : mode == 1 ? 1
                                    : 1 - Math::smoothstep(static_cast<double>(taper.x), static_cast<double>(taper.y),
                                                           std::abs(p.x - ridge));
    return Vector3(beach, rock, cliff_height);
  }
  Vector3 value = coast.segments->sample(coast.curve->get_closest_offset(p) / diameter);
  // Smooth the switch between opposite banks inland without blurring the wet lip.
  if (distance > 0 && distance < std::max(0.94, width.y * diameter + 0.36)) {
    const double radius = 1.65 * distance + 0.12 * diameter;
    Vector3 weighted;
    double total = 0;
    for (int i = 0; i < coast.samples.size(); ++i) {
      const double d2 = p.distance_squared_to(coast.samples[i]);
      if (d2 >= radius * radius) continue;
      const double weight = 1 - d2 / (radius * radius);
      weighted += coast.sections[i] * weight * weight;
      total += weight * weight;
    }
    if (total > 0) value = value.lerp(weighted / total, Math::smoothstep(0.0, 0.22 * diameter, distance));
  }
  value.x *= diameter;
  return value;
}

Vector2 CoastalProfile::ground_offset() const {
  if (!generated || seed == 202) return {};
  Ref<RandomNumberGenerator> rng;
  rng.instantiate();
  rng->set_seed(seed);
  const auto x = rng->randf();
  return Vector2(x, rng->randf()) * 32;
}

Vector3 CoastalProfile::shore(Vector2 p) const {
  const auto loc = nearest(p);
  return loc.coast ? section(*loc.coast, p) : Vector3();
}

Vector3 CoastalProfile::mainland(Vector2 p) const { return coasts.empty() ? Vector3() : section(coasts.front(), p); }

Vector2 CoastalProfile::closest(Vector2 p) const { return nearest(p).point; }

Vector4 CoastalProfile::land(Vector2 p) const {
  const auto loc = nearest(p);
  if (!loc.coast) return {};
  const double distance = p.distance_to(loc.point);
  const auto value = section(*loc.coast, p, distance);
  return Vector4(value.x, value.y, value.z, distance);
}

bool CoastalProfile::sheltered(Vector2 p) const {
  const auto loc = nearest(p);
  return loc.coast && exposure(*loc.coast, loc.coast->curve->get_closest_offset(p) / diameter) < -0.22;
}

Array CoastalProfile::curves() const {
  Array result;
  for (const auto& coast : coasts) result.push_back(coast.curve);
  return result;
}

Vector2Array CoastalProfile::sides() const {
  Vector2Array result;
  for (const auto& coast : coasts) result.append(coast.side);
  return result;
}

Ref<CoastalSegments> CoastalProfile::segments(int index) const {
  ERR_FAIL_INDEX_V(index, static_cast<int>(coasts.size()), Ref<CoastalSegments>());
  return coasts[index].segments;
}

void CoastalProfile::_bind_methods() {
  ClassDB::bind_method(D_METHOD("setup", "paths", "banks", "water_centers", "level", "diameter", "divisions"),
                       &CoastalProfile::setup);
  ClassDB::bind_method(D_METHOD("authored", "mode", "height", "beaches", "widths", "axis", "taper"),
                       &CoastalProfile::authored);
  ClassDB::bind_method(D_METHOD("procedural", "seed", "playa", "cliff", "width", "height", "transition"),
                       &CoastalProfile::procedural);
  ClassDB::bind_method(D_METHOD("rebuild", "displacement"), &CoastalProfile::rebuild);
  ClassDB::bind_method(D_METHOD("targets"), &CoastalProfile::targets);
  ClassDB::bind_method(D_METHOD("slopes"), &CoastalProfile::slopes);
  ClassDB::bind_method(D_METHOD("curves"), &CoastalProfile::curves);
  ClassDB::bind_method(D_METHOD("sides"), &CoastalProfile::sides);
  ClassDB::bind_method(D_METHOD("segments", "index"), &CoastalProfile::segments);
  ClassDB::bind_method(D_METHOD("shore", "point"), &CoastalProfile::shore);
  ClassDB::bind_method(D_METHOD("ground_offset"), &CoastalProfile::ground_offset);
  ClassDB::bind_method(D_METHOD("land", "point"), &CoastalProfile::land);
  ClassDB::bind_method(D_METHOD("closest", "point"), &CoastalProfile::closest);
  ClassDB::bind_method(D_METHOD("sheltered", "point"), &CoastalProfile::sheltered);
}
}  // namespace sota
