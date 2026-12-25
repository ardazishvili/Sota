#include <doctest/doctest.h>

#include "ridge_impl/hex_river_paths.h"

using namespace sota;

namespace {
struct PathNode {
  std::map<std::size_t, std::size_t> neighbours;
  bool terminal = false;
  bool operator==(const PathNode&) const = default;
};
}

TEST_CASE("Hex perimeter paths choose a deterministic direction and accumulate runoff") {
  PerimeterRunoff edges{};
  add_perimeter_reach(edges, 1, 7, 3);
  add_perimeter_reach(edges, 4, 7, 5);
  CHECK(edges == PerimeterRunoff{0, 3, 3, 3, 8, 8, 8, 0, 0, 0, 0, 0});
  PerimeterRunoff reverse{};
  add_perimeter_reach(reverse, 1, 11, 4);
  CHECK(reverse == PerimeterRunoff{4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4});
}

TEST_CASE("Pruned hex crossings preserve the outlet in either tile order") {
  const HexRiverTile upstream{{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}, {}, 1};
  const HexRiverTile downstream{{2, 1, 0, 12, 13, 14, 15, 16, 17, 18, 19, 20}, {{1, 4}}, 19};
  for (const int source : {0, 1}) {
    const int receiver = 1 - source;
    const std::map<int, HexRiverTile> land{{source, upstream}, {receiver, downstream}};
    const RiverRouting routing{{source, {receiver, 4, true}}, {receiver, {2, 4, true}}};
    std::vector<PathNode> nodes(21);
    nodes[19].terminal = true;
    HexRiverDirections directions;
    build_hex_river_paths(nodes, land, routing, &directions);
    // Both paths use corner 2. Midpoint 1 is a spur, leaving 3 -> 2 -> 20.
    CHECK(nodes[1].neighbours.empty());
    CHECK(nodes[2].neighbours.size() == 2);
    CHECK_FALSE(directions.contains(1));
    REQUIRE(directions.contains(2));
    CHECK(directions.at(2) == 20);
    CHECK(directions.at(3) == 2);
  }
}

TEST_CASE("Hex edge tributaries remain connected to the coastal mouth after spur removal") {
  const std::map<int, HexRiverTile> land{
      {0, {{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}, {}, 1}},
      {1, {{2, 1, 0, 12, 13, 14, 15, 16, 17, 18, 19, 20}, {{1, 4}, {16, 7}}, 14}},
      {2, {{17, 16, 15, 21, 22, 23, 24, 25, 26, 27, 28, 29}, {}, 16}},
  };
  const RiverRouting routing{{0, {1, 4, true}}, {1, {3, 12, true}}, {2, {1, 7, true}}};
  std::vector<PathNode> nodes(30);
  nodes[14].terminal = true;
  auto repeated = nodes;
  build_hex_river_paths(nodes, land, routing);
  build_hex_river_paths(repeated, land, routing);
  CHECK(nodes == repeated);
  CHECK(nodes[4].terminal);
  CHECK(nodes[22].terminal);
  CHECK(nodes[14].terminal);
  CHECK(nodes[16].neighbours.empty());
  CHECK(nodes[14].neighbours.size() == 2);
  std::vector<std::size_t> pending{14};
  std::vector<bool> reached(nodes.size());
  reached[14] = true;
  while (!pending.empty()) {
    const auto id = pending.back();
    pending.pop_back();
    for (const auto& [next, runoff] : nodes[id].neighbours) {
      CHECK(nodes[next].neighbours.at(id) == runoff);
      if (!reached[next]) {
        reached[next] = true;
        pending.push_back(next);
      }
    }
  }
  CHECK(reached[4]);
  CHECK(reached[22]);
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    if (!nodes[i].neighbours.empty()) CHECK(reached[i]);
  }
}
