#include <doctest/doctest.h>

#include <cmath>
#include <limits>

#include "core/mesh_height_geometry.h"

namespace {

struct Vertex {
  float x;
  float y;
  float z;
};

namespace height = sota::mesh_height;

void check_vertex(Vertex actual, Vertex expected) {
  constexpr float tolerance = 1e-6f;
  CHECK(std::abs(actual.x - expected.x) < tolerance);
  CHECK(std::abs(actual.y - expected.y) < tolerance);
  CHECK(std::abs(actual.z - expected.z) < tolerance);
}

}  // namespace

TEST_CASE("Flat and volume compression preserve their respective axes") {
  check_vertex(height::shift_compress_flat(Vertex{2, -4, -3}, 2, 0.5f, 3), {2, 2, -3});
  check_vertex(height::shift_compress_flat(Vertex{-2, 4, 3}, 2, 0.5f, 3), {-2, 6, 3});

  const Vertex initial{3, 4, 0};
  const Vertex raised{0, 0, 9};
  check_vertex(height::compress_volume(raised, initial, 0.5f), {4.2f, 5.6f, 0});
  check_vertex(height::compress_volume(raised, initial, 0), initial);
  check_vertex(height::compress_volume(Vertex{0, 0, 1}, initial, 0.5f), {1.8f, 2.4f, 0});
}

TEST_CASE("Fixed flat samples update absolute height bounds") {
  float minimum = 0;
  float maximum = 2;
  const Vertex normal{0, 1, 0};
  check_vertex(height::apply_flat_sample(Vertex{2, 4, 3}, normal, 0.5f, minimum, maximum), {2, 4.5f, 3});
  CHECK(minimum == 0);
  CHECK(maximum == 4.5f);
  check_vertex(height::apply_flat_sample(Vertex{0, 0, 1}, normal, -0.75f, minimum, maximum), {0, -0.75f, 1});
  CHECK(minimum == -0.75f);
  CHECK(maximum == 4.5f);
}

TEST_CASE("Fixed volume samples update radial displacement bounds after sphere projection") {
  float minimum = std::numeric_limits<float>::max();
  float maximum = std::numeric_limits<float>::lowest();
  const auto first = height::project_volume(Vertex{0, 3, 0});
  const auto second = height::project_volume(Vertex{-2, 0, 0});
  check_vertex(first, {0, 1, 0});
  check_vertex(second, {-1, 0, 0});
  check_vertex(height::apply_volume_sample(first, 0.5f, minimum, maximum), {0, 1.5f, 0});
  check_vertex(height::apply_volume_sample(second, -0.25f, minimum, maximum), {-0.75f, 0, 0});
  CHECK(minimum == -0.25f);
  CHECK(maximum == 0.5f);
  check_vertex(height::project_volume(Vertex{0, 0, 0}), {0, 0, 0});
}

TEST_CASE("Flat hills scale Y according to distance from the vertical axis") {
  check_vertex(height::apply_flat_hill(Vertex{0, 2, 0}, 2), {0, 6, 0});
  check_vertex(height::apply_flat_hill(Vertex{0, 2, -1}, 2), {0, 4, -1});
  check_vertex(height::apply_flat_hill(Vertex{2, 2, 0}, 2), {2, 2, 0});
  check_vertex(height::apply_flat_hill(Vertex{0, 2, 3}, 2), {0, 2, 3});
}

TEST_CASE("Volume hills add radial height with falloff around the tile axis") {
  const Vertex center{0, 2, 0};
  check_vertex(height::apply_volume_hill(Vertex{0, 1, 0}, center, 1.2f, 8), {0, 3, 0});
  check_vertex(height::apply_volume_hill(Vertex{0.5f, 0, 0}, center, 1.2f, 8), {1.5f, 0, 0});
  check_vertex(height::apply_volume_hill(Vertex{0, 0, -1}, center, 1.2f, 8), {0, 0, -1});
  check_vertex(height::apply_volume_hill(Vertex{2, 0, 0}, center, 1.2f, 8), {2, 0, 0});
}
