#include "misc/biome_settings.h"

#include "tal/godot_core.h"

namespace sota {

void BiomeSettings::_bind_methods() {
  ClassDB::bind_method(D_METHOD("set_thresholds", "thresholds"), &BiomeSettings::set_thresholds);
  ClassDB::bind_method(D_METHOD("get_thresholds"), &BiomeSettings::get_thresholds);
  ADD_PROPERTY(PropertyInfo(Variant::VECTOR3, "thresholds"), "set_thresholds", "get_thresholds");

  ClassDB::bind_method(D_METHOD("set_elevation_range", "range"), &BiomeSettings::set_elevation_range);
  ClassDB::bind_method(D_METHOD("get_elevation_range"), &BiomeSettings::get_elevation_range);
  ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "elevation_range"), "set_elevation_range", "get_elevation_range");
}

void BiomeSettings::set_thresholds(Vector3 thresholds) {
  const BiomeThresholds cutoffs{static_cast<float>(thresholds.x), static_cast<float>(thresholds.y),
                               static_cast<float>(thresholds.z)};
  if (!cutoffs.is_valid()) {
    printerr("Invalid biome thresholds. Supply ordered water, plain, and hill cutoffs between 0 and 1.");
    return;
  }
  if (get_thresholds() == Vector3(cutoffs.water, cutoffs.plain, cutoffs.hill)) {
    return;
  }
  _thresholds = cutoffs;
  emit_changed();
}

Vector3 BiomeSettings::get_thresholds() const {
  return Vector3(_thresholds.water, _thresholds.plain, _thresholds.hill);
}

void BiomeSettings::set_elevation_range(Vector2 range) {
  const BiomeElevationRange bounds{static_cast<float>(range.x), static_cast<float>(range.y)};
  if (range != Vector2() && !bounds.is_valid()) {
    printerr("Invalid biome settings elevation range. Supply an increasing finite range or (0, 0) to use node bounds.");
    return;
  }
  if (get_elevation_range() == Vector2(bounds.min, bounds.max)) {
    return;
  }
  _elevation_range = bounds;
  emit_changed();
}

Vector2 BiomeSettings::get_elevation_range() const {
  return Vector2(_elevation_range.min, _elevation_range.max);
}

}  // namespace sota
