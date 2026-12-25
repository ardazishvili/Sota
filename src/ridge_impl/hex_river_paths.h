#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <utility>
#include <vector>

#include "misc/river_routing.h"

namespace sota {

using HexRiverRing = std::array<std::size_t, 12>;
using PerimeterRunoff = std::array<std::size_t, 12>;

struct HexRiverTile {
  HexRiverRing ring;
  std::vector<std::pair<std::size_t, std::size_t>> inlets;
  std::optional<std::size_t> outlet;
};

using HexRiverDirections = std::map<std::size_t, std::size_t>;
using HexRiverReaches = std::vector<std::pair<std::size_t, std::size_t>>;

inline void add_perimeter_reach(PerimeterRunoff& edges, std::size_t from, std::size_t to, std::size_t runoff,
                                const HexRiverRing* ring = nullptr, HexRiverReaches* reaches = nullptr) {
  const auto forward = (to + edges.size() - from) % edges.size();
  const bool clockwise = forward <= edges.size() - forward;
  const auto step = clockwise ? 1 : edges.size() - 1;
  while (from != to) {
    const auto next = (from + step) % edges.size();
    if (reaches && ring) {
      reaches->emplace_back((*ring)[from], (*ring)[next]);
    }
    edges[clockwise ? from : next] += runoff;
    from = next;
  }
}

// A crossing approached from the same corner on both tiles leaves a spur
// to the midpoint. Remove it unless it is a headwater, sink or mouth.
template <typename Node>
void prune_crossing_spurs(std::vector<Node>& nodes) {
  std::vector<std::size_t> pending;
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    if (!nodes[i].terminal && nodes[i].neighbours.size() == 1) {
      pending.push_back(i);
    }
  }
  while (!pending.empty()) {
    const auto id = pending.back();
    pending.pop_back();
    auto& node = nodes[id];
    if (node.terminal || node.neighbours.size() != 1) {
      continue;
    }
    const auto neighbour_id = node.neighbours.begin()->first;
    auto& neighbour = nodes[neighbour_id];
    neighbour.neighbours.erase(id);
    node.neighbours.clear();
    if (!neighbour.terminal && neighbour.neighbours.size() == 1) {
      pending.push_back(neighbour_id);
    }
  }
}

template <typename Node>
void build_hex_river_paths(std::vector<Node>& nodes, const std::map<int, HexRiverTile>& land,
                           const RiverRouting& routing, HexRiverDirections* directions = nullptr) {
  HexRiverReaches reaches;
  auto* directed_reaches = directions ? &reaches : nullptr;
  for (const auto& [id, tile] : land) {
    if (!tile.outlet && tile.inlets.empty()) {
      continue;
    }
    // A land sink ends at its strongest inlet. Other inlets join it via the perimeter.
    const auto outlet = tile.outlet ? *tile.outlet : std::max_element(
        tile.inlets.begin(), tile.inlets.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
    const auto position = [&tile](std::size_t node) {
      return static_cast<std::size_t>(std::find(tile.ring.begin(), tile.ring.end(), node) - tile.ring.begin());
    };
    const auto end = position(outlet);
    if (!tile.outlet) {
      nodes[outlet].terminal = true;
    }
    PerimeterRunoff edges{};
    if (tile.inlets.empty()) {
      const auto source = (end + 3) % tile.ring.size();
      nodes[tile.ring[source]].terminal = true;
      add_perimeter_reach(edges, source, end, routing.at(id).runoff, &tile.ring, directed_reaches);
    }
    for (const auto& [inlet, runoff] : tile.inlets) {
      add_perimeter_reach(edges, position(inlet), end, runoff, &tile.ring, directed_reaches);
    }
    for (std::size_t i = 0; i < edges.size(); ++i) {
      if (edges[i] == 0) {
        continue;
      }
      const auto first = tile.ring[i];
      const auto second = tile.ring[(i + 1) % edges.size()];
      auto& runoff = nodes[first].neighbours[second];
      runoff = std::max(runoff, edges[i]);
      nodes[second].neighbours[first] = runoff;
    }
  }
  prune_crossing_spurs(nodes);
  if (directions) {
    // A spur and the continuing reach can leave the same corner. Only the
    // surviving reach should determine the outgoing arm of the junction.
    directions->clear();
    for (const auto& [from, to] : reaches) {
      if (nodes[from].neighbours.contains(to)) {
        directions->try_emplace(from, to);
      }
    }
  }
}

}  // namespace sota
