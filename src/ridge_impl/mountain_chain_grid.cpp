#include "ridge_impl/mountain_chain_grid.h"

#include "core/mesh.h"
#include "ridge_impl/mountain_layout.h"
#include "ridge_impl/mountain_settlement.h"
#include "ridge_impl/mountain_surface.h"
#include "ridge_impl/mountain_vegetation.h"
#include "ridge_impl/river.h"
#include "ridge_impl/terrain_scatter.h"
#include "ridge_impl/terrain_sites.h"
#include "tal/callable.h"
#include "tal/engine.h"
#include "tal/godot_core.h"
#include "tal/object.h"

namespace sota {

void MountainChainGrid::_bind_methods() {
  ClassDB::bind_method(D_METHOD("reshape"), &MountainChainGrid::reshape);
  ClassDB::bind_method(D_METHOD("_queue_reshape"), &MountainChainGrid::queue_reshape);
  ClassDB::bind_method(D_METHOD("set_layout", "value"), &MountainChainGrid::set_layout);
  ClassDB::bind_method(D_METHOD("get_layout"), &MountainChainGrid::get_layout);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "layout", PROPERTY_HINT_RESOURCE_TYPE, "Resource"), "set_layout",
               "get_layout");
  ClassDB::bind_method(D_METHOD("set_models", "value"), &MountainChainGrid::set_models);
  ClassDB::bind_method(D_METHOD("get_models"), &MountainChainGrid::get_models);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "models", PROPERTY_HINT_RESOURCE_TYPE, "Resource"), "set_models",
               "get_models");
  ClassDB::bind_method(D_METHOD("set_terrain_material", "value"), &MountainChainGrid::set_terrain_material);
  ClassDB::bind_method(D_METHOD("get_terrain_material"), &MountainChainGrid::get_terrain_material);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "terrain_material", PROPERTY_HINT_RESOURCE_TYPE, "ShaderMaterial"),
               "set_terrain_material", "get_terrain_material");
  ClassDB::bind_method(D_METHOD("set_river", "value"), &MountainChainGrid::set_river);
  ClassDB::bind_method(D_METHOD("get_river"), &MountainChainGrid::get_river);
  ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "river"), "set_river", "get_river");
  ClassDB::bind_method(D_METHOD("set_settlement", "value"), &MountainChainGrid::set_settlement);
  ClassDB::bind_method(D_METHOD("get_settlement"), &MountainChainGrid::get_settlement);
  ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "settlement"), "set_settlement", "get_settlement");
  ClassDB::bind_method(D_METHOD("set_shape", "value"), &MountainChainGrid::set_shape);
  ClassDB::bind_method(D_METHOD("get_shape"), &MountainChainGrid::get_shape);
  ADD_PROPERTY(PropertyInfo(Variant::INT, "shape", PROPERTY_HINT_ENUM, "Rounded Ridge,Stepped Mountain,Twin Peaks"),
               "set_shape", "get_shape");
  ClassDB::bind_method(D_METHOD("set_height", "value"), &MountainChainGrid::set_height);
  ClassDB::bind_method(D_METHOD("get_height"), &MountainChainGrid::get_height);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "height", PROPERTY_HINT_RANGE, "0.2,0.8,0.01"), "set_height", "get_height");
  ClassDB::bind_method(D_METHOD("set_width", "value"), &MountainChainGrid::set_width);
  ClassDB::bind_method(D_METHOD("get_width"), &MountainChainGrid::get_width);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "width", PROPERTY_HINT_RANGE, "0.6,1.4,0.01"), "set_width", "get_width");
  ClassDB::bind_method(D_METHOD("set_connection", "value"), &MountainChainGrid::set_connection);
  ClassDB::bind_method(D_METHOD("get_connection"), &MountainChainGrid::get_connection);
  ADD_PROPERTY(PropertyInfo(Variant::INT, "connection", PROPERTY_HINT_ENUM, "Original,Arc,Fork"), "set_connection",
               "get_connection");
  ClassDB::bind_method(D_METHOD("set_crest_rounding", "value"), &MountainChainGrid::set_crest_rounding);
  ClassDB::bind_method(D_METHOD("get_crest_rounding"), &MountainChainGrid::get_crest_rounding);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "crest_rounding", PROPERTY_HINT_RANGE, "0.05,0.6,0.01"),
               "set_crest_rounding", "get_crest_rounding");
  ClassDB::bind_method(D_METHOD("set_erosion", "value"), &MountainChainGrid::set_erosion);
  ClassDB::bind_method(D_METHOD("get_erosion"), &MountainChainGrid::get_erosion);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "erosion", PROPERTY_HINT_RANGE, "0,1,0.05"), "set_erosion", "get_erosion");
  ClassDB::bind_method(D_METHOD("set_gully_density", "value"), &MountainChainGrid::set_gully_density);
  ClassDB::bind_method(D_METHOD("get_gully_density"), &MountainChainGrid::get_gully_density);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "gully_density", PROPERTY_HINT_RANGE, "0,1,0.05"), "set_gully_density",
               "get_gully_density");
  ClassDB::bind_method(D_METHOD("set_gully_width", "value"), &MountainChainGrid::set_gully_width);
  ClassDB::bind_method(D_METHOD("get_gully_width"), &MountainChainGrid::get_gully_width);
  ADD_PROPERTY(PropertyInfo(Variant::INT, "gully_width", PROPERTY_HINT_RANGE, "1,6,1"), "set_gully_width",
               "get_gully_width");
  ClassDB::bind_method(D_METHOD("set_snow_coverage", "value"), &MountainChainGrid::set_snow_coverage);
  ClassDB::bind_method(D_METHOD("get_snow_coverage"), &MountainChainGrid::get_snow_coverage);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "snow_coverage", PROPERTY_HINT_RANGE, "0,1,0.05"), "set_snow_coverage",
               "get_snow_coverage");
}

void MountainChainGrid::init() {
  HexagonalHexGrid::init();
  queue_reshape();
}

void MountainChainGrid::_notification(int what) {
  if (what == NOTIFICATION_READY) {
    _ready_for_updates = true;
    watch_channels(true);
    reshape();
  } else if (what == NOTIFICATION_EXIT_TREE) {
    _ready_for_updates = false;
    watch_channels(false);
    request_ready();
  }
}

void MountainChainGrid::set_models(const Ref<Resource>& value) {
  if (_models == value) return;
  // Cached batches hold the meshes from the previous library.
  if (_ready_for_updates) {
    auto* layer = get_node_or_null(NodePath("Vegetation"));
    if (layer && !layer->get_owner()) {
      remove_child(layer);
      layer->queue_free();
    }
  }
  update(_models, value);
}

void MountainChainGrid::set_terrain_material(const Ref<ShaderMaterial>& value) {
  if (_terrain_material == value) return;
  _ground.unref();
  update(_terrain_material, value);
}

void MountainChainGrid::set_snow_coverage(float value) {
  _snow_coverage = value;
  if (_ground.is_valid()) _ground->set_shader_parameter("snow_coverage", value);
}

void MountainChainGrid::set_river(const NodePath& value) {
  if (_river == value) return;
  if (_ready_for_updates) watch_channels(false);
  _river = value;
  if (_ready_for_updates) watch_channels(true);
  request_reshape();
}

std::vector<River*> MountainChainGrid::channels() const {
  if (_river.is_empty()) return {};
  River* main = Object::cast_to<River>(get_node_or_null(_river));
  if (!main) return {};
  std::vector<River*> result{main};
  for (int i = 0; i < main->get_child_count(); ++i) {
    if (River* creek = Object::cast_to<River>(main->get_child(i))) result.push_back(creek);
  }
  return result;
}

void MountainChainGrid::watch_channels(bool enable) {
  const Callable callback(this, "_queue_reshape");
  for (auto* river : channels()) {
    if (river->is_connected("channel_updated", callback) == enable) continue;
    if (enable)
      river->connect("channel_updated", callback);
    else
      river->disconnect("channel_updated", callback);
  }
}

void MountainChainGrid::request_reshape() {
  if (!_ready_for_updates) return;
  if (Engine::get_singleton()->is_editor_hint())
    queue_reshape();
  else
    reshape();
}

void MountainChainGrid::queue_reshape() {
  // A change at the confluence can update both rivers in the same frame.
  if (!_ready_for_updates || _pending) return;
  _pending = true;
  call_deferred("reshape");
}

void MountainChainGrid::reshape() {
  _pending = false;
  if (!is_inside_tree() || _layout.is_null() || _terrain_material.is_null() || _diameter <= 0) return;
  const Array meshes = get_hex_meshes();
  const Dictionary layout = _layout->get_meta("layout", Dictionary());
  const Dictionary cover = _layout->get_meta("cover", Dictionary());
  const Array ranges = mountain_ranges(meshes, _diameter, _shape, _connection, layout);
  if (ranges.is_empty() || cover.is_empty()) return;

  Dictionary settings;
  settings["diameter"] = _diameter;
  settings["height"] = _height;
  settings["width"] = _width;
  settings["shape"] = _shape;
  settings["connection"] = _connection;
  settings["crest_rounding"] = _crest_rounding;
  settings["erosion"] = _erosion;
  settings["gully_density"] = _gully_density;
  settings["gully_width"] = _gully_width;

  Ref<FastNoiseLite> noise;
  noise.instantiate();
  noise->set_seed(cover.get("seed", 0));
  noise->set_frequency(1.3f);
  noise->set_fractal_octaves(3);
  Array surfaces;
  for (int i = 0; i < meshes.size(); ++i) {
    const Ref<SotaMesh> mesh = meshes[i];
    surfaces.append(mesh->get_vertices());
  }

  Ref<MountainSurface> surface;
  surface.instantiate();
  surface->generate(surfaces, ranges, settings, noise);
  const auto rivers = channels();
  for (auto* river : rivers) {
    const auto to_grid = get_global_transform().affine_inverse() * river->get_global_transform();
    surface->carve_river(river, to_grid, river != rivers.front());
  }

  auto samples = surface->get_samples();
  if (samples.is_empty()) return;
  const float scale_y = get_scale().y;
  Ref<TerrainSites> sites;
  if (!rivers.empty() && rivers.front()->get_channel().is_valid() && !_settlement.is_empty()) {
    if (auto* village = Object::cast_to<Node3D>(get_node_or_null(_settlement))) {
      sites.instantiate();
      setup_mountain_settlement(village, rivers.front()->get_channel(), cover, sites);
      samples = sites->grade(samples, scale_y / _diameter);
    }
  }

  Ref<TerrainScatter> scatter;
  scatter.instantiate();
  const Dictionary result = scatter->generate(samples, surface->get_cuts(), noise, _diameter, scale_y, cover);
  if (!result.has("field") || !result.has("groups")) return;
  const Ref<Image> field = result["field"];
  Dictionary groups = result["groups"];
  if (sites.is_valid()) {
    sites->paint(field);
    groups = sites->clear_sites(groups);
  }
  if (_models.is_valid()) {
    update_mountain_vegetation(this, _diameter, scatter->filter_obstacles(groups),
                               _models->get_meta("models", Dictionary()));
  }
  if (_cover.is_null() || _cover->get_width() != field->get_width() || _cover->get_height() != field->get_height()) {
    _cover = ImageTexture::create_from_image(field);
  } else {
    _cover->update(field);
  }

  if (_ground.is_null()) _ground = _terrain_material->duplicate();
  _ground->set_shader_parameter("snow_coverage", _snow_coverage);
  _ground->set_shader_parameter("mountain_height", _height);
  _ground->set_shader_parameter("diameter", _diameter);
  _ground->set_shader_parameter("land_cover", _cover);
  for (auto* river : rivers) {
    auto* water = Object::cast_to<RiverMesh>(river->get_node_or_null(NodePath("Water")));
    if (!water) continue;
    Ref<ShaderMaterial> material = water->get_material_override();
    if (material.is_valid()) {
      material->set_shader_parameter("land_cover", _cover);
      material->set_shader_parameter("diameter", _diameter);
    }
  }
  surfaces = surface->apply_samples(samples);
  for (int i = 0; i < surfaces.size(); ++i) {
    Ref<SotaMesh> mesh = meshes[i];
    mesh->set_material(_ground);
    mesh->set_vertices(surfaces[i]);
  }
}

}  // namespace sota
