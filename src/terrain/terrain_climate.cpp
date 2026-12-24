#include "terrain/terrain_climate.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace sota {
namespace {

struct GridLatitude {
  float north = std::numeric_limits<float>::max();
  float south = std::numeric_limits<float>::lowest();

  explicit GridLatitude(const BaseTerrainGeometry& geometry) {
    for (const auto& [id, tile] : geometry) {
      north = std::min(north, static_cast<float>(tile.center.z));
      south = std::max(south, static_cast<float>(tile.center.z));
    }
  }

  float at(const geometry::Point& center) const {
    return south > north ? (static_cast<float>(center.z) - north) / (south - north) : 0.5f;
  }
};

float distance(const geometry::Point& a, const geometry::Point& b) {
  // Match the native single-precision grid sampler and distance arithmetic.
  const float x = static_cast<float>(a.x) - static_cast<float>(b.x);
  const float y = static_cast<float>(a.y) - static_cast<float>(b.y);
  const float z = static_cast<float>(a.z) - static_cast<float>(b.z);
  return std::sqrt(x * x + y * y + z * z);
}

}  // namespace

TileTemperatureField calculate_grid_temperature(const BaseTerrainGeometry& geometry,
                                                const TerrainSettings& settings, const GridClimateSample& sample) {
  TileTemperatureField temperatures;
  const GridLatitude latitude(geometry);
  for (const auto& [id, tile] : geometry) {
    const auto climate = sample(tile.center).value_or(ClimateSample{0.5f, 0.5f});
    const float temperature = std::lerp(0.10f, 0.95f, latitude.at(tile.center)) +
                              0.20f * (2.0f * climate.temperature - 1.0f) - tile.summit * settings.elevation_cooling;
    temperatures.emplace(id, std::clamp(temperature, 0.0f, 1.0f));
  }
  return temperatures;
}

AtmosphericFields calculate_grid_atmosphere(const BaseTerrainGeometry& geometry, const WaterFeatures& water,
                                            const TileTemperatureField& temperatures, const TerrainSettings& settings,
                                            const GridClimateSample& sample) {
  AtmosphericFields fields;
  std::vector<geometry::Point> oceans;
  for (const auto& body : water.bodies) {
    if (body.type == WaterBodyType::Ocean) {
      for (const int id : body.tiles) {
        oceans.push_back(geometry.at(id).center);
      }
    }
  }
  const GridLatitude latitude(geometry);
  const float reach = 4.0f * settings.tile_diameter;
  for (const auto& [id, tile] : geometry) {
    const auto& center = tile.center;
    float nearest = std::numeric_limits<float>::infinity();
    for (const auto& ocean : oceans) {
      nearest = std::min(nearest, distance(center, ocean));
    }
    const float influence = reach > 0.0f ? std::exp(-nearest / reach) : 0.0f;
    const auto climate = sample(center).value_or(ClimateSample{0.5f, 0.5f});
    float humidity = std::lerp(0.55f * climate.moisture, 0.75f + 0.25f * climate.moisture, influence);
    if (settings.latitude_moisture) {
      const float position = latitude.at(center);
      const auto north = sample({center.x, 0.0, 0.0}).value_or(climate);
      const auto south = sample({center.x, 0.0, 6.0f * settings.tile_diameter}).value_or(climate);
      const float variation = std::lerp(north.moisture, south.moisture, position) - 0.5f;
      humidity = std::clamp(0.8f * (position + settings.moisture_gradient_irregularity * variation), 0.0f, 1.0f);
    }
    fields.moisture.emplace(id, humidity);
    fields.precipitation.emplace(id, humidity * std::lerp(1.0f, 0.55f, temperatures.at(id)));
  }
  return fields;
}

namespace {

struct ProjectedDistance {
  float along;
  float squared;
};

ProjectedDistance projected_distance(const geometry::Point& point, const GridRiverSegment& segment) {
  const float start_x = static_cast<float>(segment.start.x);
  const float start_z = static_cast<float>(segment.start.z);
  const float x = static_cast<float>(segment.end.x) - start_x;
  const float z = static_cast<float>(segment.end.z) - start_z;
  const float px = static_cast<float>(point.x);
  const float pz = static_cast<float>(point.z);
  const float along = std::clamp(((px - start_x) * x + (pz - start_z) * z) / (x * x + z * z), 0.0f, 1.0f);
  const float dx = px - (start_x + x * along);
  const float dz = pz - (start_z + z * along);
  return {along, dx * dx + dz * dz};
}

float authored_proximity(const geometry::Point& center, const std::vector<GridRiverSegment>& segments, float diameter) {
  if (diameter <= 0.0f) {
    return 0.0f;
  }
  float proximity = 0.0f;
  for (const auto& segment : segments) {
    const auto distance = projected_distance(center, segment);
    const float width = std::lerp(segment.start_width, segment.end_width, distance.along);
    const float reach = width < 0.0f ? diameter * 2.5f
        : std::clamp(diameter * 0.6f + width * 14.0f, diameter * 0.6f, diameter * 2.5f);
    const float influence = std::max(0.0f, 1.0f - std::sqrt(distance.squared) / reach);
    proximity = std::max(proximity, influence * influence * (3.0f - 2.0f * influence));
  }
  return proximity;
}

}  // namespace

std::vector<GridRiverSegment> project_authored_rivers(const AuthoredRiverPaths& paths) {
  std::vector<GridRiverSegment> segments;
  for (const auto& path : paths) {
    for (std::size_t index = 1; index < path.points.size(); ++index) {
      const auto& start = path.points[index - 1];
      const auto& end = path.points[index];
      const float dx = static_cast<float>(end.x) - static_cast<float>(start.x);
      const float dz = static_cast<float>(end.z) - static_cast<float>(start.z);
      if (dx * dx + dz * dz == 0.0f) {
        continue;
      }
      const float start_width = path.widths.empty() ? -1.0f : path.widths.at(index - 1);
      const float end_width = path.widths.empty() ? -1.0f : path.widths.at(index);
      segments.push_back({start, end, start_width, end_width});
    }
  }
  return segments;
}

bool authored_river_protects_tile(const geometry::Point& center, const std::vector<GridRiverSegment>& segments,
                                  float diameter) {
  for (const auto& segment : segments) {
    const float radius = (diameter + std::max({0.0f, segment.start_width, segment.end_width})) * 0.5f;
    if (projected_distance(center, segment).squared <= radius * radius) {
      return true;
    }
  }
  return false;
}

TileMoistureField calculate_grid_local_moisture(const BaseTerrainGeometry& geometry,
    const TileMoistureField& atmosphere, const TileScalarField& rivers, const TileScalarField& shores,
    const std::optional<AuthoredRiverPaths>& authored, const TerrainSettings& settings) {
  const auto segments = authored ? project_authored_rivers(*authored) : std::vector<GridRiverSegment>{};
  TileMoistureField local;
  for (const auto& [id, tile] : geometry) {
    const float river = authored ? authored_proximity(tile.center, segments, settings.tile_diameter) : rivers.at(id);
    local.emplace(id, std::clamp(atmosphere.at(id) + shores.at(id) * settings.shore_moisture_boost +
                                 river * settings.river_moisture_boost, 0.0f, 1.0f));
  }
  return local;
}

GridLandCoverFields classify_grid_land_cover(const TileBiomeField& biomes, const HydrologyTerrain& hydrology,
    const TileTemperatureField& temperatures, const TileMoistureField& moisture, const TileIdSet& wet,
    const TerrainSettings& settings) {
  GridLandCoverFields fields;
  const auto& thresholds = settings.climate_thresholds;
  for (const auto& [id, biome] : biomes) {
    const bool land = biome != Biome::WATER && !wet.contains(id);
    const float temperature = temperatures.at(id);
    const float humidity = moisture.at(id);
    const auto cover = land ? classify_climate(Biome::PLAIN, {humidity, temperature}, thresholds)
                                  .value_or(TileClimate{}).land_cover : LandCover::NONE;
    fields.cover.emplace(id, cover);
    fields.snow.emplace(id, land && temperature < thresholds.cold_temperature && humidity >= thresholds.dry_moisture);
  }
  if (settings.restrict_tundra_neighbors) {
    const auto original = fields.cover;
    for (auto& [id, cover] : fields.cover) {
      if (original.at(id) != LandCover::TUNDRA) {
        continue;
      }
      for (const int neighbor : hydrology.at(id).neighbours) {
        const auto adjacent = original.at(neighbor);
        if (adjacent != LandCover::NONE && adjacent != LandCover::TUNDRA &&
            adjacent != LandCover::BOREAL_FOREST && adjacent != LandCover::COLD_DESERT) {
          cover = LandCover::BOREAL_FOREST;
          break;
        }
      }
    }
  }
  return fields;
}

}  // namespace sota
