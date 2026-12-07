#pragma once

#include "core/object/class_db.h"
#include "scene/3d/node_3d.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

namespace sota::tests {

TEST_CASE("[Sota][SceneTree] Hex grids replace generated nodes and meshes when resized") {
  struct GridCase {
    const char *class_name;
    const char *resize_method;
    int dimension_before;
    int dimension_after;
    int children_before;
    int children_after;
  };
  const GridCase cases[] = {
      {"RectHexGrid", "set_width", 2, 3, 4, 6},
      {"HexagonalHexGrid", "set_size", 1, 2, 7, 19},
  };

  for (const auto &fixture : cases) {
    CAPTURE(fixture.class_name);
    Object *instance = ClassDB::instantiate(fixture.class_name);
    REQUIRE(instance != nullptr);
    Node3D *grid = Object::cast_to<Node3D>(instance);
    if (!grid) {
      memdelete(instance);
    }
    REQUIRE(grid != nullptr);
    SceneTree::get_singleton()->get_root()->add_child(grid);
    grid->call("set_divisions", 1);
    if (String(fixture.class_name) == "RectHexGrid") {
      grid->call("set_height", 2);
    }

    grid->call(fixture.resize_method, fixture.dimension_before);
    const Array initial_meshes = grid->call("get_hex_meshes");
    REQUIRE(initial_meshes.size() == fixture.children_before);
    REQUIRE(grid->get_child_count() == fixture.children_before);

    const TypedArray<Node> initial_children = grid->get_children();
    grid->call(fixture.resize_method, fixture.dimension_after);
    const Array resized_meshes = grid->call("get_hex_meshes");
    REQUIRE(resized_meshes.size() == fixture.children_after);
    REQUIRE(grid->get_child_count() == fixture.children_after);

    for (int i = 0; i < initial_children.size(); ++i) {
      Node *old_child = Object::cast_to<Node>(static_cast<Object *>(initial_children[i]));
      REQUIRE(old_child != nullptr);
      CHECK(old_child->get_parent() == nullptr);
      CHECK(old_child->is_queued_for_deletion());
    }
    for (int i = 0; i < resized_meshes.size(); ++i) {
      CHECK(grid->get_child(i)->get_class() == "OffsetTile");
      Object *mesh = resized_meshes[i];
      REQUIRE(mesh != nullptr);
      CHECK(mesh->get_class() == "RegularHexMesh");
      CHECK_FALSE(initial_meshes.has(resized_meshes[i]));
    }
  }
}

}  // namespace sota::tests
