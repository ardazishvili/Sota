#include <doctest/doctest.h>

#include <algorithm>
#include <set>
#include <vector>

#include "ridge_impl/ridge_graph.h"

namespace {

using sota::RidgeGraph;
using sota::RidgeGraphEdge;
using sota::RidgeVertexIndex;
using sota::ridge_components_without;
using sota::trace_ridge_connections;

std::size_t choose_first(std::size_t count) {
  REQUIRE(count > 0);
  return 0;
}

void check_connections(const RidgeGraph& graph, const std::vector<RidgeGraphEdge>& connections) {
  std::set<RidgeGraphEdge> unique;
  std::set<RidgeVertexIndex> departed;
  for (const auto& [from, to] : connections) {
    REQUIRE(from < graph.size());
    REQUIRE(to < graph.size());
    CHECK(from != to);
    CHECK(std::find(graph[from].begin(), graph[from].end(), to) != graph[from].end());
    CHECK(unique.emplace(std::min(from, to), std::max(from, to)).second);
    CHECK(departed.insert(from).second);
    CHECK_FALSE(departed.contains(to));
  }
}

}  // namespace

TEST_CASE("An isolated ridge tile has no connections or groups after removal") {
  const RidgeGraph graph{{}};
  const auto unexpected_choice = [](std::size_t) -> std::size_t {
    FAIL("An isolated tile has no neighbour to choose");
    return 0;
  };
  CHECK(trace_ridge_connections({}, unexpected_choice).empty());
  CHECK(trace_ridge_connections(graph, unexpected_choice).empty());
  CHECK(ridge_components_without(graph, 0).empty());
}

TEST_CASE("Ridge traversal follows a chain and removing a tile splits the chain") {
  const RidgeGraph graph{{1}, {0, 2}, {1, 3}, {2}};
  const std::vector<RidgeGraphEdge> expected{{0, 1}, {1, 2}, {3, 2}};
  const std::vector<std::vector<RidgeVertexIndex>> groups{{0}, {2, 3}};
  const auto connections = trace_ridge_connections(graph, choose_first);
  CHECK(connections == expected);
  check_connections(graph, connections);
  CHECK(ridge_components_without(graph, 1) == groups);
}

TEST_CASE("Ridge routes can meet at a branch and removing it separates the leaves") {
  const RidgeGraph graph{{1, 2, 3}, {0}, {0}, {0}};
  const std::vector<RidgeGraphEdge> expected{{1, 0}, {2, 0}, {0, 3}};
  const std::vector<std::vector<RidgeVertexIndex>> groups{{1}, {2}, {3}};
  const auto connections = trace_ridge_connections(graph, choose_first);
  CHECK(connections == expected);
  check_connections(graph, connections);
  CHECK(ridge_components_without(graph, 0) == groups);
}

TEST_CASE("Ridge traversal terminates on a cycle with either neighbour choice") {
  const RidgeGraph graph{{1, 3}, {0, 2}, {1, 3}, {0, 2}};
  const std::vector<RidgeGraphEdge> around_cycle{{0, 1}, {1, 2}, {2, 3}};
  const std::vector<RidgeGraphEdge> shortcut{{0, 3}, {1, 2}};
  const std::vector<std::vector<RidgeVertexIndex>> groups{{0, 3, 2}};
  const auto first = trace_ridge_connections(graph, choose_first);
  const auto last = trace_ridge_connections(graph, [](std::size_t count) { return count - 1; });
  CHECK(first == around_cycle);
  CHECK(last == shortcut);
  check_connections(graph, first);
  check_connections(graph, last);
  CHECK(ridge_components_without(graph, 1) == groups);
}
