#include "misc/water_feature_preview.h"

#include "tal/arrays.h"
#include "tal/godot_string.h"

namespace sota {

Dictionary make_water_feature_preview(const WaterFeatures& features, const RiverRouting& routing,
                                      const std::vector<int>& tile_ids, const std::vector<TerminalBasin>& basins,
                                      bool include_lake_basins) {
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
    if (basin.type != TerminalBasinType::Marsh && !include_lake_basins) {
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
    entry["marsh"] = basin.type == TerminalBasinType::Marsh;
    entry["sink"] = indices.at(basin.sink);
    entry["tiles"] = tiles;
    entry["overflow"] = overflow;
    entry["surface_elevation"] = basin.surface_elevation;
    terminal_basins.push_back(entry);
  }

  Dictionary preview;
  preview["bodies"] = bodies;
  preview["shorelines"] = shorelines;
  preview["rivers"] = rivers;
  preview["basins"] = terminal_basins;
  return preview;
}

Dictionary make_drainage_preview(const RiverRouting& routing, const std::vector<int>& tile_ids) {
  std::map<int, int> indices;
  int index = 0;
  for (const int id : tile_ids) {
    indices.emplace(id, index++);
  }
  IntArray downstream;
  IntArray runoff;
  for (const int id : tile_ids) {
    const auto flow = routing.find(id);
    if (flow == routing.end()) {
      downstream.push_back(-1);
      runoff.push_back(0);
      continue;
    }
    downstream.push_back(flow->second.downstream ? indices.at(*flow->second.downstream) : -1);
    runoff.push_back(static_cast<int>(flow->second.runoff));
  }
  Dictionary preview;
  preview["downstream"] = downstream;
  preview["runoff"] = runoff;
  return preview;
}

}  // namespace sota
