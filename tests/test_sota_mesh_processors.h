#pragma once

#include <algorithm>
#include <limits>

#include "core/general_utility.h"
#include "core/hex_mesh.h"
#include "core/smooth_shades_processor.h"
#include "tests/test_macros.h"

namespace sota::tests {

TEST_CASE("[Sota][SceneTree] Smooth shading writes shared normals to the correct mesh vertices") {
  const HexMeshParams params{0, 1, Orientation::Plane, TesselationMode::Iterative};
  const Ref<SimpleMesh> first(memnew(SimpleMesh(make_unit_hexagon(), params)));
  const Ref<SimpleMesh> second(memnew(SimpleMesh(make_unit_hexagon(), params)));
  const Vector3 shared(0, 0, 0);
  first->inner_mesh()->set_vertices({shared, Vector3(1, 0, 0), Vector3(0, 0, 1)});
  second->inner_mesh()->set_vertices({Vector3(0, -1, 0), Vector3(-1, 0, 0), shared});
  const Vector3 up(0, 1, 0);
  const Vector3 forward(0, 0, 1);
  first->inner_mesh()->get_normals() = {up, up, up};
  second->inner_mesh()->get_normals() = {forward, forward, forward};
  REQUIRE(first->inner_mesh()->get_surface_count() == 1);
  REQUIRE(second->inner_mesh()->get_surface_count() == 1);

  SmoothShadesProcessor({first.ptr(), second.ptr()}).calculate_normals(true);

  const PackedVector3Array first_normals = first->inner_mesh()->surface_get_arrays(0)[Mesh::ARRAY_NORMAL];
  const PackedVector3Array second_normals = second->inner_mesh()->surface_get_arrays(0)[Mesh::ARRAY_NORMAL];
  REQUIRE(first_normals.size() == 3);
  REQUIRE(second_normals.size() == 3);
  const Vector3 blended = (up + forward).normalized();
  // The surface stores normals in Godot's packed representation.
  constexpr real_t tolerance = 0.001;
  CHECK(first_normals[0].distance_to(blended) < tolerance);
  CHECK(second_normals[2].distance_to(blended) < tolerance);
  CHECK(first_normals[1].distance_to(up) < tolerance);
  CHECK(first_normals[2].distance_to(up) < tolerance);
  CHECK(second_normals[0].distance_to(forward) < tolerance);
  CHECK(second_normals[1].distance_to(forward) < tolerance);
}

TEST_CASE("[Sota] Flat and volume processors apply deterministic noise to Godot arrays") {
  Ref<FastNoiseLite> noise;
  noise.instantiate();
  noise->set_seed(731);
  noise->set_frequency(0.25f);
  noise->set_noise_type(FastNoiseLite::TYPE_PERLIN);
  noise->set_fractal_type(FastNoiseLite::FRACTAL_NONE);
  const Vector3Array input{Vector3(2, 1, 3), Vector3(-3, -2, 4), Vector3(1, 3, -2)};
  const Vector3 up(0, 1, 0);

  FlatMeshProcessor flat;
  VolumeMeshProcessor volume(input);
  for (MeshProcessor *processor : {static_cast<MeshProcessor *>(&flat), static_cast<MeshProcessor *>(&volume)}) {
    Vector3Array output = input;
    float minimum = std::numeric_limits<float>::max();
    float maximum = std::numeric_limits<float>::lowest();
    processor->calculate_initial_heights(output, noise, minimum, maximum, up);
    REQUIRE(output.size() == input.size());

    float expected_minimum = std::numeric_limits<float>::max();
    float expected_maximum = std::numeric_limits<float>::lowest();
    for (int i = 0; i < input.size(); ++i) {
      Vector3 expected;
      float height;
      if (processor == &flat) {
        const Vector3 point = input[i];
        expected = point + up * noise->get_noise_2d(point.x, point.z);
        height = expected.y;
      } else {
        const Vector3 direction = input[i].normalized();
        const float sample = noise->get_noise_3d(direction.x, direction.y, direction.z);
        expected = direction * (1.0f + sample);
        height = sample;
      }
      CHECK(output[i].is_equal_approx(expected));
      expected_minimum = std::min(expected_minimum, height);
      expected_maximum = std::max(expected_maximum, height);
    }
    CHECK(minimum == doctest::Approx(expected_minimum).epsilon(0.0001));
    CHECK(maximum == doctest::Approx(expected_maximum).epsilon(0.0001));
  }
}

}  // namespace sota::tests
