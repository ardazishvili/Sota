#pragma once

#include <cstddef>
#include <functional>
#include <utility>
#include <vector>

namespace sota {

using RidgeVertexIndex = std::size_t;
// Each vertex is an index into the graph. Neighbours are restricted to the group.
using RidgeGraph = std::vector<std::vector<RidgeVertexIndex>>;
using RidgeGraphEdge = std::pair<RidgeVertexIndex, RidgeVertexIndex>;

std::vector<RidgeGraphEdge> trace_ridge_connections(
    const RidgeGraph& graph, const std::function<std::size_t(std::size_t)>& choose_neighbour);
std::vector<std::vector<RidgeVertexIndex>> ridge_components_without(
    const RidgeGraph& graph, RidgeVertexIndex removed);

}  // namespace sota
