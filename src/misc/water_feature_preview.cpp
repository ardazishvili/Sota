#include "misc/water_feature_preview.h"

#include "tal/arrays.h"
#include "tal/godot_string.h"

namespace sota {

Dictionary make_water_feature_preview(const WaterFeatures& features, const RiverRouting& routing,
                                      const std::vector<int>& tile_ids) {
  std::map<int, int> indices;
  int index = 0;
  for (const int id : tile_ids) {
    indices.emplace(id, index++);
  }

  Array bodies;
  for (const auto& body : features.bodies) {
    IntArray tiles;
    for (const int id : body.tiles) {
      tiles.push_back(indices.at(id));
    }
    Dictionary entry;
    entry["name"] = String(body.name.c_str());
    entry["ocean"] = body.type == WaterBodyType::Ocean;
    entry["tiles"] = tiles;
    bodies.push_back(entry);
  }

  IntArray shorelines;
  for (const auto& edge : features.shorelines) {
    shorelines.push_back(indices.at(edge.land_tile));
    shorelines.push_back(indices.at(edge.water_tile));
  }

  IntArray rivers;
  for (const auto& [id, flow] : routing) {
    if (flow.river) {
      rivers.push_back(indices.at(id));
      rivers.push_back(indices.at(*flow.downstream));
    }
  }

  Dictionary preview;
  preview["bodies"] = bodies;
  preview["shorelines"] = shorelines;
  preview["rivers"] = rivers;
  return preview;
}

}  // namespace sota
