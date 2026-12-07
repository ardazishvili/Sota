#pragma once

#include <algorithm>

#include "polyhedron/hex_polyhedron.h"
#include "prism_impl/prism_hex_mesh.h"
#include "prism_impl/prism_pent_mesh.h"
#include "ridge_impl/plain_mesh.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

namespace sota::tests {

TEST_CASE("[Sota][SceneTree] Polyhedron processors attach hexagon and pentagon meshes with the assigned shader") {
  Ref<Shader> shader;
  shader.instantiate();
  shader->set_code("shader_type spatial;");
  Ref<FastNoiseLite> noise;
  noise.instantiate();
  noise->set_seed(253);
  noise->set_frequency(1.5f);

  for (const StringName &class_name : {StringName("PrismPolyhedron"), StringName("NoisePolyhedron"),
                                       StringName("RidgePolyhedron")}) {
    CAPTURE(class_name);
    Object *instance = ClassDB::instantiate(class_name);
    REQUIRE(instance != nullptr);
    auto *polyhedron = Object::cast_to<Polyhedron>(instance);
    if (!polyhedron) {
      memdelete(instance);
    }
    REQUIRE(polyhedron != nullptr);
    SceneTree::get_singleton()->get_root()->add_child(polyhedron);
    polyhedron->set_shader(shader);
    if (class_name != StringName("PrismPolyhedron")) {
      polyhedron->call("set_plain_noise", noise);
    }

    int hexagons = 0;
    int pentagons = 0;
    int connections_between_shapes = 0;
    for (int i = 0; i < polyhedron->get_child_count(); ++i) {
      auto *wrapper = dynamic_cast<PolygonWrapper *>(polyhedron->get_child(i));
      REQUIRE(wrapper != nullptr);
      REQUIRE(wrapper->tile()->get_parent() == wrapper);
      const Ref<TileMesh> mesh = wrapper->mesh();
      REQUIRE(mesh.is_valid());
      REQUIRE(mesh->inner_mesh() != nullptr);
      CHECK(wrapper->tile()->mesh().ptr() == mesh.ptr());
      const Ref<ShaderMaterial> material = mesh->inner_mesh()->get_material();
      REQUIRE(material.is_valid());
      CHECK(material->get_shader() == shader);

      const bool hexagon = dynamic_cast<Hexagon *>(wrapper->polygon()) != nullptr;
      if (hexagon) {
        ++hexagons;
        CHECK(Object::cast_to<IrregularHexMesh>(mesh->inner_mesh()) != nullptr);
        CHECK_FALSE(mesh->inner_mesh()->has_method("get_diameter"));
        CHECK_FALSE(mesh->inner_mesh()->has_method("set_diameter"));
      } else {
        ++pentagons;
        CHECK(dynamic_cast<Pentagon *>(wrapper->polygon()) != nullptr);
        CHECK(Object::cast_to<PentMesh>(mesh->inner_mesh()) != nullptr);
      }

      if (class_name == StringName("PrismPolyhedron")) {
        if (hexagon) {
          CHECK(Object::cast_to<PrismHexTile>(mesh.ptr()) != nullptr);
        } else {
          CHECK(Object::cast_to<PrismPentTile>(mesh.ptr()) != nullptr);
        }
      } else if (class_name == StringName("NoisePolyhedron")) {
        CHECK(Object::cast_to<PlainMesh>(mesh.ptr()) != nullptr);
      } else {
        CHECK(Object::cast_to<RidgeMesh>(mesh.ptr()) != nullptr);
        const auto neighbors = wrapper->tile()->neighbours();
        CHECK(neighbors.size() == (hexagon ? 6 : 5));
        for (TileMesh *neighbor : neighbors) {
          const auto reverse = neighbor->tile()->neighbours();
          CHECK(std::find(reverse.begin(), reverse.end(), mesh.ptr()) != reverse.end());

          auto *other = dynamic_cast<PolygonWrapper *>(neighbor->tile()->get_parent());
          REQUIRE(other != nullptr);
          CHECK(other->get_parent() == polyhedron);
          const auto other_points = other->polygon()->points();
          int shared_corners = 0;
          for (const Vector3 &point : wrapper->polygon()->points()) {
            if (std::any_of(other_points.begin(), other_points.end(), [&](const Vector3 &candidate) {
                  return point.distance_squared_to(candidate) < 0.00000001;
                })) {
              ++shared_corners;
            }
          }
          CHECK(shared_corners == 2);
          if (hexagon && dynamic_cast<Pentagon *>(other->polygon())) {
            ++connections_between_shapes;
          }
        }
      }
    }
    CHECK(hexagons == 30);
    CHECK(pentagons == 12);
    if (class_name == StringName("RidgePolyhedron")) {
      CHECK(connections_between_shapes == 60);
    }
  }
}

}  // namespace sota::tests
