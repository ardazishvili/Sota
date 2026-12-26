#include "ridge_impl/coastal_surface.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <vector>

#include "ridge_impl/sota_shoreline.h"
#include "tal/color.h"
#include "tal/curve2d.h"
#include "tal/mesh_arrays.h"
#include "tal/noise.h"
#include "tal/vector2i.h"
#include "tal/vector4.h"

namespace sota {
namespace {

double smooth(double a, double b, double x) {
  const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
  return t * t * (3 - 2 * t);
}

Vector2 planar(Vector3 p) { return {p.x, p.z}; }

Ref<FastNoiseLite> noise_for(int seed, double frequency, int octaves) {
  Ref<FastNoiseLite> noise;
  noise.instantiate();
  noise->set_seed(seed);
  noise->set_frequency(frequency);
  noise->set_fractal_octaves(octaves);
  return noise;
}

struct Ground {
  Vector2 beach;
  Vector2 rock;
  double top;
};

Vector3 profile_at(const Callable& profile, Vector2 point) {
  Array args;
  args.push_back(point);
  return profile.callv(args);
}

}  // namespace

void CoastalSurface::_bind_methods() {
  ClassDB::bind_method(D_METHOD("land", "tiles", "targets", "profile", "level", "seed", "diameter", "cliff_range"),
                       &CoastalSurface::land);
  ClassDB::bind_method(D_METHOD("bank", "vertices", "profile"), &CoastalSurface::bank);
  ClassDB::bind_method(D_METHOD("spray", "curves", "water_sides", "level", "profile"), &CoastalSurface::spray);
  ClassDB::bind_method(D_METHOD("water", "vertices", "curves"), &CoastalSurface::water);
  ClassDB::bind_method(D_METHOD("seabed", "water", "sources", "seed", "phase", "shift", "width", "ridge_shift"),
                       &CoastalSurface::seabed);
}

Array CoastalSurface::land(const Array& tiles, const Dictionary& targets, const Callable& profile, double level,
                           int seed, double diameter, Vector2 cliff_range) const {
  if (diameter <= 0 || !profile.is_valid()) return {};
  const auto relief = noise_for(seed, 4.5, 3);
  const auto crest = noise_for(static_cast<int>(static_cast<unsigned>(seed) + 17u), 1.15 / diameter, 2);
  std::map<Vector2i, Ground> samples;
  std::map<Vector2i, Vector3> normals;
  Array result;
  for (int tile = 0; tile < tiles.size(); ++tile) {
    Vector3Array vertices = SotaShoreline::deform(tiles[tile], targets);
    if (vertices.size() % 3) return {};
    Vector2Array beach, rock;
    for (int i = 0; i < vertices.size(); ++i) {
      auto v = vertices[i];
      auto [it, fresh] = samples.try_emplace(SotaShoreline::key(v));
      Ground& g = it->second;
      if (fresh) {
        const auto p = planar(v);
        Array args;
        args.push_back(p);
        const Vector4 section = profile.callv(args);
        const double roughness = relief->get_noise_2dv(p);
        const double fraction = smooth(-0.56, 0.56, crest->get_noise_2dv(p) + 0.27 * roughness);
        g.beach = Vector2(section.w, section.x);
        g.rock = Vector2(section.y, roughness);
        g.top = section.z * std::lerp(0.65, 1.35, fraction);
        if (cliff_range.y > 0)
          g.top = std::lerp(static_cast<double>(section.z),
                            std::lerp(static_cast<double>(cliff_range.x), static_cast<double>(cliff_range.y), fraction),
                            0.8);
      }
      beach.append(g.beach);
      rock.append(g.rock);
      const double d = g.beach.x;
      const double sand = SotaShoreline::height(d, g.beach.y, level, v.y);
      const double ledge = level + g.top * smooth(0, 0.14 + 0.055 * g.rock.y, d);
      const double cliff = std::lerp(ledge, static_cast<double>(v.y), smooth(0.28 + 0.08 * g.rock.y, 0.94, d));
      v.y = std::lerp(sand, cliff, static_cast<double>(g.rock.x));
      vertices.set(i, v);
    }
    // Share area-weighted normals even where a tile boundary cuts a cliff.
    for (int i = 0; i < vertices.size(); i += 3) {
      auto normal = (vertices[i + 2] - vertices[i]).cross(vertices[i + 1] - vertices[i]);
      for (int j = 0; j < 3; ++j) normals[SotaShoreline::key(vertices[i + j])] += normal;
    }
    Array arrays;
    arrays.resize(Mesh::ARRAY_MAX);
    arrays[Mesh::ARRAY_VERTEX] = vertices;
    arrays[Mesh::ARRAY_TEX_UV] = beach;
    arrays[Mesh::ARRAY_TEX_UV2] = rock;
    result.push_back(arrays);
  }
  for (int tile = 0; tile < result.size(); ++tile) {
    Array arrays = result[tile];
    const Vector3Array vertices = arrays[Mesh::ARRAY_VERTEX];
    Vector3Array shared;
    for (int i = 0; i < vertices.size(); ++i) shared.append(normals[SotaShoreline::key(vertices[i])].normalized());
    arrays[Mesh::ARRAY_NORMAL] = shared;
  }
  return result;
}

Ref<ArrayMesh> CoastalSurface::bank(const Vector3Array& vertices, const Callable& profile) const {
  if (!profile.is_valid() || vertices.is_empty() || vertices.size() % 3) return {};
  Ref<SurfaceTool> strip;
  strip.instantiate();
  strip->begin(Mesh::PRIMITIVE_TRIANGLES);
  strip->set_smooth_group(std::numeric_limits<uint32_t>::max());
  for (int i = 0; i < vertices.size(); ++i) {
    const auto section = profile_at(profile, planar(vertices[i]));
    strip->set_uv(Vector2(0, section.x));
    strip->set_uv2(Vector2(section.y, 0));
    strip->add_vertex(vertices[i]);
  }
  strip->generate_normals();
  return strip->commit();
}

Ref<ArrayMesh> CoastalSurface::spray(const Array& curves, const Vector2Array& water_sides, double level,
                                     const Callable& profile) const {
  if (curves.size() != water_sides.size() || !profile.is_valid()) return {};
  Ref<SurfaceTool> spray;
  spray.instantiate();
  spray->begin(Mesh::PRIMITIVE_TRIANGLES);
  const Vector2 corners[] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
  bool has_spray = false;
  for (int c = 0; c < curves.size(); ++c) {
    const Ref<Curve2D> curve = curves[c];
    if (curve.is_null() || curve->get_point_count() < 2) continue;
    const auto first = curve->get_point_position(0);
    const auto normal = (curve->get_point_position(1) - first).orthogonal();
    const int side = normal.dot(water_sides[c] - first) > 0 ? 1 : -1;
    const double length = curve->get_baked_length();
    const int anchors = static_cast<int>(std::ceil(length / 0.22));
    for (int i = 0; i < anchors; ++i) {
      const auto offset = (i + 0.5) * length / anchors;
      const auto p = curve->sample_baked(offset);
      if (profile_at(profile, p).y < 0.8) continue;
      const auto tangent = curve->sample_baked(offset + 0.03) - curve->sample_baked(offset - 0.03);
      const auto outward = tangent.normalized().orthogonal() * side;
      // The shader expands each point into a moving droplet quad.
      for (int drop = 0; drop < 28; ++drop) {
        spray->set_uv2(outward);
        spray->set_color(Color(drop / 28.0, 0, 0));
        for (auto corner : corners) {
          spray->set_uv(corner);
          spray->add_vertex(Vector3(p.x, level, p.y));
        }
      }
      has_spray = true;
    }
  }
  return has_spray ? spray->commit() : Ref<ArrayMesh>();
}

Dictionary CoastalSurface::water(const Vector3Array& vertices, const Array& curves) const {
  std::vector<Ref<Curve2D>> paths;
  for (int i = 0; i < curves.size(); ++i) {
    Ref<Curve2D> path = curves[i];
    if (path.is_null() || path->get_point_count() < 2) return {};
    paths.push_back(path);
  }
  if (paths.empty()) return {};
  // Keep exact positions for the fan. Do not quantize near the wet lip.
  std::map<Vector2, int> samples;
  Vector2Array depths, nearest;
  IntArray sources;
  Dictionary nearshore;
  for (int i = 0; i < vertices.size(); ++i) {
    auto p = planar(vertices[i]);
    auto [it, fresh] = samples.try_emplace(p, i);
    int source = it->second;
    sources.append(source);
    if (fresh) {
      auto shore = paths.front()->get_closest_point(p);
      for (size_t j = 1; j < paths.size(); ++j) {
        auto other = paths[j]->get_closest_point(p);
        if (p.distance_squared_to(other) < p.distance_squared_to(shore)) shore = other;
      }
      auto distance = p.distance_to(shore);
      auto y = vertices[i].y;
      depths.append(Vector2(y - SotaShoreline::height(-distance, 0, y, y), distance));
      nearest.append(shore);
    } else {
      auto depth = depths[source];
      auto shore = nearest[source];
      depths.append(depth);
      nearest.append(shore);
    }
    if (depths[i].y <= 0.6) {
      Array indices = nearshore.get(nearest[i], Array());
      indices.push_back(i);
      nearshore[nearest[i]] = indices;
    }
  }
  Array arrays;
  arrays.resize(Mesh::ARRAY_MAX);
  arrays[Mesh::ARRAY_VERTEX] = vertices;
  arrays[Mesh::ARRAY_TEX_UV] = depths;
  Dictionary result;
  result["arrays"] = arrays;
  result["sources"] = sources;
  result["nearshore"] = nearshore;
  return result;
}

Array CoastalSurface::seabed(const Array& water, const IntArray& sources, int seed, Vector3 phase, Vector2 shift,
                             double width, double ridge_shift) const {
  if (water.size() != Mesh::ARRAY_MAX || width <= 0) return {};
  Vector3Array vertices = water[Mesh::ARRAY_VERTEX];
  const Vector2Array depths = water[Mesh::ARRAY_TEX_UV];
  if (vertices.size() != depths.size() || sources.size() != depths.size()) return {};
  const auto noise = noise_for(seed, 0.84, 3);
  Vector2Array profiles;
  ColorsArray cover;
  for (int i = 0; i < vertices.size(); ++i) {
    const int source = sources[i];
    if (source < 0 || source > i) return {};
    auto v = vertices[i];
    const auto p = planar(v);
    const double d = depths[i].y, base = depths[i].x;
    Vector2 profile(0, base);
    Color color(0, 0, 0);
    if (source != i) {
      profile = profiles[source];
      color = cover[source];
    } else if (d > 0.3) {
      // The outer reef crosses the shelf. Two channels interrupt the sandbars.
      const double broad = noise->get_noise_2dv(p), detail = noise->get_noise_2dv(p * 3.8);
      const double shelf = smooth(0.3, 0.95, d);
      const double axis = 5.5 + shift.x + 0.48 * std::sin(2.2 * p.y + phase.x) + 0.25 * broad;
      const double west = 3.2 + shift.y + 0.53 * std::sin(2.5 * p.y + phase.y) + 0.36 * broad;
      const double channel = std::max(1 - smooth(0.02, 0.66 * width + 0.14 * detail, std::abs(p.x - axis)),
                                      0.64 * (1 - smooth(0, 0.46 / width, std::abs(p.x - west))));
      const double bar = 1.14 + 0.32 * std::sin(1.7 * p.x + phase.z) + 0.42 * broad;
      const double bank = (1 - smooth(0.03, 0.49 + 0.22 * detail, std::abs(d - bar))) * shelf * (1 - channel) *
                          smooth(-0.65, 0.12, broad + 0.15);
      const double ridge = 7.95 + ridge_shift + 0.33 * std::sin(1.6 * p.x + phase.y) + 0.38 * broad;
      const double reef = (1 - smooth(0.08, 0.56, std::abs(p.y - ridge + 0.18 * detail))) *
                          smooth(-0.36, 0.16, broad + 0.55 * detail) * (1 - channel) * smooth(1.35, 1.95, d);
      const double relief = 0.21 * channel - 0.205 * bank - (0.34 + 0.09 * detail) * reef;
      profile.y = std::max(base + shelf * (relief + 0.075 * broad + 0.025 * detail), std::min(base, 0.17));
      color = Color(reef, bank, 0);
    }
    profiles.append(profile);
    cover.append(color);
    v.y -= profile.y;
    vertices.set(i, v);
  }
  Array bottom = water.duplicate();
  bottom[Mesh::ARRAY_VERTEX] = vertices;
  bottom[Mesh::ARRAY_TEX_UV2] = profiles;
  bottom[Mesh::ARRAY_COLOR] = cover;
  return bottom;
}
}  // namespace sota
