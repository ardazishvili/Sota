#include "misc/climate_overlay.h"

#include <algorithm>

#include "core/mesh.h"

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/variant/dictionary.hpp"
#endif

namespace sota {
namespace {

float summit_elevation(const SotaMesh& mesh) {
  const bool flat = mesh.get_orientation() == Orientation::Plane;
  const auto datum = flat ? mesh.base().center().y : 1.0;
  float highest = 0.0f;
  for (const Vector3& vertex : mesh.get_vertices()) {
    const auto height = flat ? vertex.y : vertex.length();
    highest = std::max(highest, static_cast<float>(height - datum));
  }
  return highest;
}

}  // namespace

bool ClimateOverlay::set_settings(const Ref<ClimateSettings>& settings, const Callable& refresh) {
  if (_settings == settings) {
    return false;
  }
  if (_settings.is_valid()) {
    _settings->disconnect("changed", refresh);
  }
  _settings = settings;
  if (_settings.is_valid()) {
    _settings->connect("changed", refresh);
  }
  return true;
}

TileClimate ClimateOverlay::append(Biome biome, std::optional<ClimateSample> sample, const SotaMesh& mesh,
                                   float river_proximity) {
  const auto climate = classify(biome, sample, mesh, river_proximity);
  append(climate);
  return climate;
}

TileClimate ClimateOverlay::classify(Biome biome, std::optional<ClimateSample> sample, const SotaMesh& mesh,
                                     float river_proximity) const {
  return classify(biome, sample, summit_elevation(mesh), river_proximity);
}

TileClimate ClimateOverlay::classify(Biome biome, std::optional<ClimateSample> sample, float summit,
                                     float river_proximity) const {
  TileClimate climate;
  if (sample) {
    sample->moisture = std::min(1.0f, sample->moisture + river_proximity * _settings->get_river_moisture_boost());
    const float cooling = _settings->get_elevation_cooling();
    if (cooling > 0.0f) {
      *sample = cool_at_elevation(*sample, summit, cooling);
    }
    climate = classify_climate(biome, *sample, _settings->thresholds()).value_or(TileClimate{});
  }
  return climate;
}

void ClimateOverlay::append(TileClimate climate) {
#ifdef SOTA_GDEXTENSION
  godot::Dictionary tile;
#else
  Dictionary tile;
#endif
  tile["land_cover"] = static_cast<int>(climate.land_cover);
  if (climate.sample) {
    tile["temperature"] = climate.sample->temperature;
    tile["moisture"] = climate.sample->moisture;
  }
  _tiles.push_back(tile);
}

}  // namespace sota
