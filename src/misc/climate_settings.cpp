#include "misc/climate_settings.h"

#include <cmath>
#include <utility>

#include "tal/godot_core.h"

namespace sota {

void ClimateSettings::_bind_methods() {
  ClassDB::bind_method(D_METHOD("set_seed", "seed"), &ClimateSettings::set_seed);
  ClassDB::bind_method(D_METHOD("get_seed"), &ClimateSettings::get_seed);
  ADD_PROPERTY(PropertyInfo(Variant::INT, "seed"), "set_seed", "get_seed");

  ClassDB::bind_method(D_METHOD("set_moisture_frequency", "frequency"), &ClimateSettings::set_moisture_frequency);
  ClassDB::bind_method(D_METHOD("get_moisture_frequency"), &ClimateSettings::get_moisture_frequency);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "moisture_frequency"), "set_moisture_frequency", "get_moisture_frequency");

  ClassDB::bind_method(D_METHOD("set_temperature_frequency", "frequency"), &ClimateSettings::set_temperature_frequency);
  ClassDB::bind_method(D_METHOD("get_temperature_frequency"), &ClimateSettings::get_temperature_frequency);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "temperature_frequency"), "set_temperature_frequency",
               "get_temperature_frequency");

  ClassDB::bind_method(D_METHOD("set_moisture_cutoffs", "cutoffs"), &ClimateSettings::set_moisture_cutoffs);
  ClassDB::bind_method(D_METHOD("get_moisture_cutoffs"), &ClimateSettings::get_moisture_cutoffs);
  ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "moisture_cutoffs"), "set_moisture_cutoffs", "get_moisture_cutoffs");

  ClassDB::bind_method(D_METHOD("set_temperature_cutoffs", "cutoffs"), &ClimateSettings::set_temperature_cutoffs);
  ClassDB::bind_method(D_METHOD("get_temperature_cutoffs"), &ClimateSettings::get_temperature_cutoffs);
  ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "temperature_cutoffs"), "set_temperature_cutoffs",
               "get_temperature_cutoffs");


  ClassDB::bind_method(D_METHOD("set_elevation_cooling", "cooling"), &ClimateSettings::set_elevation_cooling);
  ClassDB::bind_method(D_METHOD("get_elevation_cooling"), &ClimateSettings::get_elevation_cooling);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "elevation_cooling"), "set_elevation_cooling", "get_elevation_cooling");

  ClassDB::bind_method(D_METHOD("set_river_moisture_boost", "boost"), &ClimateSettings::set_river_moisture_boost);
  ClassDB::bind_method(D_METHOD("get_river_moisture_boost"), &ClimateSettings::get_river_moisture_boost);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "river_moisture_boost"), "set_river_moisture_boost",
               "get_river_moisture_boost");
  ClassDB::bind_method(D_METHOD("set_shore_moisture_boost", "boost"), &ClimateSettings::set_shore_moisture_boost);
  ClassDB::bind_method(D_METHOD("get_shore_moisture_boost"), &ClimateSettings::get_shore_moisture_boost);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "shore_moisture_boost"), "set_shore_moisture_boost",
               "get_shore_moisture_boost");

  const std::pair<const char*, LandCover> cover_constants[] = {
      {"LAND_COVER_NONE", LandCover::NONE},
      {"LAND_COVER_COLD_DESERT", LandCover::COLD_DESERT},
      {"LAND_COVER_TUNDRA", LandCover::TUNDRA},
      {"LAND_COVER_BOREAL_FOREST", LandCover::BOREAL_FOREST},
      {"LAND_COVER_DESERT", LandCover::DESERT},
      {"LAND_COVER_GRASSLAND", LandCover::GRASSLAND},
      {"LAND_COVER_TEMPERATE_FOREST", LandCover::TEMPERATE_FOREST},
      {"LAND_COVER_HOT_DESERT", LandCover::HOT_DESERT},
      {"LAND_COVER_SAVANNA", LandCover::SAVANNA},
      {"LAND_COVER_TROPICAL_FOREST", LandCover::TROPICAL_FOREST},
  };
  for (const auto& [name, cover] : cover_constants) {
    ClassDB::bind_integer_constant(get_class_static(), "LandCover", name, static_cast<int>(cover));
  }
}

void ClimateSettings::set_seed(std::int32_t seed) {
  auto settings = _sampling;
  settings.seed = seed;
  set_sampling(settings);
}

std::int32_t ClimateSettings::get_seed() const { return _sampling.seed; }

void ClimateSettings::set_moisture_frequency(float frequency) {
  auto settings = _sampling;
  settings.moisture_frequency = frequency;
  set_sampling(settings);
}

float ClimateSettings::get_moisture_frequency() const { return _sampling.moisture_frequency; }

void ClimateSettings::set_temperature_frequency(float frequency) {
  auto settings = _sampling;
  settings.temperature_frequency = frequency;
  set_sampling(settings);
}

float ClimateSettings::get_temperature_frequency() const { return _sampling.temperature_frequency; }

void ClimateSettings::set_moisture_cutoffs(Vector2 cutoffs) {
  auto thresholds = _thresholds;
  thresholds.dry_moisture = static_cast<float>(cutoffs.x);
  thresholds.wet_moisture = static_cast<float>(cutoffs.y);
  set_thresholds(thresholds);
}

Vector2 ClimateSettings::get_moisture_cutoffs() const {
  return Vector2(_thresholds.dry_moisture, _thresholds.wet_moisture);
}

void ClimateSettings::set_temperature_cutoffs(Vector2 cutoffs) {
  auto thresholds = _thresholds;
  thresholds.cold_temperature = static_cast<float>(cutoffs.x);
  thresholds.hot_temperature = static_cast<float>(cutoffs.y);
  set_thresholds(thresholds);
}

Vector2 ClimateSettings::get_temperature_cutoffs() const {
  return Vector2(_thresholds.cold_temperature, _thresholds.hot_temperature);
}

void ClimateSettings::set_elevation_cooling(float cooling) {
  if (!std::isfinite(cooling) || cooling < 0.0f) {
    printerr("Invalid elevation cooling. Supply a finite nonnegative rate.");
    return;
  }
  if (_elevation_cooling != cooling) {
    _elevation_cooling = cooling;
    emit_changed();
  }
}

float ClimateSettings::get_elevation_cooling() const { return _elevation_cooling; }

void ClimateSettings::set_river_moisture_boost(float boost) {
  if (!std::isfinite(boost) || boost < 0.0f || boost > 1.0f) {
    printerr("Invalid river moisture boost. Supply a value in [0, 1].");
    return;
  }
  if (_river_moisture_boost != boost) {
    _river_moisture_boost = boost;
    emit_changed();
  }
}

float ClimateSettings::get_river_moisture_boost() const { return _river_moisture_boost; }

void ClimateSettings::set_shore_moisture_boost(float boost) {
  if (!std::isfinite(boost) || boost < 0.0f || boost > 1.0f) {
    printerr("Invalid shoreline moisture boost. Supply a value in [0, 1].");
    return;
  }
  if (_shore_moisture_boost != boost) {
    _shore_moisture_boost = boost;
    emit_changed();
  }
}

float ClimateSettings::get_shore_moisture_boost() const { return _shore_moisture_boost; }

void ClimateSettings::set_sampling(ClimateSamplingSettings settings) {
  if (!settings.is_valid()) {
    printerr("Invalid climate noise frequency. Supply finite positive frequencies.");
    return;
  }
  if (_sampling != settings) {
    _sampling = settings;
    emit_changed();
  }
}

void ClimateSettings::set_thresholds(ClimateThresholds thresholds) {
  if (!thresholds.is_valid()) {
    printerr("Invalid climate cutoffs. Supply increasing moisture and temperature pairs in [0, 1].");
    return;
  }
  if (_thresholds != thresholds) {
    _thresholds = thresholds;
    emit_changed();
  }
}

}  // namespace sota
