#include "polyhedron/hex_polyhedron.h"

#include <algorithm>  // for transform, max, min
#include <cmath>      // for sqrt, round, cos, sin
#include <iterator>   // for back_insert_iterator
#include <limits>     // for numeric_limits
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "algo/constants.h"    // for PI
#include "core/godot_utils.h"  // for clean_children
#include "core/utils.h"        // for map2d_to_3d, ico_in...
#include "cube_coordinates.h"
#include "discretizer.h"
#include "misc/biome_calculator.h"  // for BiomeCalculator
#include "misc/types.h"             // for Biome, Biome::HILL
#include "polygon.h"
#include "primitives/hexagon.h"   // for Hexagon
#include "primitives/pentagon.h"  // for Pentagon
#include "ridge_impl/river_ribbon.h"
#include "terrain/terrain_snapshot_conversion.h"
#include "terrain/terrain_snapshot_summary.h"
#include "terrain/terrain_hydrology.h"
#include "terrain_catalog.generated.h"
#include "misc/terrain_godot_settings.h"
#include "polyhedron/ridge_based_polyhedron.h"
#include "polyhedron/ridge_polyhedron.h"
#include "polyhedron/prism_polyhedron.h"
#include "tal/arrays.h"           // for Vector3Array, Array
#include "tal/callable.h"         // for Callable
#include "tal/godot_core.h"       // for D_METHOD, ClassDB
#include "tal/material.h"         // for ShaderMaterial
#include "tal/noise.h"            // for FastNoiseLite
#include "tal/shader.h"           // for Shader
#include "tal/texture.h"          // for Texture
#include "tal/vector2.h"          // for Vector2
#include "tal/vector3.h"          // for Vector3
#include "tal/vector3i.h"         // for Vector3i

namespace sota {

namespace {

Vector3Array packed_triangles(const TerrainTriangleMesh& triangles) {
  Vector3Array vertices;
  vertices.resize(static_cast<int64_t>(triangles.size() * 3));
  int64_t index = 0;
  for (const auto& triangle : triangles) {
    for (const auto& point : triangle) {
      vertices.set(index++, Vector3(point.x, point.y, point.z));
    }
  }
  return vertices;
}

}  // namespace

int PolygonWrapper::CNT = 0;

Polyhedron::Polyhedron() : _executor(TerrainExecutionProfileId::Polyhedron) {
  bind_terrain_passes();
  _texture[Biome::PLAIN] = Ref<Texture>();
  _texture[Biome::HILL] = Ref<Texture>();
  _texture[Biome::WATER] = Ref<Texture>();
  _texture[Biome::MOUNTAIN] = Ref<Texture>();
}

void Polyhedron::_bind_methods() {
  ClassDB::bind_method(D_METHOD("get_terrain_snapshot_summary"), &Polyhedron::get_terrain_snapshot_summary);
  ClassDB::bind_method(D_METHOD("get_terrain_execution_trace"), &Polyhedron::get_terrain_execution_trace);
  ClassDB::bind_method(D_METHOD("get_biome_preview_tiles"), &Polyhedron::get_biome_preview_tiles);
  ClassDB::bind_method(D_METHOD("get_water_feature_preview"), &Polyhedron::get_water_feature_preview);
  ClassDB::bind_method(D_METHOD("set_render_rivers", "enabled"), &Polyhedron::set_render_rivers);
  ClassDB::bind_method(D_METHOD("get_render_rivers"), &Polyhedron::get_render_rivers);
  ADD_PROPERTY(PropertyInfo(Variant::BOOL, "render_rivers"), "set_render_rivers", "get_render_rivers");
  ADD_SIGNAL(MethodInfo("biome_preview_changed"));

  ClassDB::bind_method(D_METHOD("set_climate_settings", "settings"), &Polyhedron::set_climate_settings);
  ClassDB::bind_method(D_METHOD("get_climate_settings"), &Polyhedron::get_climate_settings);
  ClassDB::bind_method(D_METHOD("get_climate_overlay"), &Polyhedron::get_climate_overlay);
  ClassDB::bind_method(D_METHOD("_refresh_climate_overlay"), &Polyhedron::refresh_climate_overlay);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "climate_settings", PROPERTY_HINT_RESOURCE_TYPE, "ClimateSettings"),
               "set_climate_settings", "get_climate_settings");
  ADD_SIGNAL(MethodInfo("climate_overlay_changed"));

  ClassDB::bind_method(D_METHOD("set_biome_settings", "settings"), &Polyhedron::set_biome_settings);
  ClassDB::bind_method(D_METHOD("get_biome_settings"), &Polyhedron::get_biome_settings);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "biome_settings", PROPERTY_HINT_RESOURCE_TYPE, "BiomeSettings"),
               "set_biome_settings", "get_biome_settings");

  ClassDB::bind_method(D_METHOD("set_biome_elevation_range", "range"), &Polyhedron::set_biome_elevation_range);
  ClassDB::bind_method(D_METHOD("get_biome_elevation_range"), &Polyhedron::get_biome_elevation_range);
  ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "biome_elevation_range"), "set_biome_elevation_range",
               "get_biome_elevation_range");

  ClassDB::bind_method(D_METHOD("init"), &Polyhedron::init);

  ClassDB::bind_method(D_METHOD("get_patch_resolution"), &Polyhedron::get_patch_resolution);
  ClassDB::bind_method(D_METHOD("set_patch_resolution", "p_patch_resolution"), &Polyhedron::set_patch_resolution);
  ADD_PROPERTY(PropertyInfo(Variant::INT, "patch_resolution"), "set_patch_resolution", "get_patch_resolution");

  ClassDB::bind_method(D_METHOD("get_divisions"), &Polyhedron::get_divisions);
  ClassDB::bind_method(D_METHOD("set_divisions", "p_divisions"), &Polyhedron::set_divisions);
  ADD_PROPERTY(PropertyInfo(Variant::INT, "divisions"), "set_divisions", "get_divisions");

  ClassDB::bind_method(D_METHOD("get_shader"), &Polyhedron::get_shader);
  ClassDB::bind_method(D_METHOD("set_shader", "p_shader"), &Polyhedron::set_shader);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "shader", PROPERTY_HINT_RESOURCE_TYPE, "Shader"), "set_shader",
               "get_shader");

  ClassDB::bind_method(D_METHOD("get_biomes_noise"), &Polyhedron::get_biomes_noise);
  ClassDB::bind_method(D_METHOD("set_biomes_noise", "p_biomes_noise"), &Polyhedron::set_biomes_noise);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "noise_biomes", PROPERTY_HINT_RESOURCE_TYPE, "Noise"), "set_biomes_noise",
               "get_biomes_noise");

  ADD_GROUP("Textures", "texture_");
  ClassDB::bind_method(D_METHOD("get_water_texture"), &Polyhedron::get_water_texture);
  ClassDB::bind_method(D_METHOD("set_water_texture", "p_texture"), &Polyhedron::set_water_texture);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture_water", PROPERTY_HINT_RESOURCE_TYPE, "Texture"),
               "set_water_texture", "get_water_texture");

  ClassDB::bind_method(D_METHOD("get_plain_texture"), &Polyhedron::get_plain_texture);
  ClassDB::bind_method(D_METHOD("set_plain_texture", "p_texture"), &Polyhedron::set_plain_texture);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture_plain", PROPERTY_HINT_RESOURCE_TYPE, "Texture"),
               "set_plain_texture", "get_plain_texture");

  ClassDB::bind_method(D_METHOD("get_hill_texture"), &Polyhedron::get_hill_texture);
  ClassDB::bind_method(D_METHOD("set_hill_texture", "p_texture"), &Polyhedron::set_hill_texture);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture_hill", PROPERTY_HINT_RESOURCE_TYPE, "Texture"),
               "set_hill_texture", "get_hill_texture");

  ClassDB::bind_method(D_METHOD("get_mountain_texture"), &Polyhedron::get_mountain_texture);
  ClassDB::bind_method(D_METHOD("set_mountain_texture", "p_texture"), &Polyhedron::set_mountain_texture);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture_mountain", PROPERTY_HINT_RESOURCE_TYPE, "Texture"),
               "set_mountain_texture", "get_mountain_texture");
}

void Polyhedron::set_divisions(const int p_divisions) {
  _divisions = p_divisions > 1 ? p_divisions : 1;
  init();
}

void Polyhedron::set_patch_resolution(const int p_patch_resolution) {
  _patch_resolution = p_patch_resolution;
  init();
}

void Polyhedron::set_shader(const Ref<Shader> p_shader) {
  _shader = p_shader;
  init();
}

TerrainState Polyhedron::get_terrain_state_snapshot() const {
  if (_snapshot_availability.available_through() && !_executor.running()) {
    return _executor.state();
  }
  return {};
}

Dictionary Polyhedron::get_terrain_snapshot_summary() const {
  if (_snapshot_availability.available_through() && !_executor.running()) {
    return make_terrain_snapshot_summary(_executor.state());
  }
  return make_terrain_snapshot_summary({});
}

Array Polyhedron::get_terrain_execution_trace() const {
  return make_terrain_execution_trace(_executor, TerrainExecutionProfileId::Polyhedron);
}

Array Polyhedron::get_biome_preview_tiles() const {
  Array tiles;
  const auto& state = _executor.state();
  if (!state.base_geometry) {
    return tiles;
  }
  for (const auto& [id, tile] : *state.base_geometry) {
    Vector3Array points;
    for (const auto& point : tile.corners) {
      points.push_back(Vector3(point.x, point.y, point.z));
    }
    Array entry;
    entry.push_back(static_cast<int>(state.base_biomes->at(id)));
    entry.push_back(points);
    tiles.push_back(entry);
  }
  return tiles;
}

void Polyhedron::set_climate_settings(const Ref<ClimateSettings>& settings) {
  if (_climate_overlay.set_settings(settings, Callable(this, "_refresh_climate_overlay"))) {
    refresh_climate_overlay();
  }
}

Ref<ClimateSettings> Polyhedron::get_climate_settings() const {
  return _climate_overlay.settings();
}

Array Polyhedron::get_climate_overlay() const {
  return _climate_overlay.tiles();
}

void Polyhedron::set_render_rivers(bool enabled) {
  if (_render_rivers != enabled) {
    _render_rivers = enabled;
    refresh_rendering();
  }
}

bool Polyhedron::get_render_rivers() const { return _render_rivers; }

void Polyhedron::refresh_rendering() {
  auto snapshot_update = _snapshot_availability.begin_update();
  if (!_executor.state().topology) {
    snapshot_update.complete();
  } else if (execute_terrain()) {
    snapshot_update.complete(1);
  }
}

bool Polyhedron::generate_rendering(const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings) {
  auto& river = outputs.river_surface_geometry.emplace();
  auto& diagnostics = outputs.river_geometry_diagnostics.emplace();
  auto& water = outputs.water_surface_geometry.emplace();
  if (!settings.render_rivers || inputs.selected_channels->empty()) {
    return true;
  }
  std::map<int, const SotaMesh*> tiles;
  int id = 0;
  for (const auto* polygons : {&_hexagons, &_pentagons}) {
    for (auto* tile : *polygons) {
      tiles.emplace(id++, tile->mesh()->inner_mesh());
    }
  }
  std::map<int, Vector3Array> geometry;
  for (const auto& [tile_id, triangles] : *inputs.final_geometry) {
    geometry.emplace(tile_id, packed_triangles(triangles));
  }
  const auto vertices = make_river_network(*inputs.selected_channels, tiles, 0.0f, {}, 1.0f, geometry, &diagnostics);
  const auto surfaces = make_basin_surfaces(*inputs.terminal_basins, tiles, true, geometry);
  auto triangles = snapshot_triangles(vertices);
  if (!triangles) {
    return false;
  }
  river = std::move(*triangles);
  for (const auto& [source, target] : {std::pair{&surfaces.lake_tiles, &water.water},
                                       std::pair{&surfaces.marsh_tiles, &water.marshes}}) {
    for (const auto& [tile_id, points] : *source) {
      auto mesh = snapshot_triangles(points);
      if (!mesh) {
        return false;
      }
      target->emplace(tile_id, std::move(*mesh));
    }
  }
  return true;
}

void Polyhedron::apply_rendering(const TerrainState& state) {
  if (!state.river_surface_geometry || !state.water_surface_geometry || !state.terminal_basins) {
    update_river_mesh(*this, _river_network, {});
    return;
  }
  BasinSurfaces surfaces;
  // Match native basin and tile traversal order, including for sparse IDs.
  for (const auto& basin : *state.terminal_basins) {
    const bool lake = basin.type == TerminalBasinType::Lake;
    const auto& tiles = lake ? state.water_surface_geometry->water : state.water_surface_geometry->marshes;
    auto& vertices = lake ? surfaces.lakes : surfaces.marshes;
    for (const auto id : basin.tiles) {
      if (const auto tile = tiles.find(id); tile != tiles.end()) {
        vertices.append_array(packed_triangles(tile->second));
      }
    }
  }
  update_river_mesh(*this, _river_network, packed_triangles(*state.river_surface_geometry),
                    surfaces, get_water_texture(), true);
}

Dictionary Polyhedron::get_water_feature_preview() const {
  const auto& state = _executor.state();
  if (!state.final_hydrology) {
    return make_water_feature_preview({}, {}, {}, {});
  }
  std::vector<int> ids;
  ids.reserve(state.final_hydrology->size());
  for (const auto& [id, tile] : *state.final_hydrology) {
    ids.push_back(id);
  }
  static const RiverRouting empty;
  return make_water_feature_preview(*state.final_water_classification,
      state.selected_channels ? *state.selected_channels : empty, ids, *state.terminal_basins);
}

const HydrologyTerrain& Polyhedron::hydrology_terrain() const {
  if (!_hydrology_view) {
    _hydrology_view.emplace(_executor.state().final_hydrology.value_or(HydrologyTerrain{}));
  }
  return *_hydrology_view;
}

const WaterFeatures& Polyhedron::water_features() const {
  if (!_water_view) {
    _water_view.emplace(_executor.state().final_water_classification.value_or(WaterFeatures{}));
  }
  return *_water_view;
}

const RiverRouting& Polyhedron::river_routing() const {
  if (!_routing_view) {
    _routing_view.emplace(_executor.state().selected_channels.value_or(RiverRouting{}));
  }
  return *_routing_view;
}

void Polyhedron::sync_hydrology_views() {
  const auto& state = _executor.state();
  if (_hydrology_view) {
    *_hydrology_view = state.final_hydrology.value_or(HydrologyTerrain{});
  }
  if (_water_view) {
    *_water_view = state.final_water_classification.value_or(WaterFeatures{});
  }
  if (_routing_view) {
    *_routing_view = state.selected_channels.value_or(RiverRouting{});
  }
}

void Polyhedron::generate_climate(const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings) {
  _climate_overlay.clear();
  const ClimateSampler sampler(settings.climate_sampling);
  auto& covers = outputs.land_cover.emplace();
  TileTemperatureField temperatures;
  TileMoistureField moisture;
  for (const auto& [id, tile] : *inputs.base_geometry) {
    const auto biome = inputs.base_biomes->at(id);
    const auto center = tile.center;
    const auto sample = biome == Biome::WATER ? std::nullopt
        : sampler.sample_polyhedron(Vector3(center.x, center.y, center.z));
    const auto river = inputs.river_proximity->find(id);
    const float proximity = river != inputs.river_proximity->end() ? river->second : 0.0f;
    const auto climate = classify_sampled_climate(biome, sample, tile.summit, proximity, settings.river_moisture_boost,
                                                   settings.elevation_cooling, settings.climate_thresholds);
    _climate_overlay.append(climate);
    covers.emplace(id, climate.land_cover);
    if (climate.sample) {
      temperatures.emplace(id, climate.sample->temperature);
      moisture.emplace(id, climate.sample->moisture);
    }
  }
  if (temperatures.size() == inputs.base_geometry->size()) {
    outputs.temperature = std::move(temperatures);
    outputs.local_moisture = std::move(moisture);
  }
}

void Polyhedron::refresh_climate_overlay() {
  auto snapshot_update = _snapshot_availability.begin_update();
  if (!_executor.state().topology) {
    _climate_overlay.clear();
    snapshot_update.complete();
  } else if (execute_terrain()) {
    snapshot_update.complete(1);
  } else {
    return;
  }
  emit_signal("climate_overlay_changed");
}

TerrainSettings Polyhedron::resolved_terrain_settings() const {
  auto settings = make_terrain_settings(TerrainSettingsProfile::Polyhedron);
  settings.divisions = _divisions;
  settings.patch_resolution = _patch_resolution;
  settings.biome_thresholds = _biome_settings.is_valid() ? _biome_settings->thresholds() : BiomeThresholds{};
  const auto preset_range = _biome_settings.is_valid() ? _biome_settings->elevation_range() : BiomeElevationRange{};
  settings.biome_elevation_range = preset_range.is_valid() ? preset_range : _biome_elevation_range;
  settings.biome_noise = read_terrain_noise_settings(_biomes_noise);
  if (const auto* ridge_based = Object::cast_to<RidgeBasedPolyhedron>(this)) {
    settings.polyhedron_mesh_style = PolyhedronMeshStyle::Noise;
    settings.compression_factor = ridge_based->get_compression_factor();
    settings.plain_hill_noise = read_terrain_noise_settings(ridge_based->get_plain_noise());
    settings.ridge_noise = read_terrain_noise_settings(ridge_based->get_ridge_noise());
    settings.smooth_normals = ridge_based->get_smooth_normals();
  }
  if (const auto* ridge = Object::cast_to<RidgePolyhedron>(this)) {
    settings.polyhedron_mesh_style = PolyhedronMeshStyle::Ridge;
    settings.hill_level_ratio = ridge->get_biomes_hill_level_ratio();
    settings.ridge.top_ridge_offset = ridge->get_ridge_top_offset();
    settings.ridge.bottom_ridge_offset = ridge->get_ridge_bottom_offset();
  }
  if (const auto* prism = Object::cast_to<PrismPolyhedron>(this)) {
    settings.polyhedron_mesh_style = PolyhedronMeshStyle::Prism;
    settings.prism_water_height = prism->get_water_height();
    settings.prism_plain_height = prism->get_plain_height();
    settings.prism_hill_height = prism->get_hill_height();
    settings.prism_mountain_height = prism->get_mountain_height();
  }
  const auto climate = _climate_overlay.settings();
  settings.climate_enabled = climate.is_valid();
  if (climate.is_valid()) {
    settings.climate_sampling = climate->sampling();
    settings.climate_thresholds = climate->thresholds();
    settings.elevation_cooling = climate->get_elevation_cooling();
    settings.river_moisture_boost = climate->get_river_moisture_boost();
  }
  settings.render_rivers = _render_rivers;
  return settings;
}

TerrainAdapterSettings Polyhedron::resolved_adapter_settings() const {
  TerrainAdapterSettings settings;
  settings.shader = terrain_asset_reference(_shader);
  settings.biome_textures["plain"] = terrain_asset_reference(get_plain_texture());
  settings.biome_textures["hill"] = terrain_asset_reference(get_hill_texture());
  settings.biome_textures["mountain"] = terrain_asset_reference(get_mountain_texture());
  settings.biome_textures["water"] = terrain_asset_reference(get_water_texture());
  return settings;
}

void Polyhedron::bind_terrain_passes() {
  _executor.bind(TerrainExecutionId::GeneratePolyhedronBase,
                 [this](const TerrainPass&, const TerrainState&, TerrainState& outputs, const TerrainSettings&) {
    return generate_base_terrain(outputs);
  });
  _executor.bind(TerrainExecutionId::RoutePolyhedronRivers,
                 [](const TerrainPass&, const TerrainState& inputs, TerrainState& outputs, const TerrainSettings&) {
    outputs.initial_routing = route_rivers(*inputs.base_hydrology);
    return true;
  });
  _executor.bind(TerrainExecutionId::CalculatePolyhedronBasins,
                 [](const TerrainPass&, const TerrainState& inputs, TerrainState& outputs, const TerrainSettings&) {
    auto& terrain = outputs.final_hydrology.emplace(*inputs.base_hydrology);
    auto& routing = outputs.basin_routing.emplace(*inputs.initial_routing);
    auto& basins = outputs.terminal_basins.emplace(build_terminal_basins(terrain, routing));
    auto& water = outputs.final_water_classification.emplace(classify_water_features(terrain, *inputs.topology));
    const auto wet = wet_tile_order(water, basins);
    outputs.wet_tiles.emplace(wet.begin(), wet.end());
    return true;
  });
  _executor.bind(TerrainExecutionId::CapturePolyhedronChannels,
                 [](const TerrainPass&, const TerrainState& inputs, TerrainState& outputs, const TerrainSettings&) {
    // Native basin processing also owns the final channel flags.
    outputs.selected_channels = *inputs.basin_routing;
    outputs.river_proximity = river_proximity(*inputs.final_hydrology, *inputs.basin_routing);
    return true;
  });
  _executor.bind(TerrainExecutionId::CalculatePolyhedronClimate,
                 [this](const TerrainPass&, const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings) {
    generate_climate(inputs, outputs, settings);
    return true;
  });
  _executor.bind(TerrainExecutionId::CopyPolyhedronGeometry,
                 [](const TerrainPass&, const TerrainState& inputs, TerrainState& outputs, const TerrainSettings&) {
    auto& geometry = outputs.final_geometry.emplace();
    for (const auto& [id, tile] : *inputs.base_geometry) {
      geometry.emplace(id, tile.triangles);
    }
    return true;
  });
  _executor.bind(TerrainExecutionId::PreparePolyhedronRendering,
                 [this](const TerrainPass&, const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings) {
    return generate_rendering(inputs, outputs, settings);
  });
}

bool Polyhedron::execute_terrain(int maximum_stage) {
  const auto settings = resolved_terrain_settings();
  if (!settings.climate_enabled) {
    _climate_overlay.clear();
  }
  const bool success = _executor.execute(maximum_stage, settings, resolved_adapter_settings());
  sync_hydrology_views();
  if (!success) {
    update_river_mesh(*this, _river_network, {});
    printerr("Polyhedron terrain pass execution failed. Inspect get_terrain_execution_trace().");
  } else {
    for (const auto& pass : _executor.trace()) {
      if (pass.id == TerrainPassId::RenderingAndVegetation && pass.status == TerrainPassStatus::Executed) {
        apply_rendering(_executor.state());
      }
    }
  }
  return success;
}

void Polyhedron::set_biome_settings(const Ref<BiomeSettings>& settings) {
  if (_biome_settings == settings) {
    return;
  }
  const Callable regenerate(this, "init");
  if (_biome_settings.is_valid()) {
    _biome_settings->disconnect("changed", regenerate);
  }
  _biome_settings = settings;
  if (_biome_settings.is_valid()) {
    _biome_settings->connect("changed", regenerate);
  }
  init();
}

Ref<BiomeSettings> Polyhedron::get_biome_settings() const {
  return _biome_settings;
}

void Polyhedron::set_biome_elevation_range(Vector2 range) {
  const BiomeElevationRange bounds{static_cast<float>(range.x), static_cast<float>(range.y)};
  if (range != Vector2() && !bounds.is_valid()) {
    printerr("Invalid biome elevation range. Supply an increasing finite range or (0, 0) for local bounds.");
    return;
  }
  if (bounds.min == _biome_elevation_range.min && bounds.max == _biome_elevation_range.max) {
    return;
  }
  _biome_elevation_range = bounds;
  init();
}

Vector2 Polyhedron::get_biome_elevation_range() const {
  return Vector2(_biome_elevation_range.min, _biome_elevation_range.max);
}

void Polyhedron::set_generation_noise(Ref<FastNoiseLite>& field, const Ref<FastNoiseLite>& value) {
  if (field == value) {
    return;
  }
  const auto previous = field;
  field = value;
  const auto* ridge_based = Object::cast_to<RidgeBasedPolyhedron>(this);
  const bool still_used = previous == _biomes_noise || (ridge_based &&
      (previous == ridge_based->get_plain_noise() || previous == ridge_based->get_ridge_noise()));
  const Callable regenerate(this, "init");
  if (previous.is_valid() && !still_used && previous->is_connected("changed", regenerate)) {
    previous->disconnect("changed", regenerate);
  }
  if (field.is_valid() && !field->is_connected("changed", regenerate)) {
    field->connect("changed", regenerate);
  }
  init();
}

void Polyhedron::set_biomes_noise(const Ref<FastNoiseLite> p_biomes_noise) {
  set_generation_noise(_biomes_noise, p_biomes_noise);
}

// TODO: textures code copypasted from RidgeHexGridMap
void Polyhedron::set_plain_texture(const Ref<Texture> p_texture) {
  _texture[Biome::PLAIN] = p_texture;
  init();
}

void Polyhedron::set_hill_texture(const Ref<Texture> p_texture) {
  _texture[Biome::HILL] = p_texture;
  init();
}

void Polyhedron::set_water_texture(const Ref<Texture> p_texture) {
  _texture[Biome::WATER] = p_texture;
  init();
}

void Polyhedron::set_mountain_texture(const Ref<Texture> p_texture) {
  _texture[Biome::MOUNTAIN] = p_texture;
  init();
}

int Polyhedron::get_divisions() const { return _divisions; }
int Polyhedron::get_patch_resolution() const { return _patch_resolution; }
Ref<Shader> Polyhedron::get_shader() const { return _shader; }
Ref<FastNoiseLite> Polyhedron::get_biomes_noise() const { return _biomes_noise; }
Ref<Texture> Polyhedron::get_plain_texture() const { return _texture.find(Biome::PLAIN)->second; }
Ref<Texture> Polyhedron::get_hill_texture() const { return _texture.find(Biome::HILL)->second; }
Ref<Texture> Polyhedron::get_water_texture() const { return _texture.find(Biome::WATER)->second; }
Ref<Texture> Polyhedron::get_mountain_texture() const { return _texture.find(Biome::MOUNTAIN)->second; }

template <typename TGON>
std::optional<PolygonWrapper*> Polyhedron::insert_to_polygons(Vector3 start_point, float diameter, float R, float r,
                                                              int i, int j, Vector3Array icosahedron_points,
                                                              Vector3i triangle,
                                                              std::map<Vector3i, PolygonWrapper*>& polygons) const {
  float key_step = r / 3.0;
  auto f1 = [](float x) -> float { return sqrt(3) * x + sqrt(3) / 2; };
  auto f2 = [](float x) -> float { return -sqrt(3) * x + sqrt(3) / 2; };
  auto out_of_triangle = [f1, f2](float x, float z) -> bool { return z < 0 || z > f1(x) || z > f2(x); };

  Vector3 center(start_point.x + 2 * r * j, 0, start_point.z + diameter * 3.0 * i / 4.0);
  if (i & 1) {
    center.x += r;  // offset of odd rows of pent-/hexagons;
  }
  if ((center.z < -r / 2) || center.z > (f1(center.x) + r / 2) || center.z > (f2(center.x) + r / 2)) {
    return {};  // skip pent-/hexagons which are out of sample triangle
  }

  Vector3 mapped_center = map2d_to_3d(Vector2(center.x, center.z), icosahedron_points[triangle.x],
                                      icosahedron_points[triangle.y], icosahedron_points[triangle.z]);

  // use discrete values due to float fluctuations
  DiscreteVertex key = VertexToNormalDiscretizer::get_discrete_vertex(mapped_center, key_step);

  if (polygons.find(key) == polygons.end()) {
    polygons.insert(
        std::make_pair(key, memnew(PolygonWrapper(std::make_unique<TGON>(mapped_center, mapped_center.normalized())))));
  }
  PolygonWrapper* wrapper = polygons.find(key)->second;
  RegularPolygon* polygon = wrapper->polygon();
  for (float angle = -PI / 6, k = 0; k < 6; k++, angle += PI / 3) {
    Vector3 point(center.x + cos(angle) * R, 0, center.z + sin(angle) * R);
    if (!out_of_triangle(point.x, point.z)) {
      polygon->add_point(map2d_to_3d(Vector2(point.x, point.z), icosahedron_points[triangle.x],
                                     icosahedron_points[triangle.y], icosahedron_points[triangle.z]));
    }
  }
  return wrapper;
}

std::pair<std::vector<PolygonWrapper*>, std::vector<PolygonWrapper*>> Polyhedron::calculate_shapes() const {
  float r = (1.0 / 2) / (_patch_resolution + 1);
  float R = r * 2 / sqrt(3);
  float diameter = 2 * R;
  Vector3 start_point(-0.5, 0, 0);

  Vector3Array icosahedron_points = ico_points();
  Array indices = ico_indices();
  auto is_pentagon_ij = [this](int i, int j) -> bool {
    return (i == (_patch_resolution + 1)) ||  // last row contains center of pentagon
           (i == 0 &&
            (j == 0 || j == (_patch_resolution + 1)));  // first and last points of first row are centers of pentagon
  };

  std::map<Vector3i, PolygonWrapper*> hexagon_map;
  std::map<Vector3i, PolygonWrapper*> pentagon_map;
  std::map<CubeCoordinates, PolygonWrapper*> cube_to_discrete_vertex;
  for (int t = 0; t < 20; ++t) {
    cube_to_discrete_vertex.clear();
    Vector3i triangle = indices[t];
    for (int i = 0; i < _patch_resolution + 2; ++i) {
      for (int j = 0; j < _patch_resolution + 2; ++j) {
        std::optional<PolygonWrapper*> opt_key;
        if (is_pentagon_ij(i, j)) {
          opt_key = insert_to_polygons<Pentagon>(start_point, diameter, R, r, i, j, icosahedron_points, triangle,
                                                 pentagon_map);
        } else {
          opt_key =
              insert_to_polygons<Hexagon>(start_point, diameter, R, r, i, j, icosahedron_points, triangle, hexagon_map);
        }
        if (opt_key) {
          cube_to_discrete_vertex[offsetToCube(OffsetCoordinates{.row = i, .col = j})] = opt_key.value();
        }
      }
    }

    for (auto [cube_coords, wrapper_ptr] : cube_to_discrete_vertex) {
      for (auto n : neighbours(cube_coords)) {
        if (cube_to_discrete_vertex.contains(n)) {
          _neighbours_map[wrapper_ptr->id()].insert(cube_to_discrete_vertex[n]->id());
        }
      }
    }
  }

  int count_pentagon = 0;
  for (auto [a, b] : _neighbours_map) {
    if (b.size() == 5) {
      ++count_pentagon;
    } else if (b.size() != 6) {
      printerr("Condition 'neighbours count == 5 or 6' is not true");
    }
  }
  if (count_pentagon != 12) {
    printerr("Condition 'pentagon count == 12' is not true");
  }

  std::vector<PolygonWrapper*> hexagons_wrapped;
  for (auto it = hexagon_map.begin(); it != hexagon_map.end(); ++it) {
    PolygonWrapper* wrapper = it->second;
    wrapper->polygon()->check();
    wrapper->polygon()->sort_points();
    hexagons_wrapped.push_back(wrapper);
  }

  std::vector<PolygonWrapper*> pentagons_wrapped;
  for (auto it = pentagon_map.begin(); it != pentagon_map.end(); ++it) {
    PolygonWrapper* wrapper = it->second;
    wrapper->polygon()->check();
    wrapper->polygon()->sort_points();
    pentagons_wrapped.push_back(wrapper);
  }

  return std::make_pair(hexagons_wrapped, pentagons_wrapped);
}

void Polyhedron::clear() {
  update_river_mesh(*this, _river_network, {});
  clean_children(*this);

  _hexagons.clear();
  _pentagons.clear();
  _neighbours_map.clear();
  if (_hydrology_view) {
    _hydrology_view->clear();
  }
  if (_water_view) {
    *_water_view = {};
  }
  if (_routing_view) {
    _routing_view->clear();
  }
}

template <typename T>
void Polyhedron::process_ngons(std::vector<PolygonWrapper*>& ngons, float min_z, float max_z) {
  int id = 0;
  std::unordered_map<int, float> altitudes;
  for (PolygonWrapper* ngon : ngons) {
    if (_biomes_noise.ptr()) {
      altitudes[id] = _biomes_noise->get_noise_3dv(ngon->polygon()->center());
    } else {
      altitudes[id] = 0;
    }
    ++id;
  }

  for (auto [_, a] : altitudes) {
    min_z = std::min(min_z, a);
    max_z = std::max(max_z, a);
  }

  id = 0;
  const auto thresholds = _biome_settings.is_valid() ? _biome_settings->thresholds() : BiomeThresholds{};
  const auto preset_range = _biome_settings.is_valid() ? _biome_settings->elevation_range() : BiomeElevationRange{};
  const auto range = preset_range.is_valid() ? preset_range : _biome_elevation_range;
  BiomeCalculator biome_calculator(thresholds, range);
  for (PolygonWrapper* ngon : ngons) {
    Biome biome = biome_calculator.calculate_biome(min_z, max_z, altitudes[id]);
    ngon->set_biome(biome);

    Ref<ShaderMaterial> mat;
    mat.instantiate();
    if (_shader.ptr()) {
      mat->set_shader(_shader);
    }

    if (_texture.size() == 4) {
      mat->set_shader_parameter("water_texture", _texture[Biome::WATER].ptr());
      mat->set_shader_parameter("plain_texture", _texture[Biome::PLAIN].ptr());
      mat->set_shader_parameter("hill_texture", _texture[Biome::HILL].ptr());
      mat->set_shader_parameter("mountain_texture", _texture[Biome::MOUNTAIN].ptr());
    }

    set_material_parameters(mat);

    if constexpr (std::is_same_v<T, Hexagon>) {
      configure_hexagon(*ngon, biome, id, mat);
    } else {
      configure_pentagon(*ngon, biome, id, mat);
    }
  }
}

bool Polyhedron::generate_base_terrain(TerrainState& outputs) {
  clear();
  auto [hexes, pents] = calculate_shapes();
  _hexagons = std::move(hexes);
  _pentagons = std::move(pents);
  float min_z = std::numeric_limits<float>::max();
  float max_z = std::numeric_limits<float>::min();
  process_ngons<Hexagon>(_hexagons, min_z, max_z);
  process_ngons<Pentagon>(_pentagons, min_z, max_z);
  process_cells();
  calculate_normals();

  auto& geometry = outputs.base_geometry.emplace();
  auto& biomes = outputs.base_biomes.emplace();
  auto& hydrology = outputs.base_hydrology.emplace();
  outputs.topology = TerrainTopology::Closed;
  // Wrapper IDs are process-wide. Use native tile traversal order, hexagons
  // followed by pentagons, for reproducible terrain-local IDs.
  std::map<int, TileId> local_ids;
  int next_id = 0;
  for (const auto* polygons : {&_hexagons, &_pentagons}) {
    for (auto* tile : *polygons) {
      local_ids.emplace(tile->id(), next_id++);
    }
  }
  for (const auto* polygons : {&_hexagons, &_pentagons}) {
    for (auto* tile : *polygons) {
      const auto* mesh = tile->mesh()->inner_mesh();
      const auto vertices = mesh->get_vertices();
      const auto center = snapshot_point(tile->polygon()->center());
      auto corners = snapshot_points(tile->polygon()->points());
      auto triangles = snapshot_triangles(vertices);
      if (!center || !corners || !triangles) {
        return false;
      }
      float summit = 0.0f;
      for (const auto& vertex : vertices) {
        summit = std::max(summit, static_cast<float>(vertex.length() - 1.0));
      }
      const TileId id = local_ids.at(tile->id());
      HydrologyTile input{hydrology_elevation(*mesh), tile->biome() == Biome::WATER, false, {}};
      for (const int neighbor : _neighbours_map.at(tile->id())) {
        input.neighbours.push_back(local_ids.at(neighbor));
      }
      std::sort(input.neighbours.begin(), input.neighbours.end());
      geometry.emplace(id, BaseTerrainTile{*center, std::move(*corners), std::move(*triangles), summit});
      biomes.emplace(id, tile->biome());
      hydrology.emplace(id, std::move(input));
    }
  }
  return true;
}

void Polyhedron::init() {
  auto snapshot_update = _snapshot_availability.begin_update();
  _executor.invalidate(TerrainPassId::BaseTerrain);
  if (!execute_terrain()) {
    return;
  }
  // Preserve the existing intermediate overlay notification at regeneration.
  emit_signal("climate_overlay_changed");
  snapshot_update.complete(1);
  emit_signal("biome_preview_changed");
}

}  // namespace sota
