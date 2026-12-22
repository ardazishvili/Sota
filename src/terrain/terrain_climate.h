#pragma once

#include <functional>

#include "terrain/terrain_settings.h"
#include "terrain/terrain_state.h"

namespace sota {

// Engine adapters supply their existing noise sampler through this boundary.
using GridClimateSample = std::function<std::optional<ClimateSample>(const geometry::Point&)>;

struct AtmosphericFields {
  TileMoistureField moisture;
  TileScalarField precipitation;
};

TileTemperatureField calculate_grid_temperature(const BaseTerrainGeometry& geometry,
                                                const TerrainSettings& settings, const GridClimateSample& sample);
AtmosphericFields calculate_grid_atmosphere(const BaseTerrainGeometry& geometry, const WaterFeatures& water,
                                            const TileTemperatureField& temperatures, const TerrainSettings& settings,
                                            const GridClimateSample& sample);

struct GridRiverSegment {
  geometry::Point start;
  geometry::Point end;
  float start_width;
  float end_width;
};

std::vector<GridRiverSegment> project_authored_rivers(const AuthoredRiverPaths& paths);
bool authored_river_protects_tile(const geometry::Point& center, const std::vector<GridRiverSegment>& segments,
                                  float diameter);
TileMoistureField calculate_grid_local_moisture(const BaseTerrainGeometry& geometry,
    const TileMoistureField& atmosphere, const TileScalarField& rivers, const TileScalarField& shores,
    const std::optional<AuthoredRiverPaths>& authored, const TerrainSettings& settings);

struct GridLandCoverFields {
  LandCoverField cover;
  TileFlagField snow;
};

GridLandCoverFields classify_grid_land_cover(const TileBiomeField& biomes, const HydrologyTerrain& hydrology,
    const TileTemperatureField& temperatures, const TileMoistureField& moisture, const TileIdSet& wet,
    const TerrainSettings& settings);

}  // namespace sota
