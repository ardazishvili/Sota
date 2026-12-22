#include "terrain/terrain_surface.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <utility>

namespace sota {
namespace {

using EdgeKey = std::pair<int, int>;
using TileEdge = std::pair<TileId, std::size_t>;

LandCover substrate_cover(const TerrainState& inputs, const TerrainSettings& settings, TileId id) {
  if (!inputs.land_cover || !inputs.land_cover->contains(id)) {
    return LandCover::GRASSLAND;
  }
  const auto cover = inputs.land_cover->at(id);
  if (cover != LandCover::NONE) {
    return cover;
  }
  if (!inputs.temperature || !inputs.local_moisture ||
      !inputs.temperature->contains(id) || !inputs.local_moisture->contains(id)) {
    return LandCover::GRASSLAND;
  }
  return classify_climate(Biome::PLAIN, {inputs.local_moisture->at(id), inputs.temperature->at(id)},
                          settings.climate_thresholds).value_or(TileClimate{}).land_cover;
}

// Adjacent tile corners may differ slightly after native floating-point geometry construction.
std::map<EdgeKey, TileEdge>::iterator matching_edge(std::map<EdgeKey, TileEdge>& unpaired, EdgeKey key) {
  for (int y = -1; y <= 1; ++y) {
    for (int x = -1; x <= 1; ++x) {
      auto found = unpaired.find({key.first + x, key.second + y});
      if (found != unpaired.end()) {
        return found;
      }
    }
  }
  return unpaired.end();
}

}  // namespace

TerrainSurfaceAttributes calculate_grid_surface_attributes(const TerrainState& inputs,
    const TerrainSettings& settings, const std::vector<TileId>& ids) {
  TerrainSurfaceAttributes result;
  if (!inputs.base_geometry || !inputs.final_geometry || !inputs.base_biomes ||
      !std::isfinite(settings.tile_diameter) || settings.tile_diameter <= 0.0f) {
    return result;
  }
  const float diameter = settings.tile_diameter;
  const float apothem = diameter * std::sqrt(3.0) * 0.25;
  const float width = settings.surface_blend_width * diameter;
  std::map<EdgeKey, TileEdge> unpaired;
  for (const auto id : ids) {
    const auto& base = inputs.base_geometry->at(id);
    const auto& triangles = inputs.final_geometry->at(id);
    auto& attributes = result[id];
    attributes.surface_cover = substrate_cover(inputs, settings, id);
    attributes.blend_inner_radius = std::max(apothem - width, 0.0f);
    attributes.blend_outer_radius = std::max(apothem + width, diameter * 0.51f);
    attributes.snow_coverage = inputs.snow_potential && inputs.snow_potential->contains(id) &&
                               inputs.snow_potential->at(id);
    if (attributes.snow_coverage && inputs.base_biomes->at(id) == Biome::MOUNTAIN && !triangles.empty()) {
      float low = std::numeric_limits<float>::max();
      float high = std::numeric_limits<float>::lowest();
      for (const auto& triangle : triangles) {
        for (const auto& point : triangle) {
          low = std::min(low, static_cast<float>(point.y));
          high = std::max(high, static_cast<float>(point.y));
        }
      }
      attributes.mountain_snowline = std::array<float, 2>{low + (high - low) * 0.43f,
                                                        low + (high - low) * 0.76f};
    }
    const auto& corners = base.corners;
    attributes.blend_neighbours.resize(corners.size());
    // The final demo treats exposed water banks as substrate, so every tile participates.
    for (std::size_t edge = 0; edge < corners.size(); ++edge) {
      const auto& first = corners[edge];
      const auto& second = corners[(edge + 1) % corners.size()];
      const float scale = 1024.0f / diameter;
      const float x = (static_cast<float>(first.x) + static_cast<float>(second.x)) * 0.5f;
      const float z = (static_cast<float>(first.z) + static_cast<float>(second.z)) * 0.5f;
      const EdgeKey key{static_cast<int>(std::round(x * scale)), static_cast<int>(std::round(z * scale))};
      const auto other = matching_edge(unpaired, key);
      if (other == unpaired.end()) {
        unpaired.emplace(key, TileEdge{id, edge});
      } else {
        const auto [other_id, other_edge] = other->second;
        result.at(other_id).blend_neighbours[other_edge] = id;
        attributes.blend_neighbours[edge] = other_id;
        unpaired.erase(other);
      }
    }
  }
  return result;
}

}  // namespace sota
