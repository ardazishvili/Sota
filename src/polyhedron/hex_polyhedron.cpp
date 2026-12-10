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

int PolygonWrapper::CNT = 0;

Polyhedron::Polyhedron() {
  _texture[Biome::PLAIN] = Ref<Texture>();
  _texture[Biome::HILL] = Ref<Texture>();
  _texture[Biome::WATER] = Ref<Texture>();
  _texture[Biome::MOUNTAIN] = Ref<Texture>();
}

void Polyhedron::_bind_methods() {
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

Array Polyhedron::get_biome_preview_tiles() const {
  Array tiles;
  for (const auto* polygons : {&_hexagons, &_pentagons}) {
    for (auto* tile : *polygons) {
      Vector3Array points;
      for (const auto& point : tile->polygon()->points()) {
        points.push_back(point);
      }
      Array entry;
      entry.push_back(static_cast<int>(tile->biome()));
      entry.push_back(points);
      tiles.push_back(entry);
    }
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
    refresh_river_network();
  }
}

bool Polyhedron::get_render_rivers() const { return _render_rivers; }

void Polyhedron::refresh_river_network() {
  if (!_render_rivers || _river_routing.empty()) {
    update_river_mesh(*this, _river_network, {});
    return;
  }

  std::map<int, const SotaMesh*> tiles;
  int id = 0;
  for (const auto* polygons : {&_hexagons, &_pentagons}) {
    for (auto* tile : *polygons) {
      tiles.emplace(id++, tile->mesh()->inner_mesh());
    }
  }
  update_river_mesh(*this, _river_network, make_river_network(_river_routing, tiles),
                    make_basin_surfaces(_terminal_basins, tiles), get_water_texture(), true);
}

Dictionary Polyhedron::get_water_feature_preview() const {
  std::vector<int> ids;
  ids.reserve(_hydrology_terrain.size());
  for (const auto& [id, tile] : _hydrology_terrain) {
    ids.push_back(id);
  }
  return make_water_feature_preview(_water_features, _river_routing, ids, _terminal_basins);
}

void Polyhedron::rebuild_hydrology_terrain() {
  _hydrology_terrain.clear();

  // Wrapper IDs are process-wide. Use tile order to get reproducible local IDs.
  std::map<int, int> local_ids;
  int next_id = 0;
  for (const auto* polygons : {&_hexagons, &_pentagons}) {
    for (auto* tile : *polygons) {
      local_ids.emplace(tile->id(), next_id++);
    }
  }

  for (const auto* polygons : {&_hexagons, &_pentagons}) {
    for (auto* tile : *polygons) {
      HydrologyTile input{
          hydrology_elevation(*tile->mesh()->inner_mesh()), tile->biome() == Biome::WATER, false, {}};
      for (const int neighbour : _neighbours_map.at(tile->id())) {
        input.neighbours.push_back(local_ids.at(neighbour));
      }
      std::sort(input.neighbours.begin(), input.neighbours.end());
      _hydrology_terrain.emplace(local_ids.at(tile->id()), std::move(input));
    }
  }
  _river_routing = route_rivers(_hydrology_terrain);
  _terminal_basins = build_terminal_basins(_hydrology_terrain, _river_routing);
  _water_features = classify_water_features(_hydrology_terrain, TerrainTopology::Closed);
  _river_proximity = river_proximity(_hydrology_terrain, _river_routing);
}

void Polyhedron::refresh_climate_overlay() {
  _climate_overlay.clear();
  const auto settings = _climate_overlay.settings();
  if (settings.is_valid()) {
    const ClimateSampler sampler(settings->sampling());
    int id = 0;
    for (const auto* polygons : {&_hexagons, &_pentagons}) {
      for (auto* tile : *polygons) {
        const auto biome = tile->biome();
        const auto sample = biome == Biome::WATER ? std::nullopt : sampler.sample_polyhedron(tile->polygon()->center());
        const auto river = _river_proximity.find(id++);
        const float proximity = river != _river_proximity.end() ? river->second : 0.0f;
        _climate_overlay.append(biome, sample, *tile->mesh()->inner_mesh(), proximity);
      }
    }
  }
  emit_signal("climate_overlay_changed");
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

void Polyhedron::set_biomes_noise(const Ref<FastNoiseLite> p_biomes_noise) {
  _biomes_noise = p_biomes_noise;
  if (_biomes_noise.ptr()) {
    _biomes_noise->connect("changed", Callable(this, "init"));
  }
  init();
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
  clean_children(*this);

  _hexagons.clear();
  _pentagons.clear();
  _neighbours_map.clear();
  _hydrology_terrain.clear();
  _water_features = {};
  _river_routing.clear();
  _terminal_basins.clear();
  _river_proximity.clear();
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

void Polyhedron::init() {
  clear();

  auto [hexes, pents] = calculate_shapes();
  _hexagons = hexes;
  _pentagons = pents;

  float min_z = std::numeric_limits<float>::max();
  float max_z = std::numeric_limits<float>::min();
  process_ngons<Hexagon>(_hexagons, min_z, max_z);
  process_ngons<Pentagon>(_pentagons, min_z, max_z);

  process_cells();
  calculate_normals();
  rebuild_hydrology_terrain();
  refresh_river_network();
  refresh_climate_overlay();
  emit_signal("biome_preview_changed");
}

}  // namespace sota
