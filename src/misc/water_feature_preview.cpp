#include "misc/water_feature_preview.h"

#include "tal/arrays.h"
#include "tal/godot_string.h"

namespace sota {

Dictionary make_water_feature_preview(const WaterFeatures& features, const RiverRouting& routing,
                                      const std::vector<int>& tile_ids, const std::vector<TerminalBasin>& basins) {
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

  Array terminal_basins;
  for (const auto& basin : basins) {
    if (basin.type != TerminalBasinType::Marsh) {
      continue;
    }
    IntArray tiles;
    for (const int id : basin.tiles) {
      tiles.push_back(indices.at(id));
    }
    IntArray overflow;
    for (const int id : basin.overflow) {
      overflow.push_back(indices.at(id));
    }
    Dictionary entry;
    entry["marsh"] = true;
    entry["sink"] = indices.at(basin.sink);
    entry["tiles"] = tiles;
    entry["overflow"] = overflow;
    terminal_basins.push_back(entry);
  }

  Dictionary preview;
  preview["bodies"] = bodies;
  preview["shorelines"] = shorelines;
  preview["rivers"] = rivers;
  preview["basins"] = terminal_basins;
  return preview;
}

}  // namespace sota
