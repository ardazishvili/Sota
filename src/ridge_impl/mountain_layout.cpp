#include "ridge_impl/mountain_layout.h"

#include <cmath>

#include "core/mesh.h"
#include "tal/godot_core.h"
#include "tal/reference.h"
#include "tal/vector2.h"
#include "tal/vector3.h"

namespace sota {
namespace {

// A single entry applies to every inspector selection.
Variant select_option(const Dictionary& range, const char* key, int index) {
  const Variant options = range.get(key, Variant());
  if (options.get_type() != Variant::ARRAY) return {};
  const Array entries = options;
  if (entries.size() == 1) return entries[0];
  if (index >= entries.size()) return {};
  return entries[index];
}

Dictionary resolve_range(const Array& meshes, float diameter, int shape, int connection, const Dictionary& range) {
  const Variant route = select_option(range, "connections", connection);
  const Variant levels = select_option(range, "heights", shape);
  const Variant offsets = range.get("offsets", Variant());
  if (route.get_type() != Variant::DICTIONARY || levels.get_type() != Variant::PACKED_FLOAT32_ARRAY ||
      offsets.get_type() != Variant::PACKED_VECTOR2_ARRAY)
    return {};

  const Dictionary path = route;
  const Variant indices = path.get("tiles", Variant());
  const Variant sources = path.get("starts", Variant());
  if (indices.get_type() != Variant::PACKED_INT32_ARRAY || sources.get_type() != Variant::PACKED_INT32_ARRAY) return {};

  const IntArray tiles = indices;
  const IntArray starts = sources;
  const FloatArray heights = levels;
  const Vector2Array shifts = offsets;
  if (tiles.size() < 2 || starts.size() != tiles.size() - 1 || heights.size() != tiles.size() ||
      shifts.size() != tiles.size())
    return {};

  Vector2Array summits;
  for (int64_t i = 0; i < tiles.size(); ++i) {
    const int tile = tiles[i];
    if (tile < 0 || tile >= meshes.size() || !std::isfinite(heights[i])) return {};
    if (i > 0 && (starts[i - 1] < 0 || starts[i - 1] >= i)) return {};
    const Ref<SotaMesh> mesh = meshes[tile];
    if (mesh.is_null()) return {};
    const Vector3 center = mesh->get_aabb().get_center();
    const Vector2 summit = Vector2(center.x, center.z) / diameter + shifts[i];
    if (!summit.is_finite()) return {};
    summits.push_back(summit);
  }

  Dictionary result;
  result["summits"] = summits;
  result["starts"] = starts;
  result["heights"] = heights;
  result["breadth"] = range.get("breadth", Variant());
  result["strength"] = range.get("strength", Variant());
  return result;
}

}  // namespace

Array mountain_ranges(const Array& meshes, float diameter, int shape, int connection, const Dictionary& layout) {
  if (!std::isfinite(diameter) || diameter <= 0.0f || shape < 0 || connection < 0) return {};
  const Variant count = layout.get("tile_count", Variant());
  const Variant ranges = layout.get("ranges", Variant());
  if (count.get_type() != Variant::INT || static_cast<int64_t>(count) != meshes.size() ||
      ranges.get_type() != Variant::ARRAY)
    return {};

  const Array authored = ranges;
  Array result;
  for (int64_t i = 0; i < authored.size(); ++i) {
    if (authored[i].get_type() != Variant::DICTIONARY) return {};
    const Dictionary range = resolve_range(meshes, diameter, shape, connection, authored[i]);
    if (range.is_empty()) return {};
    result.push_back(range);
  }
  return result;
}

}  // namespace sota
