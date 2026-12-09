#include "misc/water_features.h"

#include <algorithm>
#include <array>
#include <set>
#include <utility>

namespace sota {

WaterFeatures classify_water_features(const HydrologyTerrain& terrain, TerrainTopology topology) {
  WaterFeatures features;
  std::set<int> visited_water;
  for (const auto& [id, tile] : terrain) {
    if (!tile.water || !visited_water.insert(id).second) {
      continue;
    }

    WaterBody body{WaterBodyType::Lake, {id}, {}};
    for (std::size_t i = 0; i < body.tiles.size(); ++i) {
      const int water_id = body.tiles[i];
      const auto& water_tile = terrain.at(water_id);
      if (topology == TerrainTopology::Bounded && water_tile.boundary) {
        body.type = WaterBodyType::Ocean;
      }
      for (const int neighbour : water_tile.neighbours) {
        if (!terrain.at(neighbour).water) {
          features.shorelines.push_back({neighbour, water_id});
        } else if (visited_water.insert(neighbour).second) {
          body.tiles.push_back(neighbour);
        }
      }
    }
    features.bodies.push_back(std::move(body));
  }

  if (topology == TerrainTopology::Closed && !features.bodies.empty()) {
    // Components are discovered in ascending tile ID order. The first largest one wins a tie.
    const auto largest = std::max_element(
        features.bodies.begin(), features.bodies.end(),
        [](const WaterBody& a, const WaterBody& b) { return a.tiles.size() < b.tiles.size(); });
    largest->type = WaterBodyType::Ocean;
  }
  constexpr std::array lake_merits{"Resilience", "Patience", "Kindness", "Humility", "Generosity", "Gratitude"};
  constexpr std::array ocean_merits{"Courage", "Wisdom", "Justice", "Integrity", "Fortitude", "Compassion"};
  std::size_t lake_count = 0;
  std::size_t ocean_count = 0;
  for (auto& body : features.bodies) {
    const bool ocean = body.type == WaterBodyType::Ocean;
    const auto& merits = ocean ? ocean_merits : lake_merits;
    const std::size_t index = ocean ? ocean_count++ : lake_count++;
    body.name = ocean ? "Ocean of " : "Lake of ";
    body.name += merits[index % merits.size()];
    if (index >= merits.size()) {
      body.name += " " + std::to_string(index / merits.size() + 1);
    }
  }

  return features;
}

}  // namespace sota
