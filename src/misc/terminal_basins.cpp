#include "misc/terminal_basins.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <queue>
#include <utility>

namespace sota {
namespace {

std::map<int, int> drainage_owners(const RiverRouting& routing) {
  std::map<int, int> owners;
  for (const auto& [id, flow] : routing) {
    std::vector<int> path;
    int tile = id;
    while (owners.find(tile) == owners.end()) {
      const auto step = routing.find(tile);
      if (step == routing.end() || !step->second.downstream) {
        break;
      }
      path.push_back(tile);
      tile = *step->second.downstream;
    }
    const int owner = owners.try_emplace(tile, tile).first->second;
    for (const int member : path) {
      owners.emplace(member, owner);
    }
  }
  return owners;
}

TerminalBasin fill_basin(const HydrologyTerrain& terrain, const std::map<int, int>& owners, int sink,
                         TerminalBasinType type) {
  const float floor = terrain.at(sink).elevation;
  const float maximum_marsh_depth = 0.035f;
  TerminalBasin basin{type, sink, floor, {}, {}};

  using Step = std::pair<float, int>;
  std::priority_queue<Step, std::vector<Step>, std::greater<Step>> frontier;
  std::map<int, float> levels{{sink, floor}};
  std::map<int, int> previous;
  frontier.emplace(floor, sink);
  int outlet = sink;
  while (!frontier.empty()) {
    const auto [level, id] = frontier.top();
    frontier.pop();
    if (level != levels.at(id)) {
      continue;
    }
    const auto& tile = terrain.at(id);
    const auto owner = owners.find(id);
    if (tile.water || tile.boundary || (owner != owners.end() && owner->second != sink)) {
      basin.surface_elevation = level;
      outlet = id;
      break;
    }
    if (type == TerminalBasinType::Marsh && level > floor + maximum_marsh_depth) {
      basin.surface_elevation = floor + maximum_marsh_depth;
      break;
    }
    for (const int neighbor : tile.neighbours) {
      const float next_level = std::max(level, terrain.at(neighbor).elevation);
      const auto old_level = levels.find(neighbor);
      if (old_level == levels.end() || next_level < old_level->second) {
        levels[neighbor] = next_level;
        previous[neighbor] = id;
        frontier.emplace(next_level, neighbor);
      }
    }
  }

  if (outlet == sink && basin.surface_elevation == floor) {
    // A closed surface can have no outlet even after the basin is filled.
    basin.surface_elevation = floor + maximum_marsh_depth;
  }
  if (type == TerminalBasinType::Marsh) {
    basin.surface_elevation = std::min(basin.surface_elevation, floor + maximum_marsh_depth);
  }
  for (const auto& [id, level] : levels) {
    const auto owner = owners.find(id);
    if (owner != owners.end() && owner->second == sink && level < basin.surface_elevation) {
      basin.tiles.push_back(id);
    }
  }
  if (basin.tiles.empty()) {
    basin.tiles.push_back(sink);
    basin.surface_elevation = floor + 0.001f;
  }

  if (type == TerminalBasinType::Lake && outlet != sink) {
    const auto& target = terrain.at(outlet);
    const auto owner = owners.find(outlet);
    // Each overflow goes to an existing outlet or a lower terminal basin.
    // In particular, two adjacent lakes cannot send overflow to each other.
    if (target.water || target.boundary || (owner != owners.end() && (terrain.at(owner->second).water ||
                                                   terrain.at(owner->second).boundary ||
                                                   terrain.at(owner->second).elevation < floor))) {
      for (int tile = outlet; tile != sink; tile = previous.at(tile)) {
        basin.overflow.push_back(tile);
      }
      basin.overflow.push_back(sink);
      std::reverse(basin.overflow.begin(), basin.overflow.end());
    }
  }
  return basin;
}

}  // namespace

std::vector<TerminalBasin> build_terminal_basins(HydrologyTerrain& terrain, RiverRouting& routing,
                                                double marsh_threshold, double lake_threshold,
                                                const std::map<int, float>& weighted_runoff) {
  std::vector<TerminalBasin> basins;
  const auto owners = drainage_owners(routing);
  for (const auto& [id, flow] : routing) {
    const double runoff = weighted_runoff.empty() ? static_cast<double>(flow.runoff) : weighted_runoff.at(id);
    if (flow.downstream || terrain.at(id).boundary || runoff < marsh_threshold) {
      continue;
    }
    const auto type = runoff >= lake_threshold ? TerminalBasinType::Lake : TerminalBasinType::Marsh;
    basins.push_back(fill_basin(terrain, owners, id, type));
  }

  // A lake is ordinary water in the hydrology model. Keep basin geometry only to
  // determine its level and render its surface; classification and previews see
  // these tiles as part of the map's regular lake water.
  for (const auto& basin : basins) {
    if (basin.type == TerminalBasinType::Lake) {
      for (const int id : basin.tiles) {
        terrain.at(id).water = true;
      }
    }
  }

  bool changed_routing = false;
  for (const auto& basin : basins) {
    if (!basin.overflow.empty()) {
      const int outlet = basin.overflow.back();
      const auto receiver = routing.find(outlet);
      if (terrain.at(outlet).boundary && receiver != routing.end() && owners.at(outlet) == basin.sink) {
        receiver->second.downstream.reset();
      }
    }
    for (std::size_t i = 1; i < basin.overflow.size(); ++i) {
      routing.at(basin.overflow[i - 1]).downstream = basin.overflow[i];
      changed_routing = true;
    }
  }
  if (changed_routing) {
    accumulate_river_runoff(routing);
  }
  return basins;
}

}  // namespace sota
