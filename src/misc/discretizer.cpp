#include "misc/discretizer.h"

#include "misc/vertex_normal_geometry.h"

namespace sota {

DiscreteVertex VertexToNormalDiscretizer::get_discrete_vertex(Vector3 v, float step) {
  const auto [x, y, z] = quantize_vertex(v.x, v.y, v.z, step);
  return DiscreteVertex(x, y, z);
}

}  // namespace sota
