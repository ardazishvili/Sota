#include "ridge_impl/mountain_surface.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "ridge_impl/river.h"
#include "tal/sort_array.h"
#include "tal/tmath.h"
#include "tal/vector4.h"

namespace sota {
namespace {

enum Shape { ROUNDED_RIDGE, STEPPED_MOUNTAIN, TWIN_PEAKS };
enum Connection { ORIGINAL, ARC, FORK };

bool read_number(const Dictionary& values, const char* key, double& out) {
  const Variant value = values.get(key, Variant());
  if (value.get_type() != Variant::FLOAT && value.get_type() != Variant::INT) return false;
  out = value;
  return std::isfinite(out);
}

bool read_index(const Dictionary& values, const char* key, int minimum, int maximum, int& out) {
  const Variant value = values.get(key, Variant());
  if (value.get_type() != Variant::INT) return false;
  const int64_t index = value;
  if (index < minimum || index > maximum) return false;
  out = static_cast<int>(index);
  return true;
}

struct ProfileSettings {
  double diameter;
  double height;
  double width;
  int shape;

  bool read(const Dictionary& values) {
    return read_number(values, "diameter", diameter) && diameter > 0.0 && read_number(values, "height", height) &&
           height > 0.0 && read_number(values, "width", width) && width > 0.0 &&
           read_index(values, "shape", ROUNDED_RIDGE, TWIN_PEAKS, shape);
  }
};

struct RidgeSegment {
  Vector2 start;
  Vector2 segment;
  Vector2 direction;
  double length_squared;
  double start_height;
  double end_height;
  double pass_position;
  double pass_height;

  double crest(double t) const {
    if (t < pass_position) return Math::lerp(start_height, pass_height, Math::smoothstep(0.0, pass_position, t));
    return Math::lerp(pass_height, end_height, Math::smoothstep(pass_position, 1.0, t));
  }
};

struct MountainRange {
  double breadth;
  double strength;
  std::vector<RidgeSegment> segments;

  bool read(const Dictionary& values, int shape, int connection) {
    const Variant points = values.get("summits", Variant());
    const Variant indices = values.get("starts", Variant());
    const Variant levels = values.get("heights", Variant());
    if (points.get_type() != Variant::PACKED_VECTOR2_ARRAY || indices.get_type() != Variant::PACKED_INT32_ARRAY ||
        levels.get_type() != Variant::PACKED_FLOAT32_ARRAY || !read_number(values, "breadth", breadth) ||
        breadth <= 0.0 || !read_number(values, "strength", strength) || strength < 0.0)
      return false;

    const Vector2Array summits = points;
    const IntArray starts = indices;
    const FloatArray heights = levels;
    if (summits.size() < 2 || starts.size() != summits.size() - 1 || heights.size() != summits.size()) return false;
    for (int64_t j = 0; j < summits.size(); ++j) {
      if (!summits[j].is_finite() || !std::isfinite(heights[j])) return false;
    }

    // Shift each pass toward the lower summit to lengthen the taller shoulder.
    for (int64_t j = 1; j < summits.size(); ++j) {
      const int source = starts[j - 1];
      if (source < 0 || source >= j) return false;
      const Vector2 segment = summits[j] - summits[source];
      const double length_squared = segment.length_squared();
      if (!std::isfinite(length_squared) || length_squared <= 0.0) return false;

      double depth = j == 3 ? 0.024 : 0.016;
      if (shape == STEPPED_MOUNTAIN) depth = j == 3 ? 0.035 : 0.023;
      if (shape == TWIN_PEAKS) depth = j == 3 ? 0.055 : 0.018;
      if (connection == ARC) depth *= 0.55;
      if (connection == FORK) depth *= 1.45;
      const double a = heights[source];
      const double b = heights[j];
      segments.push_back({summits[source], segment, segment.normalized(), length_squared, a, b,
                          std::clamp(0.5 + (a - b) * 0.85, 0.32, 0.68), std::min(a, b) - depth});
    }
    return true;
  }
};

double profile_height(const Vector2& p, int shape) {
  if (shape == ROUNDED_RIDGE) {
    const Vector2 crest(std::max(std::abs(double(p.x)) - 0.85, 0.0), p.y);
    const double shoulder = 1.0 - Math::smoothstep(0.0, 1.45, double(crest.length()));
    return shoulder * (0.94 + 0.06 * std::cos(4.0 * p.x));
  }
  if (shape == STEPPED_MOUNTAIN) {
    const double base = 1.0 - Math::smoothstep(0.9, 1.95, double(p.length()));
    const double summit = 1.0 - Math::smoothstep(0.15, 0.85, double(p.distance_to(Vector2(0.38, -0.22))));
    return 0.52 * base + 0.48 * summit;
  }
  const double left = 1.0 - Math::smoothstep(0.0, 1.6, double(p.distance_to(Vector2(-0.74, 0.0))));
  const double right = 1.0 - Math::smoothstep(0.0, 1.45, double(p.distance_to(Vector2(0.74, -0.18))));
  return std::max(left, 0.82 * right);
}

}  // namespace

struct MountainSurface::ChainSettings : ProfileSettings {
  int connection;
  double crest_rounding;
  double erosion;
  double gully_density;
  int gully_width;

  bool read(const Dictionary& values) {
    return ProfileSettings::read(values) && read_index(values, "connection", ORIGINAL, FORK, connection) &&
           read_number(values, "crest_rounding", crest_rounding) && crest_rounding >= 0.0 &&
           read_number(values, "erosion", erosion) && erosion >= 0.0 && erosion <= 1.0 &&
           read_number(values, "gully_density", gully_density) && gully_density >= 0.0 && gully_density <= 1.0 &&
           read_index(values, "gully_width", 1, 6, gully_width);
  }

  double slope_drop(const Vector2& offset, const Vector2& direction, double relief, double folds) const {
    const double side = direction.cross(offset);
    const double reach = 1.12 + 0.23 * std::clamp(side * 3.0, -1.0, 1.0);
    double distance = offset.length() / (width * reach);
    const double upper = 1.0 - Math::smoothstep(0.26, 0.66, distance);
    distance *= 1.0 + 0.04 * relief + upper * (0.16 * relief + 0.19 * folds);
    if (distance < crest_rounding) {
      const double t = distance / crest_rounding;
      distance *= t * (2.0 - t);
    }
    const double rounded = 0.86 * distance * Math::smoothstep(-0.1, 0.38, distance);
    const double shelf = 0.52 * distance + 0.32 * Math::smoothstep(0.31, 0.46, distance);
    const double ledge = Math::smoothstep(0.0, 0.28, side);
    if (shape == STEPPED_MOUNTAIN) return Math::lerp(rounded, shelf, 0.88 * ledge);
    if (shape == TWIN_PEAKS) return Math::lerp(Math::lerp(rounded, 1.12 * distance, 0.72), shelf, 0.36 * ledge);
    return Math::lerp(rounded, shelf, 0.26 * ledge);
  }

  double range_height(const MountainRange& range, const Vector2& p, double relief, double folds,
                      double& ridge_distance) const {
    double elevation = 0.0;
    for (const RidgeSegment& ridge : range.segments) {
      const double t = std::clamp((p - ridge.start).dot(ridge.segment) / ridge.length_squared, 0.0, 1.0);
      const Vector2 offset = (p - (ridge.start + ridge.segment * t)) / range.breadth;
      const double distance = offset.length();
      ridge_distance = std::min(ridge_distance, distance);
      const double spread = connection == ARC ? 0.48 : (connection == FORK ? -0.15 : 0.22);
      const double shoulder =
          1.0 + 4.0 * t * (1.0 - t) * Math::lerp(spread, 0.08, Math::smoothstep(0.28, 0.92, distance / width));
      const double drop = slope_drop(offset / shoulder, ridge.direction, relief, folds);
      elevation = std::max(elevation, ridge.crest(t) - drop);
    }
    // Ease the rock face into the surrounding plain with a horizontal tangent.
    if (elevation < 0.32) {
      const double toe = elevation / 0.32;
      elevation *= toe * (2.0 - toe);
    }
    return range.strength * elevation;
  }
};

struct MountainSurface::Drainage {
  std::vector<size_t> neighbors;
  double ridge_distance;
  double runoff = 1.0;
  double exposure = 0.0;
  double next_cut = 0.0;
};

void MountainSurface::_bind_methods() {
  ClassDB::bind_method(D_METHOD("generate", "surfaces", "ranges", "settings", "noise"), &MountainSurface::generate);
  ClassDB::bind_method(D_METHOD("carve_river", "path", "to_grid", "tributary"), &MountainSurface::carve_river);
  ClassDB::bind_method(D_METHOD("get_samples"), &MountainSurface::get_samples);
  ClassDB::bind_method(D_METHOD("get_cuts"), &MountainSurface::get_cuts);
  ClassDB::bind_method(D_METHOD("apply_samples", "samples"), &MountainSurface::apply_samples);
  ClassDB::bind_method(D_METHOD("apply_heights", "heights"), &MountainSurface::apply_heights);
  ClassDB::bind_method(D_METHOD("shape_profile", "vertices", "center", "settings", "noise"),
                       &MountainSurface::shape_profile);
}

Vector3Array MountainSurface::shape_profile(const Vector3Array& vertices, const Vector3& center,
                                            const Dictionary& settings, const Ref<FastNoiseLite>& noise) const {
  ProfileSettings profile;
  ERR_FAIL_COND_V_MSG(noise.is_null() || !center.is_finite() || !profile.read(settings), Vector3Array(),
                      "Invalid mountain profile inputs.");
  Vector3Array result = vertices;
  for (int64_t i = 0; i < vertices.size(); ++i) {
    Vector3 vertex = vertices[i];
    const Vector2 p = Vector2(vertex.x - center.x, vertex.z - center.z) / profile.diameter;
    ERR_FAIL_COND_V_MSG(!p.is_finite(), Vector3Array(), "Invalid mountain profile vertex.");
    const double relief = noise->get_noise_2dv(p);
    const Vector2 local = (p + Vector2(0.2 * relief, 0.14 * std::sin(p.x * 2.0))) / profile.width;
    vertex.y = 0.035 + 0.035 * relief + profile.height * profile_height(local, profile.shape) * (1.0 + 0.16 * relief);
    result.set(i, vertex);
  }
  return result;
}

void MountainSurface::generate(const Array& surfaces, const Array& ranges, const Dictionary& settings,
                               const Ref<FastNoiseLite>& noise) {
  ChainSettings chain;
  ERR_FAIL_COND_MSG(noise.is_null() || !chain.read(settings), "Invalid mountain chain settings or noise.");
  std::vector<MountainRange> mountains;
  for (int64_t i = 0; i < ranges.size(); ++i) {
    ERR_FAIL_COND_MSG(ranges[i].get_type() != Variant::DICTIONARY, "Expected a mountain range dictionary.");
    MountainRange range;
    ERR_FAIL_COND_MSG(!range.read(ranges[i], chain.shape, chain.connection), "Invalid mountain range.");
    mountains.push_back(std::move(range));
  }

  // Build a complete replacement before publishing it. The first occurrence of
  // a shared vertex determines its sample position and its place in grid order.
  std::vector<Sample> samples;
  std::vector<Surface> meshes;
  std::vector<Drainage> drainage;
  std::map<std::pair<int32_t, int32_t>, size_t> by_vertex;
  const auto link = [&drainage](size_t a, size_t b) {
    auto& neighbors = drainage[a].neighbors;
    if (a == b || std::find(neighbors.begin(), neighbors.end(), b) != neighbors.end()) return;
    neighbors.push_back(b);
    drainage[b].neighbors.push_back(a);
  };

  for (int64_t i = 0; i < surfaces.size(); ++i) {
    ERR_FAIL_COND_MSG(surfaces[i].get_type() != Variant::PACKED_VECTOR3_ARRAY, "Expected a packed vertex array.");
    Surface mesh;
    mesh.vertices = surfaces[i];
    const int64_t count = mesh.vertices.size();
    ERR_FAIL_COND_MSG(count % 3 != 0, "Mountain surfaces require complete triangles.");
    mesh.indices.reserve(count);
    for (int64_t j = 0; j < count; ++j) {
      const Vector3 vertex = mesh.vertices[j];
      // Pointy-top hexes have horizontal steps proportional to sqrt(3).
      const Vector2 key = (Vector2(vertex.x / std::sqrt(3.0), vertex.z) * (1024.0 / chain.diameter)).round();
      ERR_FAIL_COND_MSG(!key.is_finite() || std::abs(double(key.x)) > INT32_MAX || std::abs(double(key.y)) > INT32_MAX,
                        "Invalid mountain surface coordinates.");
      const auto entry = by_vertex.emplace(std::make_pair(int32_t(key.x), int32_t(key.y)), samples.size());
      mesh.indices.push_back(entry.first->second);
      if (entry.second) {
        const Vector2 p = Vector2(vertex.x, vertex.z) / chain.diameter;
        const double relief = noise->get_noise_2dv(p);
        const double folds = noise->get_noise_2dv(p * Vector2(3.0, 1.4));
        double ridge_distance = std::numeric_limits<double>::infinity();
        double elevation = 0.0;
        // Evaluate each range independently so no saddle bridges the valley.
        for (const MountainRange& range : mountains) {
          elevation = std::max(elevation, chain.range_height(range, p, relief, folds, ridge_distance));
        }
        samples.push_back({p, 0.035 + 0.018 * relief * (1.0 - elevation) + chain.height * elevation});
        if (chain.erosion > 0.0) drainage.push_back({{}, ridge_distance});
      }
      if (chain.erosion > 0.0 && j % 3 == 2) {
        link(mesh.indices[j - 2], mesh.indices[j - 1]);
        link(mesh.indices[j - 1], mesh.indices[j]);
        link(mesh.indices[j], mesh.indices[j - 2]);
      }
    }
    meshes.push_back(std::move(mesh));
  }
  if (chain.erosion > 0.0) erode(samples, drainage, chain);
  _samples = std::move(samples);
  _surfaces = std::move(meshes);
  _diameter = chain.diameter;
}

void MountainSurface::erode(std::vector<Sample>& samples, std::vector<Drainage>& drainage,
                            const ChainSettings& settings) {
  // Match Array.sort_custom for equal heights while keeping the sample order intact.
  struct Downhill {
    bool operator()(const Sample* a, const Sample* b) const { return a->elevation > b->elevation; }
  };
  std::vector<Sample*> order;
  order.reserve(samples.size());
  for (Sample& sample : samples) order.push_back(&sample);
  SortArray<Sample*, Downhill>().sort(order.data(), order.size());

  const double threshold = Math::lerp(44.0, 4.0, settings.gully_density);
  for (Sample* sample : order) {
    const size_t index = sample - samples.data();
    Drainage& flow = drainage[index];
    const double flank = Math::smoothstep(0.07, 0.22, flow.ridge_distance / settings.width);
    const double above_base = Math::smoothstep(0.05, 0.28, (sample->elevation - 0.035) / settings.height);
    flow.exposure = flank * above_base;
    size_t lowest = index;
    for (size_t neighbor : flow.neighbors) {
      if (samples[neighbor].elevation < samples[lowest].elevation) lowest = neighbor;
    }
    if (lowest == index) continue;
    drainage[lowest].runoff += flow.runoff;
    const double channel = Math::smoothstep(threshold, threshold + 41.0, flow.runoff);
    sample->cut = settings.erosion * settings.height * 0.14 * channel;
  }

  // Spread cuts synchronously, one ring per pass, before changing any elevations.
  double previous_weight = 1.0;
  for (int ring = 0; ring < settings.gully_width; ++ring) {
    const double weight = 1.0 - Math::smoothstep(0.0, settings.gully_width + 1.0, ring + 1.0);
    const double falloff = weight / previous_weight;
    previous_weight = weight;
    for (size_t i = 0; i < samples.size(); ++i) {
      Drainage& flow = drainage[i];
      flow.next_cut = samples[i].cut;
      for (size_t neighbor : flow.neighbors) {
        flow.next_cut = std::max(flow.next_cut, samples[neighbor].cut * falloff);
      }
    }
    for (size_t i = 0; i < samples.size(); ++i) samples[i].cut = drainage[i].next_cut;
  }
  for (size_t i = 0; i < samples.size(); ++i) samples[i].elevation -= samples[i].cut * drainage[i].exposure;
}

void MountainSurface::carve_river(River* path, const Transform3D& to_grid, bool tributary) {
  ERR_FAIL_COND_MSG(!path || !to_grid.is_finite() || to_grid.basis.determinant() == 0.0, "Invalid river or transform.");
  const Ref<Curve3D> channel = path->get_channel();
  const Array data = path->get_channel_samples();
  if (channel.is_null() || data.size() < 2) return;
  const FloatArray widths = data[1];
  const double length = channel->get_baked_length();
  if (length <= 0.0 || widths.size() < 2) return;

  // RiverMesh samples the native channel at equal distances along its curve.
  const Transform3D to_river = to_grid.affine_inverse();
  for (Sample& sample : _samples) {
    const Vector2 p = sample.position * _diameter;
    const Vector3 local = to_river.xform(Vector3(p.x, 0.0, p.y));
    const double offset = channel->get_closest_offset(local);
    const Vector3 center = channel->sample_baked(offset, true);
    const double distance = Vector2(local.x - center.x, local.z - center.z).length();
    const double index = std::clamp(offset / length, 0.0, 1.0) * (widths.size() - 1);
    const int64_t left = std::min<int64_t>(static_cast<int64_t>(index), widths.size() - 2);
    const double radius = 0.5 * Math::lerp(double(widths[left]), double(widths[left + 1]), index - left);
    sample.bank_distance = std::min(sample.bank_distance, distance - radius);
    if (distance > radius + 0.24) continue;

    const double bank = Math::smoothstep(radius * 0.42, radius * 1.45, distance);
    const double bed = to_grid.xform(center).y + Math::lerp(-0.02, 0.015, bank);
    const double blend = Math::smoothstep(radius * 1.45, radius + 0.24, distance);
    const double carved = Math::lerp(bed, sample.elevation, blend);
    // A tributary bank must never raise the bed of the receiving river.
    sample.elevation = tributary ? std::min(sample.elevation, carved) : carved;
  }
}

Vector4Array MountainSurface::get_samples() const {
  Vector4Array result;
  result.resize(_samples.size());
  for (size_t i = 0; i < _samples.size(); ++i) {
    const Sample& sample = _samples[i];
    result.set(i, Vector4(sample.position.x, sample.position.y, sample.elevation, sample.bank_distance));
  }
  return result;
}

FloatArray MountainSurface::get_cuts() const {
  FloatArray result;
  result.resize(_samples.size());
  for (size_t i = 0; i < _samples.size(); ++i) result.set(i, _samples[i].cut);
  return result;
}

Array MountainSurface::apply_samples(const Vector4Array& samples) const {
  ERR_FAIL_COND_V(samples.size() != static_cast<int64_t>(_samples.size()), Array());
  FloatArray heights;
  heights.resize(samples.size());
  for (int64_t i = 0; i < samples.size(); ++i) heights.set(i, samples[i].z);
  return apply_heights(heights);
}

Array MountainSurface::apply_heights(const FloatArray& heights) const {
  const bool use_samples = heights.is_empty();
  ERR_FAIL_COND_V_MSG(!use_samples && heights.size() != static_cast<int64_t>(_samples.size()), Array(),
                      "Expected one height per mountain sample.");
  for (int64_t i = 0; i < heights.size(); ++i) {
    ERR_FAIL_COND_V_MSG(!std::isfinite(heights[i]), Array(), "Mountain heights must be finite.");
  }

  Array result;
  for (const Surface& surface : _surfaces) {
    Vector3Array vertices = surface.vertices;
    for (size_t i = 0; i < surface.indices.size(); ++i) {
      const size_t index = surface.indices[i];
      Vector3 vertex = surface.vertices[i];
      vertex.y = use_samples ? _samples[index].elevation : heights[index];
      vertices.set(i, vertex);
    }
    result.push_back(vertices);
  }
  return result;
}

}  // namespace sota
