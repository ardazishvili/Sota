#include "ridge_impl/coastal_placement.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>

#include "tal/basis.h"
#include "tal/godot_string.h"
#include "tal/mesh.h"
#include "tal/mesh_arrays.h"
#include "tal/noise.h"
#include "tal/object.h"
#include "tal/random_number_generator.h"
#include "tal/tmath.h"
#include "tal/transform3d.h"
#include "tal/vector2i.h"
#include "tal/vector4.h"

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/classes/geometry3d.hpp"
using godot::Quaternion;
#else
#include "core/math/geometry_3d.h"
#endif

namespace sota {
namespace {

const Vector3 up(0, 1, 0);
const Vector3 one(1, 1, 1);
constexpr double infinity = std::numeric_limits<double>::infinity();

Vector2 xz(Vector3 point) { return Vector2(point.x, point.z); }

template <typename Visit>
void visit_triangles(const Dictionary& surfaces, Visit visit) {
  const Array tiles = surfaces.values();
  for (int tile = 0; tile < tiles.size(); ++tile) {
    const Array arrays = tiles[tile];
    if (arrays.size() <= Mesh::ARRAY_TEX_UV2) continue;
    const Vector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
    const Vector2Array uv = arrays[Mesh::ARRAY_TEX_UV];
    const Vector2Array rock = arrays[Mesh::ARRAY_TEX_UV2];
    if (uv.size() != vertices.size() || rock.size() != vertices.size()) continue;
    for (int i = 0; i + 2 < vertices.size(); i += 3) {
      const Vector3 a = vertices[i], b = vertices[i + 1], c = vertices[i + 2];
      const Vector2 beach = (uv[i] + uv[i + 1] + uv[i + 2]) / 3.0;
      visit((a + b + c) / 3.0, (c - a).cross(b - a).normalized(), beach, uv[i].x, rock[i].x);
    }
  }
}

// A sparse grid keeps spacing checks local across tile edges.
bool reserve(Dictionary& grid, Vector2 point, double gap) {
  const Vector2i cell((point / gap).floor());
  for (int x = -1; x <= 1; ++x) {
    for (int y = -1; y <= 1; ++y) {
      const Vector2i key = cell + Vector2i(x, y);
      if (grid.has(key) && point.distance_squared_to(grid[key]) < gap * gap) return false;
    }
  }
  if (grid.has(cell)) return false;
  grid[cell] = point;
  return true;
}

std::optional<Vector3> ray_hit(Vector3 origin, Vector3 a, Vector3 b, Vector3 c) {
#ifdef SOTA_GDEXTENSION
  const Variant hit = godot::Geometry3D::get_singleton()->ray_intersects_triangle(origin, -up, a, b, c);
  if (hit.get_type() != Variant::NIL) return static_cast<Vector3>(hit);
#else
  Vector3 hit;
  if (Geometry3D::ray_intersects_triangle(origin, -up, a, b, c, &hit)) return hit;
#endif
  return std::nullopt;
}

std::optional<Vector3> keel_contact(const Dictionary& surfaces, Vector2 contact) {
  const Vector3 ray(contact.x, 3.0, contact.y);
  const Array tiles = surfaces.keys();
  for (int tile = 0; tile < tiles.size(); ++tile) {
    auto* instance = Object::cast_to<MeshInstance3D>(static_cast<Object*>(tiles[tile]));
    if (!instance || instance->get_mesh().is_null()) continue;
    if (!instance->get_mesh()->get_aabb().intersects_segment(ray, ray - up * 5.0)) continue;
    const Array arrays = surfaces[tiles[tile]];
    if (arrays.is_empty()) continue;
    const Vector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
    for (int i = 0; i + 2 < vertices.size(); i += 3) {
      const auto hit = ray_hit(ray, vertices[i], vertices[i + 1], vertices[i + 2]);
      if (hit) return hit;
    }
  }
  return std::nullopt;
}

}  // namespace

Array CoastalPlacement::palms(const Dictionary& surfaces, int64_t seed, const Vector2Array& centers, double radius,
                              double palm_scale, Vector3 terrain_scale) const {
  // Centroids stay on the rendered plane even where terrain has been displaced.
  Vector3Array sites;
  visit_triangles(surfaces, [&](Vector3 base, Vector3 normal, Vector2 beach, double first_u, double rock) {
    const double margin = beach.x - beach.y;
    if (rock <= 0.25 && first_u >= 0.4 && first_u <= 1.85 && margin >= 0.15 && margin <= 0.93 &&
        std::abs(normal.y) >= 0.92) {
      sites.append(base);
    }
  });

  Ref<RandomNumberGenerator> rng;
  rng.instantiate();
  rng->set_seed(seed);
  Array transforms;
  Vector2Array planted;
  const double spacing = 0.68 * radius;
  for (int group = 0; group < centers.size(); ++group) {
    for (int i = 0; i < 3; ++i) {
      const double x = rng->randf_range(-0.6, 0.6);
      const double y = rng->randf_range(-0.4, 0.4);
      const Vector2 target = centers[group] + Vector2(x, y) * radius;
      double best = 1.45;
      int found = -1;
      for (int j = 0; j < sites.size(); ++j) {
        const Vector2 p = xz(sites[j]);
        const double score = p.distance_squared_to(target);
        if (score >= best) continue;
        bool clear = true;
        for (int k = 0; k < planted.size(); ++k) {
          if (p.distance_squared_to(planted[k]) < spacing * spacing) {
            clear = false;
            break;
          }
        }
        if (clear) {
          best = score;
          found = j;
        }
      }
      if (found < 0) continue;
      const Basis rotation(up, rng->randf_range(-std::numbers::pi, 0.0));
      const Vector3 scale = one * palm_scale * rng->randf_range(0.79, 1.04) / terrain_scale;
      transforms.append(Transform3D(rotation.scaled_local(scale), sites[found]));
      planted.append(xz(sites[found]));
    }
  }
  return transforms;
}

Dictionary CoastalPlacement::vegetation(const Dictionary& surfaces, int64_t seed, double level,
                                        const Vector3Array& palms, Vector3 terrain_scale, const Dictionary& variants,
                                        const Ref<CoastalProfile>& profile) const {
  Ref<RandomNumberGenerator> rng;
  rng.instantiate();
  ERR_FAIL_COND_V(profile.is_null(), Dictionary());
  rng->set_seed(seed + 751);
  Ref<FastNoiseLite> groves, patches;
  groves.instantiate();
  groves->set_seed(seed);
  groves->set_frequency(0.63);
  groves->set_fractal_octaves(3);
  patches.instantiate();
  patches->set_seed(seed + 29);
  patches->set_frequency(2.8);

  Dictionary placements;
  const Array kinds = variants.keys();
  for (int i = 0; i < kinds.size(); ++i) {
    const String kind = kinds[i];
    const int count = variants[kind];
    for (int j = 0; j < count; ++j) placements[kind + String::num_int64(j)] = Array();
  }
  auto plant = [&](const String& kind, Vector3 base, double size, Vector3 normal = up) {
    const int count = variants.get(kind, 0);
    if (count <= 0) return;
    const String id = kind + String::num_int64(rng->randi_range(0, count - 1));
    const Basis yaw(up, rng->randf_range(-std::numbers::pi, std::numbers::pi));
    const Basis rotation = Basis(Quaternion(up, normal)) * yaw;
    const double scale = size * rng->randf_range(0.78, 1.22);
    Array batch = placements[id];
    batch.append(Transform3D(rotation.scaled(one * scale / terrain_scale), base));
  };

  Dictionary canopy, understory, tufts, fallen;
  for (int i = 0; i < palms.size(); ++i) reserve(canopy, xz(palms[i]), 0.31);
  visit_triangles(surfaces, [&](Vector3 base, Vector3 normal, Vector2 beach, double, double rock) {
    if (base.y <= level || std::abs(normal.y) < 0.87) return;
    const Vector2 p = xz(base);
    const double margin = beach.x - beach.y;
    if (beach.x > 0.24 && rock < 0.2 && margin >= -0.20 && margin <= 0.34) {
      if (margin >= -0.035 && patches->get_noise_2dv(p) > 0.08 && reserve(tufts, p, 0.075)) {
        plant("Grass", base, 1.0);
      } else if (margin <= 0.12 && std::abs(normal.y) > 0.98) {
        // Keep litter at the back of the playa close to a palm group.
        for (int i = 0; i < palms.size(); ++i) {
          if (base.distance_squared_to(palms[i]) < 0.42 && reserve(fallen, p, 0.83)) {
            const Vector3 slope = (normal * std::copysign(1.0, normal.y) / terrain_scale).normalized();
            plant("Frond", base, 0.72, slope);
            break;
          }
        }
      }
    }
    if (beach.x < 0.33) {
      if (beach.x > 0.14 && beach.y < 0.36 && rock < 0.15 && rng->randf() < 0.19 && profile->sheltered(p) &&
          reserve(canopy, p, 0.31)) {
        plant("Mangrove", base, 1.0);
      }
      return;
    }
    if (margin < 0.12 || (beach.x < 0.84 && rock > 0.35)) return;
    const double cover = Math::smoothstep(-0.19, 0.31, static_cast<double>(groves->get_noise_2dv(p)));
    const double inland = Math::smoothstep(0.35, 1.20, margin);
    if (rng->randf() < 0.25 * cover * inland && reserve(canopy, p, 0.31)) {
      plant("Tree", base, 0.49 + cover * 0.26 + inland * 0.17);
    } else if (rng->randf() < 0.18 * cover * Math::smoothstep(0.12, 0.55, margin) && reserve(understory, p, 0.15)) {
      plant(rng->randf() < 0.32 ? "Banana" : "Shrub", base, 1.0);
    }
  });
  return placements;
}

Vector2 CoastalPlacement::moor_boat(Vector2 fallback, int rings, const Ref<CoastalWater>& ocean,
                                    const Ref<CoastalProfile>& coast) const {
  if (coast.is_null() || ocean.is_null() || coast->curves().is_empty() || coast->segments(0).is_null()) return fallback;
  const Ref<Curve2D> curve = coast->curves()[0];
  const auto runs = coast->segments(0)->get_runs();
  const double diameter = coast->tile_diameter();
  const auto& water = ocean->water_arrays();
  const auto& sources = ocean->water_sources();
  if (water.size() <= Mesh::ARRAY_TEX_UV) return fallback;
  const Vector3Array vertices = water[Mesh::ARRAY_VERTEX];
  const Vector2Array depths = water[Mesh::ARRAY_TEX_UV];
  if (vertices.size() != sources.size() || vertices.size() != depths.size()) return fallback;

  // The mainland is open, so segment offsets start at the first point.
  double shortest = infinity;
  Vector2 target = fallback;
  for (int i = 0; i < runs.size(); ++i) {
    const Dictionary run = runs[i];
    const double length = run["length"];
    if (!static_cast<bool>(run["rock"]) && length < shortest) {
      shortest = length;
      target = curve->sample_baked((double(run["start"]) + 0.5 * length) * diameter);
    }
  }

  // Stay outside the breaker band and leave room for the hull at the map edge.
  double best = infinity;
  Vector2 mooring = fallback;
  for (int i = 0; i < vertices.size(); ++i) {
    if (sources[i] != i || depths[i].y < 0.78 || depths[i].y > 1.15) continue;
    const Vector2 point = xz(vertices[i]);
    double score = point.distance_squared_to(target);
    if (score >= best) continue;
    const double r = point.y / 0.75 - rings;
    const double q = point.x / (std::sqrt(3.0) * 0.5) - rings - 0.5 * r;
    if (std::max({std::abs(q), std::abs(r), std::abs(q + r)}) > rings - 0.25) continue;
    const Vector3 profile = coast->mainland(curve->get_closest_point(point));
    score += 2.0 * profile.y;
    if (score < best) {
      best = score;
      mooring = point;
    }
  }
  return mooring;
}

Dictionary CoastalPlacement::beach_boat(const Dictionary& surfaces, Vector2 mooring, double level,
                                        Vector3 terrain_scale, const Ref<CoastalProfile>& coast) const {
  if (coast.is_null() || coast->curves().is_empty()) return {};
  const Ref<Curve2D> curve = coast->curves()[0];
  const auto water_side = coast->sides()[0];
  const Vector2 first = curve->get_point_position(0);
  const Vector2 normal = (curve->get_point_position(1) - first).orthogonal();
  const double facing = normal.dot(water_side - first);
  const double inland = facing > 0 ? -1.0 : facing < 0 ? 1.0 : 0.0;
  auto profile = [&](double t) -> Vector3 { return coast->mainland(curve->sample_baked(t)); };

  // Favor broad, straight sand away from the mooring and the map edges.
  double best = -infinity;
  Vector2 landing, bow;
  const int end = int(std::floor(curve->get_baked_length() / 0.1)) - 5;
  for (int i = 5; i < end; ++i) {
    const double t = i * 0.1;
    const Vector2 point = curve->sample_baked(t);
    const Vector3 beach = coast->mainland(point);
    const double distance = point.distance_to(mooring);
    if (beach.x < 0.23 || beach.y > 0.05 || distance < 1.0) continue;
    // Allow room for the angled approach on either side of the landing.
    if (profile(t - 0.44).y > 0.06 || profile(t + 0.44).y > 0.06) continue;
    const Vector2 chord = curve->sample_baked(t + 0.33) - curve->sample_baked(t - 0.33);
    if (chord.length() < 0.60) continue;
    const double score = beach.x + 2.0 * chord.length() + 0.12 * std::min(distance, 4.5);
    if (score > best) {
      best = score;
      landing = point;
      bow = (chord.normalized().orthogonal() * inland).rotated(-0.54);
    }
  }
  if (best == -infinity) return {};

  // Rest the forward keel on a rendered triangle, compensating for vertical scale.
  const auto hit = keel_contact(surfaces, landing + bow * 0.16);
  if (!hit) return {};
  const double rise = (hit->y - level) * terrain_scale.y;
  // The keel sits 0.028 below the centerline and the stern stays 0.014 above still water.
  const double pitch = (rise + 0.028 - 0.014) / (0.16 + 0.25);
  const Vector3 forward = Vector3(bow.x, pitch, bow.y).normalized();
  const Vector3 side = forward.cross(up).normalized();
  const Basis basis(forward, side.cross(forward), side);
  const double height = 0.014 + 0.25 * forward.y;
  const Vector3 position(landing.x, level + height / terrain_scale.y, landing.y);
  Dictionary result;
  result["transform"] = Transform3D(basis.scaled(one / terrain_scale), position);
  result["landing"] = Vector4(landing.x, landing.y, bow.x, bow.y);
  return result;
}

void CoastalPlacement::_bind_methods() {
  ClassDB::bind_method(D_METHOD("palms", "surfaces", "seed", "centers", "radius", "palm_scale", "terrain_scale"),
                       &CoastalPlacement::palms);
  ClassDB::bind_method(
      D_METHOD("vegetation", "surfaces", "seed", "level", "palms", "terrain_scale", "variants", "profile"),
      &CoastalPlacement::vegetation);
  ClassDB::bind_method(D_METHOD("moor_boat", "fallback", "rings", "water", "coast"), &CoastalPlacement::moor_boat);
  ClassDB::bind_method(D_METHOD("beach_boat", "surfaces", "mooring", "level", "terrain_scale", "coast"),
                       &CoastalPlacement::beach_boat);
}

}  // namespace sota
