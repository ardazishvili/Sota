#include "misc/climate_overlay.h"

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/variant/dictionary.hpp"
#endif

namespace sota {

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

void ClimateOverlay::append(Biome biome, std::optional<ClimateSample> sample) {
#ifdef SOTA_GDEXTENSION
  godot::Dictionary tile;
#else
  Dictionary tile;
#endif
  TileClimate climate;
  if (sample) {
    climate = classify_climate(biome, *sample, _settings->thresholds()).value_or(TileClimate{});
  }
  tile["land_cover"] = static_cast<int>(climate.land_cover);
  tile["snow_covered"] = climate.snow_covered;
  _tiles.push_back(tile);
}

}  // namespace sota
