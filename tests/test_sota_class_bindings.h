#pragma once

#include <memory>

#include "core/object/class_db.h"
#include "core/object/ref_counted.h"
#include "core/os/memory.h"
#include "tests/test_macros.h"

namespace sota::tests {

TEST_CASE("[Sota][SceneTree] Concrete classes can be instantiated through ClassDB") {
  for (const char *name : {"RectHexGrid", "RegularHexMesh", "BiomeTile", "Terraformer",
                           "RectHoneycomb", "PrismPolyhedron"}) {
    CAPTURE(name);
    REQUIRE(ClassDB::class_exists(name));
    REQUIRE(ClassDB::can_instantiate(name));

    Object *instance = ClassDB::instantiate(name);
    REQUIRE(instance != nullptr);
    Ref<RefCounted> reference(Object::cast_to<RefCounted>(instance));
    auto delete_object = [](Object *object) { memdelete(object); };
    std::unique_ptr<Object, decltype(delete_object)> owned_node(reference.is_null() ? instance : nullptr, delete_object);
    CHECK(instance->get_class() == name);
  }
}

TEST_CASE("[Sota][SceneTree] RegularHexMesh exposes the diameter property and methods") {
  Ref<RefCounted> mesh(Object::cast_to<RefCounted>(ClassDB::instantiate("RegularHexMesh")));
  REQUIRE(mesh.is_valid());
  CHECK(mesh->has_method("get_diameter"));
  CHECK(mesh->has_method("set_diameter"));

  bool valid = false;
  mesh->set("diameter", 3.5, &valid);
  REQUIRE(valid);
  CHECK(double(mesh->call("get_diameter")) == 3.5);
  mesh->call("set_diameter", 2.5);
  const Variant diameter = mesh->get("diameter", &valid);
  REQUIRE(valid);
  CHECK(double(diameter) == 2.5);
}

TEST_CASE("[Sota] Abstract classes are registered but cannot be instantiated") {
  for (const char *name : {"SotaMesh", "HexGrid", "TileMesh", "PrismHexTile", "Honeycomb", "Polyhedron", "Tile",
                           "MatrixProcessor"}) {
    CAPTURE(name);
    CHECK(ClassDB::class_exists(name));
    CHECK_FALSE(ClassDB::can_instantiate(name));
  }
}

}  // namespace sota::tests
