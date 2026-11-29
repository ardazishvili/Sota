#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

#include "misc/vertex_normal_geometry.h"

namespace {

using sota::quantize_vertex;
using sota::smooth_grouped_normals;
using Key = std::array<std::int32_t, 3>;

struct Normal {
  float x;
  float y;
  float z;
};

using Group = std::map<Key, std::vector<Normal*>>;
constexpr float tolerance = 1e-6f;

}  // namespace

TEST_CASE("Vertex quantization rounds signed half steps away from zero on each axis") {
  constexpr float step = 0.25f;
  constexpr Key inside{0, 0, 1};
  constexpr Key ties{1, -1, -2};
  constexpr Key outside{1, -1, 2};

  CHECK(quantize_vertex(0.124f, -0.124f, 0.374f, step) == inside);
  CHECK(quantize_vertex(0.125f, -0.125f, -0.375f, step) == ties);
  CHECK(quantize_vertex(0.126f, -0.126f, 0.376f, step) == outside);
}

TEST_CASE("Coincident and nearby vertices share a smoothed normal across mesh groups") {
  constexpr float step = 0.25f;
  const auto origin = quantize_vertex(0.0f, 0.0f, 0.0f, step);
  const auto coincident = quantize_vertex(0.0f, 0.0f, 0.0f, step);
  const auto nearby = quantize_vertex(0.124f, -0.124f, 0.0f, step);
  const auto across_boundary = quantize_vertex(0.126f, -0.124f, 0.0f, step);
  CHECK(coincident == origin);
  CHECK(nearby == origin);
  CHECK(across_boundary != origin);

  Normal first{1, 0, 0};
  Normal second{1, 0, 0};
  Normal third{0, 1, 0};
  Normal separate{0, 0, 2};
  std::vector<Group> groups(2);
  groups[0][origin].push_back(&first);
  groups[0][nearby].push_back(&second);
  groups[1][coincident].push_back(&third);
  groups[1][across_boundary].push_back(&separate);
  smooth_grouped_normals(groups);

  const float normalization = std::sqrt(5.0f);
  for (const auto& normal : {first, second, third}) {
    CHECK(std::abs(normal.x - 2 / normalization) < tolerance);
    CHECK(std::abs(normal.y - 1 / normalization) < tolerance);
    CHECK(normal.z == 0);
    CHECK(std::abs(std::hypot(normal.x, normal.y, normal.z) - 1) < tolerance);
  }
  CHECK(separate.x == 0);
  CHECK(separate.y == 0);
  CHECK(separate.z == 1);
}

TEST_CASE("Opposing normals stay zero after smoothing") {
  Normal first{0, 1, 0};
  Normal second{0, -1, 0};
  const Key origin{0, 0, 0};
  const std::vector<Group> groups{{{origin, {&first}}}, {{origin, {&second}}}};
  smooth_grouped_normals(groups);

  for (const auto& normal : {first, second}) {
    CHECK(normal.x == 0);
    CHECK(normal.y == 0);
    CHECK(normal.z == 0);
  }
}
