#pragma once

#include "primitives/edge.h"
#include "primitives/polygon_geometry.h"
#include "primitives/triangle.h"

namespace sota {

class Face {
 public:
  Face(Edge f, Edge s) {
    const auto [a, b] = geometry::triangulate_face(f.a, f.b, s.a, s.b);
    first = Triangle{a[0], a[1], a[2]};
    second = Triangle{b[0], b[1], b[2]};
  }

  std::pair<Triangle, Triangle> get_triangles() { return {first, second}; }

 private:
  Triangle first;
  Triangle second;
};

}  // namespace sota
