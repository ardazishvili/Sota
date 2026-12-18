#include "tile.h"

#include "core/utils.h"
#include "honeycomb/honeycomb_honey.h"
#include "misc/cube_coordinates.h"
#include "misc/types.h"
#include "ridge_impl/ridge_hex_grid.h"
#include "ridge_mesh.h"
#include "tal/callable.h"
#include "tal/engine.h"
#include "tal/event.h"
#include "tal/godot_core.h"
#include "tal/mesh.h"
#include "tal/vector3.h"

namespace sota {

// Tile definitions

Tile::Tile(Ref<TileMesh> mesh, Node3D* parent, [[maybe_unused]] bool expose_in_editor) : _mesh(mesh) {
  mesh->set_tile(this);

  _main_mesh_instance = memnew(MeshInstance3D());
  _sphere_shaped3d = Ref<SphereShape3D>(memnew(SphereShape3D()));

  _collision_shape3d = memnew(CollisionShape3D());
  _collision_shape3d->set_shape(_sphere_shaped3d);

  _static_body = memnew(StaticBody3D());

  _main_mesh_instance->set_mesh(mesh->inner_mesh());

  add_child(_main_mesh_instance);
  parent->add_child(this);

  _main_mesh_instance->add_child(_static_body);
  _static_body->add_child(_collision_shape3d);
#ifdef SOTA_ENGINE
  if (expose_in_editor && Engine::get_singleton()->is_editor_hint()) {
    Node* root_scene = EditorInterface::get_singleton()->get_edited_scene_root();
    // The editor can still be editing another scene while this grid is loaded.
    if (root_scene && root_scene->is_ancestor_of(this)) {
      set_owner(root_scene);
      _main_mesh_instance->set_owner(root_scene);
      _static_body->set_owner(root_scene);
      _collision_shape3d->set_owner(root_scene);
    }
  }
#endif
}

Ref<TileMesh> Tile::mesh() const { return _mesh; }

void Tile::set_neighbours(Neighbours neighbours) { _neighbours = neighbours; }
void Tile::remove_neighbour(RidgeMesh* neighbour) { std::erase(_neighbours, neighbour); }
Neighbours Tile::neighbours() const {
  std::vector<TileMesh*> res;
  std::copy_if(_neighbours.begin(), _neighbours.end(), std::back_inserter(res),
               [](TileMesh* n) { return n != nullptr; });
  return res;
}

// BiomeTile definitions
BiomeTile::BiomeTile(Ref<RidgeMesh> ridge_hex_mesh, Node3D* parent, Biome biome, OffsetCoordinates offset_coord,
                     int row, int col)
    : OffsetTile(ridge_hex_mesh, ridge_hex_mesh->get_center(), parent, offset_coord, false),
      _biome(biome),
      _row(row),
      _col(col) {
  _static_body->connect("mouse_entered", Callable(this, "handle_mouse_entered"));
  _static_body->connect("mouse_exited", Callable(this, "handle_mouse_exited"));
  _static_body->connect("input_event", Callable(this, "handle_input_event"));
}

void BiomeTile::_bind_methods() {
  ClassDB::bind_method(D_METHOD("handle_mouse_entered"), &BiomeTile::handle_mouse_entered);
  ClassDB::bind_method(D_METHOD("handle_mouse_exited"), &BiomeTile::handle_mouse_exited);
  ClassDB::bind_method(D_METHOD("handle_input_event"), &BiomeTile::handle_input_event);
}

void BiomeTile::handle_mouse_entered() {
  if (Input::get_singleton()->is_mouse_button_pressed(MOUSE_BUTTON_LEFT)) {
    auto* ridge_hex_grid_parent = dynamic_cast<RidgeHexGrid*>(get_parent());
    ridge_hex_grid_parent->process_tile(_row, _col);
  }
}

void BiomeTile::handle_mouse_exited() {
  // placeholder
}

void BiomeTile::handle_input_event(Camera3D* p_camera, const Ref<InputEvent>& p_event, const Vector3& p_event_position,
                                   const Vector3& p_normal, int32_t p_shape_idx) {
  if (auto* mouse_event = dynamic_cast<InputEventMouse*>(p_event.ptr()); mouse_event) {
    if (mouse_event->get_button_mask().has_flag(MOUSE_BUTTON_MASK_LEFT) && mouse_event->is_pressed()) {
      auto* ridge_hex_grid_parent = dynamic_cast<RidgeHexGrid*>(get_parent());
      ridge_hex_grid_parent->process_tile(_row, _col);
    }
  }
}

Biome BiomeTile::biome() const { return _biome; }
void BiomeTile::set_biome(Biome biome) { _biome = biome; }

// HoneycombTile definitions
Ref<HoneycombHoney> HoneycombTile::honey_mesh() const { return _honey; }
HoneycombTile::HoneycombTile(Ref<HoneycombCell> walls, Ref<HoneycombHoney> honey, Node3D* parent,
                             OffsetCoordinates offset_coord)
    : OffsetTile(walls, walls->inner_mesh()->get_center(), parent, offset_coord), _honey(honey) {
  _second_mesh_instance = memnew(MeshInstance3D());

  _second_mesh_instance->set_mesh(honey->inner_mesh());

  parent->add_child(_second_mesh_instance);
}

}  // namespace sota
