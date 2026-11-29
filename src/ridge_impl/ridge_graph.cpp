#include "ridge_impl/ridge_graph.h"

#include <algorithm>
#include <numeric>

namespace sota {

std::vector<RidgeGraphEdge> trace_ridge_connections(
    const RidgeGraph& graph, const std::function<std::size_t(std::size_t)>& choose_neighbour) {
  std::vector<RidgeVertexIndex> by_degree(graph.size());
  std::iota(by_degree.begin(), by_degree.end(), RidgeVertexIndex{0});
  std::stable_sort(by_degree.begin(), by_degree.end(), [&](RidgeVertexIndex lhs, RidgeVertexIndex rhs) {
    return graph[lhs].size() < graph[rhs].size();
  });

  // Pair low- and high-degree vertices as ridge endpoints, with at most 35 walks.
  const std::size_t walk_count = std::min<std::size_t>(35, by_degree.size() / 2);
  std::vector<bool> departed(graph.size(), false);
  std::vector<RidgeGraphEdge> connections;
  for (std::size_t i = 0; i < walk_count; ++i) {
    auto current = by_degree[i];
    const auto target = by_degree[by_degree.size() - 1 - i];
    while (current != target && !departed[current]) {
      // A previous endpoint can become a junction, but a walk cannot return to a
      // vertex it has already left.
      departed[current] = true;
      std::vector<RidgeVertexIndex> candidates;
      for (const auto neighbour : graph[current]) {
        if (!departed[neighbour]) {
          candidates.push_back(neighbour);
        }
      }
      if (candidates.empty()) {
        break;
      }
      const auto next = candidates[choose_neighbour(candidates.size())];
      connections.emplace_back(current, next);
      current = next;
    }
  }
  return connections;
}

std::vector<std::vector<RidgeVertexIndex>> ridge_components_without(
    const RidgeGraph& graph, RidgeVertexIndex removed) {
  std::vector<bool> visited(graph.size(), false);
  visited.at(removed) = true;
  std::vector<std::vector<RidgeVertexIndex>> components;
  for (RidgeVertexIndex root = 0; root < graph.size(); ++root) {
    if (visited[root]) {
      continue;
    }
    auto& component = components.emplace_back();
    std::vector<RidgeVertexIndex> pending{root};
    while (!pending.empty()) {
      const auto current = pending.back();
      pending.pop_back();
      if (visited[current]) {
        continue;
      }
      visited[current] = true;
      component.push_back(current);
      pending.insert(pending.end(), graph[current].rbegin(), graph[current].rend());
    }
  }
  return components;
}

}  // namespace sota
