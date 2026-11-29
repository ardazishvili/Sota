#include "ridge_impl/ridge_set_maker.h"

#include <random>
#include <unordered_map>

#include "core/mesh.h"
#include "misc/tile.h"
#include "ridge_impl/ridge_mesh.h"

namespace sota {

RidgeGraph make_ridge_graph(const std::vector<RidgeMesh*>& meshes) {
  std::unordered_map<const TileMesh*, RidgeVertexIndex> indices;
  for (RidgeVertexIndex i = 0; i < meshes.size(); ++i) {
    indices.emplace(meshes[i], i);
  }

  RidgeGraph graph(meshes.size());
  for (RidgeVertexIndex i = 0; i < meshes.size(); ++i) {
    for (const auto* neighbour : meshes[i]->tile()->neighbours()) {
      const auto match = indices.find(neighbour);
      if (match != indices.end()) {
        graph[i].push_back(match->second);
      }
    }
  }
  return graph;
}

std::vector<RidgeConnection> RidgeSetMaker::construct(float offset) const {
  std::mt19937 random_generator(0);
  std::uniform_int_distribution<> int_dist(0, 1000);
  const auto edges = trace_ridge_connections(make_ridge_graph(_meshes), [&](std::size_t count) {
    return int_dist(random_generator) % count;
  });

  const auto to_ridge_vertex = [offset](RidgeMesh* mesh) {
    const Vector3 center = mesh->get_center();
    const SotaMesh* base = mesh->inner_mesh();
    const Vector3 position = center + base->get_base_normal_direction(center) * offset;
    return RidgeVertex(position, base->get_base_normal_direction(position));
  };
  std::vector<RidgeConnection> connections;
  connections.reserve(edges.size());
  for (const auto& [from, to] : edges) {
    connections.emplace_back(to_ridge_vertex(_meshes[from]), to_ridge_vertex(_meshes[to]));
  }
  return connections;
}

}  // namespace sota
