#pragma once

#include <vector>

#include "ridge_impl/ridge_connection.h"
#include "ridge_impl/ridge_graph.h"

namespace sota {

class RidgeMesh;

RidgeGraph make_ridge_graph(const std::vector<RidgeMesh*>& meshes);

class RidgeSetMaker {
 public:
  explicit RidgeSetMaker(const std::vector<RidgeMesh*>& meshes) : _meshes(meshes) {}
  std::vector<RidgeConnection> construct(float offset) const;

 private:
  std::vector<RidgeMesh*> _meshes;
};

}  // namespace sota
