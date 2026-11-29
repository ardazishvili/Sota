#pragma once

#include "honeycomb/honeycomb.h"
#include "misc/tile.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "tests/test_macros.h"

namespace sota::tests {
namespace {

void check_honeycomb_pairs(Honeycomb &grid, int expected_count, const Ref<Shader> &cell_shader,
                           const Ref<Shader> &honey_shader, bool fill_first_cell) {
  const Array cells = grid.get_cells();
  REQUIRE(cells.size() == expected_count);
  REQUIRE(grid.get_child_count() == expected_count * 2);
  CHECK(grid.all_cells_empty());
  for (int i = 0; i < expected_count; ++i) {
    auto *tile = dynamic_cast<HoneycombTile *>(grid.get_child(i * 2));
    REQUIRE(tile != nullptr);
    const Ref<HoneycombCell> walls = tile->mesh();
    const Ref<HoneycombHoney> honey = tile->honey_mesh();
    REQUIRE(walls.is_valid());
    REQUIRE(honey.is_valid());
    const Ref<HoneycombHoney> listed_honey = cells[i];
    CHECK(listed_honey == honey);

    auto *honey_instance = Object::cast_to<MeshInstance3D>(grid.get_child(i * 2 + 1));
    REQUIRE(honey_instance != nullptr);
    CHECK(honey_instance->get_mesh().ptr() == honey->inner_mesh());
    const Vector3 walls_center = walls->inner_mesh()->get_center();
    const Vector3 honey_center = honey->inner_mesh()->get_center();
    CHECK(walls_center.x == honey_center.x);
    CHECK(walls_center.z == honey_center.z);

    const Ref<ShaderMaterial> walls_material = walls->inner_mesh()->get_material();
    const Ref<ShaderMaterial> honey_material = honey->inner_mesh()->get_material();
    REQUIRE(walls_material.is_valid());
    REQUIRE(honey_material.is_valid());
    CHECK(walls_material->get_shader() == cell_shader);
    CHECK(honey_material->get_shader() == honey_shader);
  }

  if (fill_first_cell) {
    const Ref<HoneycombHoney> honey = cells[0];
    const Ref<HoneycombHoney> neighbor = cells[1];
    const PackedVector3Array before = honey->inner_mesh()->get_vertices();
    const PackedVector3Array neighbor_before = neighbor->inner_mesh()->get_vertices();
    REQUIRE(before.size() > 0);
    honey->fill();
    CHECK(honey->get_level() == 1);
    CHECK(neighbor->is_empty());
    CHECK(neighbor->inner_mesh()->get_vertices() == neighbor_before);
    const PackedVector3Array after = honey->inner_mesh()->get_vertices();
    REQUIRE(after.size() == before.size());
    for (int i = 0; i < after.size(); ++i) {
      CHECK(after[i].is_equal_approx(before[i] + Vector3(0, 0.125f, 0)));
    }
  }
}

}  // namespace

TEST_CASE("[Sota][SceneTree] Honeycomb pairs keep their shaders through regeneration") {
  Ref<Shader> cell_shader;
  Ref<Shader> honey_shader;
  cell_shader.instantiate();
  honey_shader.instantiate();
  cell_shader->set_code("shader_type spatial;");
  honey_shader->set_code("shader_type spatial;");

  SUBCASE("rectangular grid") {
    auto *grid = memnew(RectHoneycomb);
    SceneTree::get_singleton()->get_root()->add_child(grid);
    grid->set_divisions(1);
    grid->set_honey_random_level(false);
    grid->set_honey_max_gain(0.25f);
    grid->set_honey_fill_steps(2);
    grid->set_shader(cell_shader);
    grid->set_honey_shader(honey_shader);
    grid->set_height(1);
    grid->set_width(2);
    check_honeycomb_pairs(*grid, 2, cell_shader, honey_shader, true);
    grid->set_width(3);
    check_honeycomb_pairs(*grid, 3, cell_shader, honey_shader, false);
  }

  SUBCASE("hexagonal grid") {
    auto *grid = memnew(HexagonalHoneycomb);
    SceneTree::get_singleton()->get_root()->add_child(grid);
    grid->set_divisions(1);
    grid->set_honey_random_level(false);
    grid->set_honey_max_gain(0.25f);
    grid->set_honey_fill_steps(2);
    grid->set_shader(cell_shader);
    grid->set_honey_shader(honey_shader);
    grid->set_size(1);
    check_honeycomb_pairs(*grid, 7, cell_shader, honey_shader, true);
    grid->set_size(2);
    check_honeycomb_pairs(*grid, 19, cell_shader, honey_shader, false);
  }
}

}  // namespace sota::tests
