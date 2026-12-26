#include "ridge_impl/sota_shoreline.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <vector>

#include "tal/noise.h"
#include "tal/tmath.h"

namespace sota {
namespace {

struct Corner {
  Vector2 position;
  std::vector<Vector2i> neighbors;
};

Vector2 xz(Vector3 point) { return Vector2(point.x, point.z); }

Vector2 normal(Vector2 tangent) {
  const Vector2 direction = tangent.normalized();
  return Vector2(direction.y, -direction.x);
}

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

void SotaShoreline::_bind_methods() {
  ClassDB::bind_static_method(get_class_static(), D_METHOD("key", "point"), &SotaShoreline::key);
  ClassDB::bind_static_method(get_class_static(), D_METHOD("trace", "tiles", "pairs"), &SotaShoreline::trace);
  ClassDB::bind_static_method(get_class_static(), D_METHOD("deform", "vertices", "targets"), &SotaShoreline::deform);
  ClassDB::bind_static_method(get_class_static(), D_METHOD("water_fan", "vertices", "divisions"),
                              &SotaShoreline::water_fan);
  ClassDB::bind_static_method(get_class_static(), D_METHOD("water_rings", "fan", "rings"), &SotaShoreline::water_rings);
  ClassDB::bind_static_method(get_class_static(), D_METHOD("clearance", "curve", "i", "divisions"),
                              &SotaShoreline::clearance);
  ClassDB::bind_static_method(get_class_static(), D_METHOD("sample_coast", "path", "divisions", "amplitude", "targets"),
                              &SotaShoreline::sample_coast);
  ClassDB::bind_static_method(get_class_static(), D_METHOD("chaikin", "path", "divisions"), &SotaShoreline::chaikin);
  ClassDB::bind_static_method(get_class_static(), D_METHOD("height", "distance", "width", "level", "inland"),
                              &SotaShoreline::height);
  ClassDB::bind_static_method(get_class_static(), D_METHOD("slope", "curve", "level", "water_side"),
                              &SotaShoreline::slope);
}

Vector2i SotaShoreline::key(Vector3 point) { return Vector2i((xz(point) * 10000.0).round()); }

Array SotaShoreline::trace(const Array& tiles, const IntArray& pairs) {
  ERR_FAIL_COND_V(pairs.size() % 2 != 0, Array{});
  std::map<Vector2i, Corner> corners;
  // Preserve encounter order so the first sample and the winding stay stable.
  std::vector<Vector2i> order;
  for (int i = 0; i < pairs.size(); i += 2) {
    std::array<Vector3Array, 2> points;
    for (int side = 0; side < 2; ++side) {
      const int index = pairs[i + side];
      ERR_FAIL_COND_V(index < 0 || index >= tiles.size() || tiles[index].get_type() != Variant::ARRAY, Array{});
      const Array tile = tiles[index];
      ERR_FAIL_COND_V(tile.size() < 2 || tile[1].get_type() != Variant::PACKED_VECTOR3_ARRAY, Array{});
      points[side] = tile[1];
    }
    std::array<Vector2i, 2> shared;
    int count = 0;
    for (int land = 0; land < points[0].size(); ++land) {
      const Vector2i id = key(points[0][land]);
      for (int water = 0; water < points[1].size(); ++water) {
        if (id != key(points[1][water])) continue;
        ERR_FAIL_COND_V(count == 2, Array{});
        shared[count++] = id;
        auto [corner, inserted] = corners.try_emplace(id);
        if (inserted) order.push_back(id);
        corner->second.position = xz(points[0][land]);
        break;
      }
    }
    ERR_FAIL_COND_V_MSG(count != 2 || shared[0] == shared[1], Array{}, "Expected two shared shoreline corners.");
    for (int side = 0; side < 2; ++side) {
      auto& links = corners.at(shared[side]).neighbors;
      ERR_FAIL_COND_V(links.size() == 2, Array{});
      links.push_back(shared[1 - side]);
    }
  }

  Array paths;
  // Start at endpoints first. A closed path returns to its first corner.
  for (size_t degree : {1, 2}) {
    for (Vector2i start : order) {
      if (corners.at(start).neighbors.size() != degree) continue;
      Vector2Array path;
      Vector2i current = start;
      while (true) {
        auto& corner = corners.at(current);
        path.push_back(corner.position);
        if (corner.neighbors.empty()) break;
        const Vector2i next = corner.neighbors.back();
        corner.neighbors.pop_back();
        auto& links = corners.at(next).neighbors;
        links.erase(std::find(links.begin(), links.end(), current));
        current = next;
      }
      paths.push_back(path);
    }
  }
  return paths;
}

Vector3Array SotaShoreline::deform(const Vector3Array& vertices, const Dictionary& targets) {
  Vector3Array result = vertices;
  for (int i = 0; i < vertices.size(); ++i) {
    const Vector2i id = key(vertices[i]);
    if (!targets.has(id)) continue;
    const Vector2 point = targets[id];
    result.set(i, Vector3(point.x, vertices[i].y, point.y));
  }
  return result;
}

Vector3Array SotaShoreline::water_fan(const Vector3Array& vertices, int divisions) {
  ERR_FAIL_COND_V(vertices.size() % 3 != 0 || divisions <= 0, Vector3Array{});
  Vector3Array result;
  result.resize(vertices.size() * divisions);
  int index = 0;
  for (int i = 0; i < vertices.size(); i += 3) {
    const Vector3 a = vertices[i + 1];
    const Vector3 b = vertices[i + 2];
    for (int j = 0; j < divisions; ++j) {
      result.set(index++, vertices[i]);
      result.set(index++, a.lerp(b, double(j) / divisions));
      result.set(index++, a.lerp(b, double(j + 1) / divisions));
    }
  }
  return result;
}

Vector3Array SotaShoreline::water_rings(const Vector3Array& fan, int rings) {
  ERR_FAIL_COND_V(fan.size() % 3 != 0 || rings <= 0, Vector3Array{});
  Vector3Array result;
  result.resize(fan.size() * (2 * rings - 1));
  int index = 0;
  for (int i = 0; i < fan.size(); i += 3) {
    const Vector3 center = fan[i];
    Vector3 left = center;
    Vector3 right = center;
    for (int ring = 1; ring <= rings; ++ring) {
      // Keep the deformed outer edge exactly coincident with the bank.
      const double t = double(ring) / rings;
      const Vector3 a = ring == rings ? fan[i + 1] : center.lerp(fan[i + 1], t);
      const Vector3 b = ring == rings ? fan[i + 2] : center.lerp(fan[i + 2], t);
      result.set(index++, left);
      result.set(index++, a);
      result.set(index++, b);
      if (ring > 1) {
        result.set(index++, left);
        result.set(index++, b);
        result.set(index++, right);
      }
      left = a;
      right = b;
    }
  }
  return result;
}

double SotaShoreline::clearance(const Vector2Array& curve, int i, int divisions) {
  ERR_FAIL_COND_V(i < 0 || i >= curve.size() || divisions <= 0, 0.0);
  const int edges = curve.size() - 1;
  const bool closed = curve[0] == curve[edges];
  double gap = 0.8;
  for (int j = 0; j < edges; ++j) {
    int steps = std::abs(i - j);
    if (closed) steps = std::min(steps, edges - steps);
    if (steps <= 2 * divisions) continue;
    const Vector2 point = closest_on_segment(curve[i], curve[j], curve[j + 1]);
    gap = std::min(gap, double(curve[i].distance_to(point)));
  }
  return Math::smoothstep(0.2, 0.8, gap);
}

Vector2Array SotaShoreline::sample_coast(const Vector2Array& path, int divisions, double amplitude,
                                         Dictionary targets) {
  const Vector2Array curve = chaikin(path, divisions);
  if (curve.is_empty()) return {};
  Ref<FastNoiseLite> noise;
  noise.instantiate();
  noise->set_seed(202);
  noise->set_frequency(1.45);
  noise->set_fractal_octaves(2);
  const int edges = path.size() - 1;
  const bool closed = path[0] == path[edges];
  Vector2Array result;
  for (int edge = 0; edge < edges; ++edge) {
    for (int j = 0; j < divisions; ++j) {
      const Vector2 p = path[edge].lerp(path[edge + 1], double(j) / divisions);
      const int i = edge * divisions + j;
      Vector2 sample = curve[i];
      if (amplitude > 0.0 && (i > 0 || closed)) {
        const Vector2 tangent = curve[i + 1] - curve[i > 0 ? i - 1 : curve.size() - 2];
        const double shift = amplitude * noise->get_noise_2dv(sample) * clearance(curve, i, divisions);
        sample += normal(tangent) * shift;
      }
      targets[key(Vector3(p.x, 0, p.y))] = sample;
      result.push_back(sample);
    }
  }
  result.push_back(closed ? result[0] : path[edges]);
  return result;
}

Vector2Array SotaShoreline::chaikin(const Vector2Array& path, int divisions) {
  ERR_FAIL_COND_V(path.size() < 2 || divisions <= 0, Vector2Array{});
  const int edges = path.size() - 1;
  const bool closed = path[0] == path[edges];
  // Carry the original edge parameter in z through both corner cuts.
  Vector3Array points;
  for (int i = closed ? -1 : 0; i <= edges + (closed ? 1 : 0); ++i) {
    const Vector2 p = path[closed ? (i + edges) % edges : i];
    points.push_back(Vector3(p.x, p.y, i));
  }
  for (int step = 0; step < 2; ++step) {
    Vector3Array cut;
    cut.push_back(points[0]);
    for (int i = 1; i < points.size(); ++i) {
      cut.push_back(points[i - 1].lerp(points[i], 0.25));
      cut.push_back(points[i - 1].lerp(points[i], 0.75));
    }
    cut.push_back(points[points.size() - 1]);
    points = cut;
  }

  // Include the actual cut points on the six-division Caribbean mesh.
  constexpr double knots[] = {0.0, 0.125, 0.375, 0.5, 0.625, 0.875};
  Vector2Array result;
  int segment = 0;
  for (int i = 0; i <= edges * divisions; ++i) {
    const double t = divisions == 6 ? i / divisions + knots[i % divisions] : double(i) / divisions;
    while (points[segment + 1].z < t) ++segment;
    const Vector3 a = points[segment];
    const Vector3 b = points[segment + 1];
    const Vector3 sample = a.lerp(b, (t - a.z) / (b.z - a.z));
    result.push_back(Vector2(sample.x, sample.y));
  }
  return result;
}

double SotaShoreline::height(double distance, double width, double level, double inland) {
  const double sand =
      distance < 0.0 ? 0.32 * distance : 0.10 * distance + 0.045 * Math::smoothstep(0.0, 0.18, distance);
  return Math::lerp(level + sand, inland, Math::smoothstep(width * 0.68, width + 0.36, distance));
}

Vector3Array SotaShoreline::slope(const Vector2Array& curve, double level, Vector2 water_side) {
  ERR_FAIL_COND_V(curve.size() < 2, Vector3Array{});
  const int last = curve.size() - 1;
  const bool closed = curve[0] == curve[last];
  const double direction = normal(curve[1] - curve[0]).dot(water_side - curve[0]);
  const int side = (direction > 0) - (direction < 0);
  Vector3Array vertices;
  Vector3 previous;
  Vector3 bottom;
  for (int i = 0; i <= last; ++i) {
    const Vector2 a = curve[i > 0 ? i - 1 : (closed ? last - 1 : 0)];
    const Vector2 b = curve[i < last ? i + 1 : (closed ? 1 : last)];
    const Vector2 point = curve[i];
    const Vector3 edge(point.x, level, point.y);
    const Vector2 toe = point + normal(b - a) * (side * 0.075);
    const Vector3 deep(toe.x, height(-0.075, 0.0, level, level), toe.y);
    if (i > 0) {
      vertices.push_back(previous);
      vertices.push_back(edge);
      vertices.push_back(deep);
      vertices.push_back(previous);
      vertices.push_back(deep);
      vertices.push_back(bottom);
    }
    previous = edge;
    bottom = deep;
  }
  if (side > 0) vertices.reverse();
  return vertices;
}

}  // namespace sota
