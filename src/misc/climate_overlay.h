#pragma once

#include "misc/climate_settings.h"
#include "tal/arrays.h"
#include "tal/callable.h"

namespace sota {

class SotaMesh;

class ClimateOverlay {
 public:
  bool set_settings(const Ref<ClimateSettings>& settings, const Callable& refresh);
  Ref<ClimateSettings> settings() const { return _settings; }

  void clear() { _tiles.clear(); }
  TileClimate append(Biome biome, std::optional<ClimateSample> sample, const SotaMesh& mesh,
                     float river_proximity);
  TileClimate classify(Biome biome, std::optional<ClimateSample> sample, const SotaMesh& mesh,
                       float river_proximity) const;
  TileClimate classify(Biome biome, std::optional<ClimateSample> sample, float summit,
                       float river_proximity) const;
  void append(TileClimate climate);

  // Each record contains land_cover, in biome preview tile order.
  Array tiles() const { return _tiles.duplicate(true); }

 private:
  Ref<ClimateSettings> _settings;
  Array _tiles;
};

}  // namespace sota
