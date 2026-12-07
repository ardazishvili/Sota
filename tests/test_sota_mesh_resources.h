#pragma once

#include "core/dummy_mesher.h"
#include "core/hex_mesh.h"
#include "prism_impl/prism_hex_mesh.h"
#include "prism_impl/prism_pent_mesh.h"
#include "tests/test_macros.h"

namespace sota::tests {
namespace {

void check_sota_surface(const SotaMesh &mesh) {
  REQUIRE(mesh.get_surface_count() == 1);
  const Array surface = mesh.surface_get_arrays(0);
  REQUIRE(surface.size() == Mesh::ARRAY_MAX);
  REQUIRE(surface[Mesh::ARRAY_VERTEX].get_type() == Variant::PACKED_VECTOR3_ARRAY);
  REQUIRE(surface[Mesh::ARRAY_NORMAL].get_type() == Variant::PACKED_VECTOR3_ARRAY);
  REQUIRE(surface[Mesh::ARRAY_TANGENT].get_type() == Variant::PACKED_FLOAT32_ARRAY);
  REQUIRE(surface[Mesh::ARRAY_TEX_UV].get_type() == Variant::PACKED_VECTOR2_ARRAY);
  REQUIRE(surface[Mesh::ARRAY_INDEX].get_type() == Variant::PACKED_INT32_ARRAY);

  const PackedVector3Array vertices = surface[Mesh::ARRAY_VERTEX];
  const PackedVector3Array normals = surface[Mesh::ARRAY_NORMAL];
  const PackedFloat32Array tangents = surface[Mesh::ARRAY_TANGENT];
  const PackedVector2Array uvs = surface[Mesh::ARRAY_TEX_UV];
  const PackedInt32Array indices = surface[Mesh::ARRAY_INDEX];
  REQUIRE(vertices.size() > 0);
  CHECK(vertices.size() == mesh.get_vertices().size());
  CHECK(normals.size() == vertices.size());
  CHECK(tangents.size() == vertices.size() * 4);
  CHECK(uvs.size() == vertices.size());
  Array source_surface;
  source_surface.resize(Mesh::ARRAY_MAX);
  mesh._create_mesh_array(source_surface);
  const PackedFloat32Array source_tangents = source_surface[Mesh::ARRAY_TANGENT];
  CHECK(source_tangents == DummyMesher::calculate_tangents(vertices.size()));
  REQUIRE(indices.size() > 0);
  CHECK(indices.size() % 3 == 0);
  for (int index : indices) {
    CHECK(index >= 0);
    CHECK(index < vertices.size());
  }
}

}  // namespace

TEST_CASE("[Sota][SceneTree] Concrete tile meshes supply valid Godot surface arrays") {
  const HexMeshParams hex_params{7, 1, Orientation::Plane, TesselationMode::Iterative};
  const Ref<SimpleMesh> simple(memnew(SimpleMesh(make_unit_hexagon(), hex_params)));

  const PrismHexMeshParams hex_prism{.hex_mesh_params = hex_params, .height = 0.25f};
  const Ref<PrismHexTile> hex_tile(memnew(PrismHexTile(make_unit_hexagon(), hex_prism)));

  PrismPentMeshParams pent_prism;
  pent_prism.pent_mesh_params.id = 11;
  pent_prism.height = 0.25f;
  const Ref<PrismPentTile> pent_tile(memnew(PrismPentTile(make_unit_pentagon(), pent_prism)));

  Ref<PentMesh> pentagon;
  pentagon.instantiate();
  pentagon->init();
  check_sota_surface(*pentagon.ptr());

  for (TileMesh *tile : {static_cast<TileMesh *>(simple.ptr()), static_cast<TileMesh *>(hex_tile.ptr()),
                        static_cast<TileMesh *>(pent_tile.ptr())}) {
    REQUIRE(tile->inner_mesh() != nullptr);
    CHECK(tile->get_id() == tile->inner_mesh()->get_id());
    check_sota_surface(*tile->inner_mesh());
  }
  CHECK(hex_tile->inner_mesh()->get_vertices().size() > simple->inner_mesh()->get_vertices().size());
  CHECK(pent_tile->inner_mesh()->get_vertices().size() > pentagon->get_vertices().size());
}

TEST_CASE("[Sota][SceneTree] Flat hex clipping follows the tile center and diameter") {
  const Vector3 center(2, 0, 5);
  const HexMeshParams params{7, 1, Orientation::Plane, TesselationMode::Iterative, {}, {.up = true}};
  const Ref<RegularHexMesh> mesh(memnew(RegularHexMesh(make_hexagon_at_position(center, 4), params)));
  mesh->init();

  CHECK(mesh->get_diameter() == doctest::Approx(4));
  REQUIRE(mesh->get_vertices().size() > 0);
  bool reaches_clip_line = false;
  for (const Vector3 &vertex : mesh->get_vertices()) {
    CHECK(vertex.z <= 6.0001);
    reaches_clip_line |= vertex.z == doctest::Approx(6);
  }
  CHECK(reaches_clip_line);

  mesh->set_diameter(2);
  CHECK(mesh->get_diameter() == doctest::Approx(2));
  CHECK(mesh->get_center().is_equal_approx(center));
}

TEST_CASE("[Sota][SceneTree] Recursive hex meshes tessellate the supplied polyhedron face") {
  const Vector3 center(0, 3, 0);
  auto corners = make_hexagon_at_position(center, 4).points();
  corners[0].y += 0.25f;
  const Hexagon face(center, corners, Vector3(0, 1, 0));
  const HexMeshParams params{9, 2, Orientation::Polyhedron, TesselationMode::Recursive};
  const Ref<IrregularHexMesh> mesh(memnew(IrregularHexMesh(face, params)));
  mesh->init();

  CHECK_FALSE(mesh->has_method("get_diameter"));
  CHECK_FALSE(mesh->has_method("set_diameter"));
  const auto vertices = mesh->get_vertices();
  REQUIRE(vertices.size() == 6 * 4 * 3);
  for (int i = 0; i < 6; ++i) {
    CHECK(vertices[i * 12].is_equal_approx(corners[i]));
    CHECK(vertices[i * 12 + 1].is_equal_approx((corners[i] + corners[(i + 1) % 6]) / 2));
  }
}

TEST_CASE("[Sota][SceneTree] Replacing vertices updates the Godot mesh surface") {
  Ref<RegularHexMesh> mesh;
  mesh.instantiate();
  mesh->init();
  REQUIRE(mesh->get_surface_count() == 1);

  const PackedVector3Array before = mesh->surface_get_arrays(0)[Mesh::ARRAY_VERTEX];
  REQUIRE(before.size() > 0);
  PackedVector3Array replacement = mesh->get_vertices();
  const Vector3 shift(0, 2, 0);
  for (int i = 0; i < replacement.size(); ++i) {
    replacement.set(i, replacement[i] + shift);
  }
  mesh->set_vertices(replacement);

  const PackedVector3Array after = mesh->surface_get_arrays(0)[Mesh::ARRAY_VERTEX];
  REQUIRE(after.size() == before.size());
  for (int i = 0; i < after.size(); ++i) {
    CHECK(after[i].is_equal_approx(before[i] + shift));
  }
}

}  // namespace sota::tests
