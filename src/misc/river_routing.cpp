#include "misc/river_routing.h"

#include <algorithm>
#include <queue>

namespace sota {

RiverRouting route_rivers(const HydrologyTerrain& terrain, std::size_t river_threshold) {
  RiverRouting routing;
  std::queue<int> flat_outlets;
  for (const auto& [id, tile] : terrain) {
    if (tile.water) {
      continue;
    }

    auto& flow = routing[id];
    std::optional<int> water_outlet;
    float lowest = tile.elevation;
    for (const int neighbour : tile.neighbours) {
      const auto& adjacent = terrain.at(neighbour);
      if (adjacent.elevation < lowest ||
          (flow.downstream && adjacent.elevation == lowest && neighbour < *flow.downstream)) {
        flow.downstream = neighbour;
        lowest = adjacent.elevation;
      }
      if (adjacent.water && (!water_outlet || neighbour < *water_outlet)) {
        water_outlet = neighbour;
      }
    }
    if (!flow.downstream) {
      flow.downstream = water_outlet;
    }
    if (flow.downstream) {
      flat_outlets.push(id);
    }
  }

  // Spread from outlets in tile-ID order. Each equal-height step leads to a tile reached earlier.
  const auto route_flat = [&terrain, &routing, &flat_outlets] {
    while (!flat_outlets.empty()) {
      const int id = flat_outlets.front();
      flat_outlets.pop();
      const auto& tile = terrain.at(id);
      for (const int neighbour : tile.neighbours) {
        const auto& adjacent = terrain.at(neighbour);
        if (!adjacent.water && adjacent.elevation == tile.elevation && !routing.at(neighbour).downstream) {
          routing.at(neighbour).downstream = id;
          flat_outlets.push(neighbour);
        }
      }
    }
  };
  route_flat();

  // An enclosed flat drains to its lowest-ID tile. Keep that tile marked as a sink.
  for (auto& [id, flow] : routing) {
    if (!flow.downstream) {
      flow.downstream = id;
      flat_outlets.push(id);
      route_flat();
      flow.downstream.reset();
    }
  }

  accumulate_river_runoff(routing, river_threshold);
  return routing;
}

void accumulate_river_runoff(RiverRouting& routing, std::size_t river_threshold) {
  for (auto& [id, flow] : routing) {
    flow.runoff = 1;
    flow.river = false;
  }
  std::map<int, std::size_t> upstream_counts;
  for (const auto& [id, flow] : routing) {
    upstream_counts.try_emplace(id, 0);
    if (flow.downstream && routing.contains(*flow.downstream)) {
      ++upstream_counts[*flow.downstream];
    }
  }
  std::queue<int> ready;
  for (const auto& [id, count] : upstream_counts) {
    if (count == 0) {
      ready.push(id);
    }
  }
  while (!ready.empty()) {
    auto& flow = routing.at(ready.front());
    ready.pop();
    if (!flow.downstream) {
      continue;
    }
    flow.river = flow.runoff >= river_threshold;
    const int downstream = *flow.downstream;
    if (auto receiver = routing.find(downstream); receiver != routing.end()) {
      receiver->second.runoff += flow.runoff;
      if (--upstream_counts.at(downstream) == 0) {
        ready.push(downstream);
      }
    }
  }
}

std::map<int, float> accumulate_weighted_runoff(const RiverRouting& routing,
                                                const std::map<int, float>& local_runoff) {
  auto runoff = local_runoff;
  std::vector<int> order;
  order.reserve(routing.size());
  for (const auto& [id, flow] : routing) {
    order.push_back(id);
    runoff.try_emplace(id, 0.0f);
  }
  std::sort(order.begin(), order.end(), [&routing](int a, int b) {
    return routing.at(a).runoff < routing.at(b).runoff ||
           (routing.at(a).runoff == routing.at(b).runoff && a < b);
  });
  for (const int id : order) {
    const auto downstream = routing.at(id).downstream;
    if (downstream && routing.contains(*downstream)) {
      runoff.at(*downstream) += runoff.at(id);
    }
  }
  return runoff;
}

void select_river_channels(RiverRouting& routing, double runoff_threshold, std::size_t target_length,
                           const std::map<int, float>& weighted_runoff) {
  const auto runoff = [&routing, &weighted_runoff](int id) -> double {
    return weighted_runoff.empty() ? static_cast<double>(routing.at(id).runoff) : weighted_runoff.at(id);
  };
  std::map<int, std::vector<int>> tributaries;
  std::queue<std::pair<int, std::size_t>> frontier;
  for (auto& [id, flow] : routing) {
    flow.river = false;
    if (!flow.downstream) {
      continue;
    }
    const auto outlet = routing.find(*flow.downstream);
    if (outlet == routing.end() || !outlet->second.downstream) {
      if (runoff(id) >= runoff_threshold) {
        frontier.emplace(id, 1);
      }
    } else {
      tributaries[*flow.downstream].push_back(id);
    }
  }

  // Grow from outlets toward headwaters so changing length keeps the mouths connected.
  while (!frontier.empty()) {
    const auto [id, length] = frontier.front();
    frontier.pop();
    routing.at(id).river = true;
    const auto incoming = tributaries.find(id);
    if (length >= target_length || incoming == tributaries.end()) {
      continue;
    }

    int main_channel = incoming->second.front();
    for (const int upstream : incoming->second) {
      if (runoff(upstream) > runoff(main_channel)) {
        main_channel = upstream;
      }
    }
    for (const int upstream : incoming->second) {
      if (upstream == main_channel || runoff(upstream) >= runoff_threshold) {
        frontier.emplace(upstream, length + 1);
      }
    }
  }
}

std::map<int, float> river_proximity(const HydrologyTerrain& terrain, const RiverRouting& routing) {
  std::vector<int> sources;
  for (const auto& [id, flow] : routing) {
    if (flow.river) {
      sources.push_back(id);
      if (routing.contains(*flow.downstream)) {
        sources.push_back(*flow.downstream);
      }
    }
  }
  return tile_proximity(terrain, sources);
}

std::map<int, float> tile_proximity(const HydrologyTerrain& terrain, const std::vector<int>& sources) {
  constexpr int reach = 3;
  std::map<int, float> proximity;
  std::queue<std::pair<int, int>> frontier;
  for (const int id : sources) {
    if (proximity.try_emplace(id, 1.0f).second) {
      frontier.emplace(id, 0);
    }
  }

  while (!frontier.empty()) {
    const auto [id, distance] = frontier.front();
    frontier.pop();
    const int next_distance = distance + 1;
    if (next_distance == reach) {
      continue;
    }
    const float influence = 1.0f - static_cast<float>(next_distance) / reach;
    for (const int neighbour : terrain.at(id).neighbours) {
      if (!terrain.at(neighbour).water && proximity.try_emplace(neighbour, influence).second) {
        frontier.emplace(neighbour, next_distance);
      }
    }
  }
  return proximity;
}

}  // namespace sota
