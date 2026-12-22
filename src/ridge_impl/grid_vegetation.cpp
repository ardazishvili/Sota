#include "ridge_impl/grid_vegetation.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include "tal/arrays.h"
#include "tal/godot_core.h"
#include "tal/reference.h"
#include "tal/vector2.h"
#include "tal/vector3.h"
#ifdef SOTA_GDEXTENSION
#include "godot_cpp/classes/geometry2d.hpp"
#include "godot_cpp/classes/geometry3d.hpp"
#include "godot_cpp/classes/random_number_generator.hpp"
using RandomNumberGenerator = godot::RandomNumberGenerator;
#else
#include "core/math/geometry_2d.h"
#include "core/math/geometry_3d.h"
#include "core/math/random_number_generator.h"
#endif

namespace sota {
namespace {

Vector3 native(const geometry::Point& p) { return Vector3(p.x, p.y, p.z); }
geometry::Point portable(const Vector3& p) { return {p.x, p.y, p.z}; }
Vector2 xz(const Vector3& p) { return Vector2(p.x, p.z); }

// Use the same geometry operations as the original Godot placement script.
bool inside_polygon(Vector2 point, const Vector2Array& triangle) {
#ifdef SOTA_GDEXTENSION
  return godot::Geometry2D::get_singleton()->is_point_in_polygon(point, triangle);
#else
  return Geometry2D::is_point_in_polygon(point, triangle);
#endif
}

Vector2 closest_on_segment(Vector2 point, Vector2 a, Vector2 b) {
#ifdef SOTA_GDEXTENSION
  return godot::Geometry2D::get_singleton()->get_closest_point_to_segment(point, a, b);
#else
  const Vector2 segment[]{a, b};
  return Geometry2D::get_closest_point_to_segment(point, segment);
#endif
}

std::optional<Vector3> ray_hit(Vector3 origin, Vector3 a, Vector3 b, Vector3 c) {
  const Vector3 direction(0, -1, 0);
#ifdef SOTA_GDEXTENSION
  const Variant hit = godot::Geometry3D::get_singleton()->ray_intersects_triangle(origin, direction, a, b, c);
  if (hit.get_type() != Variant::NIL) return static_cast<Vector3>(hit);
#else
  Vector3 hit;
  if (Geometry3D::ray_intersects_triangle(origin, direction, a, b, c, &hit)) return hit;
#endif
  return std::nullopt;
}

struct Plant {
  const char* id;
  double scale;
  bool tree = false;
};

constexpr Plant palm{"palm", 0.134, true}, grass{"grass", 0.35}, spruce{"spruce", 0.13, true},
    shrub{"shrub", 0.30}, broadleaf{"broadleaf", 0.16, true}, acacia{"acacia", 0.18, true},
    cactus{"cactus", 0.23}, pine{"pine", 0.115, true}, sedge{"sedge", 0.22}, birch{"birch", 0.14, true};

const Plant* choose_plant(LandCover cover, double roll) {
  switch (cover) {
    case LandCover::BOREAL_FOREST:
      if (roll < 0.31) return &spruce;
      if (roll < 0.55) return &pine;
      if (roll < 0.73) return &shrub;
      if (roll < 0.92) return &sedge;
      break;
    case LandCover::TEMPERATE_FOREST:
      if (roll < 0.23) return &broadleaf;
      if (roll < 0.40) return &birch;
      if (roll < 0.50) return &spruce;
      if (roll < 0.63) return &shrub;
      if (roll < 0.86) return &sedge;
      break;
    case LandCover::TROPICAL_FOREST:
      if (roll < 0.38) return &palm;
      if (roll < 0.54) return &broadleaf;
      if (roll < 0.78) return &sedge;
      if (roll < 0.92) return &grass;
      break;
    case LandCover::SAVANNA:
      if (roll < 0.18) return &acacia;
      if (roll < 0.42) return &grass;
      break;
    case LandCover::GRASSLAND:
      if (roll < 0.38) return &grass;
      if (roll < 0.48) return &shrub;
      break;
    case LandCover::TUNDRA:
      if (roll < 0.20) return &shrub;
      break;
    case LandCover::DESERT:
      if (roll < 0.08) return &cactus;
      break;
    default: break;
  }
  return nullptr;
}

// Index the projected native water, marsh and river triangles for clearance tests.
class WetFootprint {
 public:
  explicit WetFootprint(float diameter) : cell_size(std::max(diameter * 0.25, 0.0001)) {}

  void add(const TerrainTriangleMesh& mesh) {
    for (const auto& vertices : mesh) {
      Vector2Array triangle;
      for (const auto& point : vertices) triangle.push_back(xz(native(point)));
      const auto lo = cell(triangle[0].min(triangle[1]).min(triangle[2]));
      const auto hi = cell(triangle[0].max(triangle[1]).max(triangle[2]));
      for (int x = lo.first; x <= hi.first; ++x) {
        for (int y = lo.second; y <= hi.second; ++y) buckets[{x, y}].push_back(triangle);
      }
    }
  }

  bool dry(Vector2 point, double clearance) const {
    const auto lo = cell(point - Vector2(clearance, clearance));
    const auto hi = cell(point + Vector2(clearance, clearance));
    for (int x = lo.first; x <= hi.first; ++x) {
      for (int y = lo.second; y <= hi.second; ++y) {
        const auto found = buckets.find({x, y});
        if (found == buckets.end()) continue;
        for (const auto& triangle : found->second) {
          if (inside_polygon(point, triangle)) return false;
          for (int i = 0; i < 3; ++i) {
            const auto nearest = closest_on_segment(point, triangle[i], triangle[(i + 1) % 3]);
            if (point.distance_squared_to(nearest) < clearance * clearance) return false;
          }
        }
      }
    }
    return true;
  }

 private:
  std::pair<int, int> cell(Vector2 point) const {
    const auto p = (point / cell_size).floor();
    return {static_cast<int>(p.x), static_cast<int>(p.y)};
  }
  double cell_size;
  std::map<std::pair<int, int>, std::vector<Vector2Array>> buckets;
};

std::optional<Vector3> find_ground(const TerrainTriangleMesh& mesh, Vector3 point, double top) {
  const Vector3 origin(point.x, top + 1.0, point.z);
  for (const auto& triangle : mesh) {
    const auto a = native(triangle[0]), b = native(triangle[1]), c = native(triangle[2]);
    const auto hit = ray_hit(origin, a, b, c);
    if (hit) {
      if (std::abs((b - a).cross(c - a).normalized().y) >= 0.65) return hit;
      return std::nullopt;
    }
  }
  return std::nullopt;
}

}  // namespace

VegetationInstances calculate_grid_vegetation(const TerrainState& inputs, const TerrainSettings& settings,
    const WaterSurfaceGeometry& water, const TerrainTriangleMesh& rivers, const std::vector<TileId>& ids) {
  VegetationInstances result;
  if (!inputs.land_cover || settings.vegetation_density <= 0.0f || settings.tile_diameter <= 0.0f) return result;
  const double diameter = settings.tile_diameter;
  WetFootprint footprint(settings.tile_diameter);
  for (const auto& [id, triangles] : water.water) footprint.add(triangles);
  for (const auto& [id, triangles] : water.marshes) footprint.add(triangles);
  footprint.add(rivers);
  Ref<RandomNumberGenerator> rng;
  rng.instantiate();
  for (const auto id : ids) {
    const auto cover = inputs.land_cover->at(id);
    if (cover == LandCover::NONE) continue;
    const auto& base = inputs.base_geometry->at(id);
    const auto& mesh = inputs.final_geometry->at(id);
    if (mesh.empty() || base.corners.empty()) continue;
    const auto biome = inputs.base_biomes->at(id);
    Vector3 center;
    for (const auto& corner : base.corners) center += native(corner);
    center /= static_cast<real_t>(base.corners.size());
    rng->set_seed(Variant(xz(center).snapped(Vector2(0.001, 0.001))).hash());
    double bottom = std::numeric_limits<double>::infinity(), top = -bottom;
    for (const auto& triangle : mesh) {
      for (const auto& point : triangle) {
        bottom = std::min(bottom, point.y);
        top = std::max(top, point.y);
      }
    }
    const int forest_attempts = cover == LandCover::TROPICAL_FOREST ? 6 :
        (cover == LandCover::BOREAL_FOREST || cover == LandCover::TEMPERATE_FOREST ? 5 : 0);
    const int attempts = std::round(std::max(forest_attempts, 1) * settings.vegetation_density);
    const double spread = forest_attempts > 0 ? 0.42 : 0.2;
    for (int attempt = 0; attempt < attempts; ++attempt) {
      const auto* plant = choose_plant(cover, rng->randf());
      if (!plant) continue;
      // Draw in the same order as the Godot script, including rejected attempts.
      const auto dx = rng->randf_range(-spread, spread);
      const auto dz = rng->randf_range(-spread, spread);
      const auto ground = find_ground(mesh, center + Vector3(dx, 0, dz) * diameter, top);
      if (!ground || ground->y < 0 || !footprint.dry(xz(*ground), diameter * 0.07)) continue;
      if (cover == LandCover::TUNDRA && std::abs(top - bottom) > 0.00001) {
        bool near_peak = false;
        for (const auto& triangle : mesh) {
          for (const auto& vertex : triangle) {
            if (vertex.y >= bottom + (top - bottom) * 0.70 &&
                xz(native(vertex)).distance_squared_to(xz(*ground)) <= std::pow(diameter * 0.22, 2)) near_peak = true;
          }
        }
        if (near_peak) continue;
      }
      if (biome == Biome::MOUNTAIN && ground->y >= bottom + (top - bottom) * 0.35) continue;
      const auto angle = rng->randf_range(0, 2 * std::numbers::pi);
      const auto horizontal = plant->tree ? rng->randf_range(0.88, 1.12) : rng->randf_range(0.78, 1.22);
      const auto vertical = plant->tree ? rng->randf_range(0.84, 1.18) : rng->randf_range(0.78, 1.24);
      const double scale = plant == &shrub && biome == Biome::MOUNTAIN ? 0.19 : plant->scale;
      result.push_back({id, plant->id, portable(*ground), {0, angle, 0},
          portable(Vector3(horizontal, vertical, horizontal) * diameter * scale)});
    }
  }
  return result;
}

}  // namespace sota
