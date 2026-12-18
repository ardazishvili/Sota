#include "ridge_hex_grid.h"

#include <algorithm>  // for find, max, min
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>  // for reference_wrapper
#include <iterator>
#include <limits>  // for numeric_limits
#include <memory>  // for make_unique, alloca...
#include <numeric>
#include <optional>
#include <unordered_map>  // for unordered_map, unor...
#include <unordered_set>
#include <vector>

#include "algo/constants.h"
#include "algo/dsu.h"                  // for DSU
#include "core/general_utility.h"      // for GeneralUtility
#include "core/godot_utils.h"          // for clean_children
#include "core/hex_grid.h"             // for TilesLayout
#include "core/hex_mesh.h"             // for HexMeshParams
#include "core/hexagonal_utility.h"    // for HexagonalUtility
#include "core/mesh.h"                 // for SotaMesh
#include "core/rectangular_utility.h"  // for RectangularUtility
#include "core/smooth_shades_processor.h"
#include "core/tile_mesh.h"           // for TileMesh
#include "core/utils.h"               // for is_odd, pointy_top_...
#include "misc/biome_calculator.h"    // for BiomeCalculator
#include "misc/cube_coordinates.h"    // for CubeCoordinates
#include "misc/tile.h"                // for BiomeTile, Tile
#include "misc/types.h"               // for Biome, GroupedMeshV...
#include "misc/utilities.h"           // for create_ridge_mesh
#include "primitives/hexagon.h"       // for make_hexagon_at_pos...
#include "ridge_impl/ridge_config.h"  // for RidgeConfig
#include "ridge_impl/ridge_group.h"   // for RidgeGroup, GroupOf...
#include "ridge_impl/ridge_mesh.h"    // for RidgeMesh, RidgeHex...
#include "ridge_impl/river_ribbon.h"
#include "ridge_impl/ridge_set.h"     // for RidgeSet
#include "ridge_impl/terraformer.h"
#include "tal/callable.h"    // for Callable
#include "tal/godot_core.h"  // for D_METHOD, ClassDB
#include "tal/material.h"    // for ShaderMaterial
#include "tal/noise.h"       // for FastNoiseLite
#include "tal/texture.h"     // for Texture
#include "tal/vector3.h"     // for Vector3
#include "tal/vector3i.h"    // for Vector3i

namespace sota {
namespace {

enum TerrainLogLevel { LOG_OFF, LOG_PHASES, LOG_VERBOSE };

class TerrainPhaseLogger {
 public:
  explicit TerrainPhaseLogger(int level) : level_(level) {}

  template <typename Operation>
  void run(const char* phase, Operation operation) const {
    if (level_ == LOG_OFF) {
      operation();
      return;
    }

    print("[Sota terrain] Starting ", phase);
    if (level_ == LOG_PHASES) {
      operation();
      return;
    }

    const auto start = std::chrono::steady_clock::now();
    operation();
    const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;
    print("[Sota terrain] Finished ", phase, " in ", elapsed.count(), " ms");
  }

 private:
  int level_;
};

float cold_desert_relief_scale(int tile_id) {
  std::uint32_t hash = static_cast<std::uint32_t>(tile_id);
  hash ^= hash >> 16;
  hash *= 0x7feb352dU;
  hash ^= hash >> 15;
  hash *= 0x846ca68bU;
  hash ^= hash >> 16;
  switch (hash & 0x3U) {
    case 0:
      return 1.0f;
    case 1:
    case 2:
      return 0.55f;
    default:
      return 0.02f;
  }
}

}  // namespace

RidgeHexGrid::RidgeHexGrid() {
  _texture[Biome::PLAIN] = Ref<Texture>();
  _texture[Biome::HILL] = Ref<Texture>();
  _texture[Biome::WATER] = Ref<Texture>();
  _texture[Biome::MOUNTAIN] = Ref<Texture>();
}

void RidgeHexGrid::set_terrain_log_level(int level) {
  _terrain_log_level = std::clamp(level, int(LOG_OFF), int(LOG_VERBOSE));
}

int RidgeHexGrid::get_terrain_log_level() const {
  return _terrain_log_level;
}

void RidgeHexGrid::generate_terrain(int stage) {
  ERR_FAIL_COND_MSG(stage != STAGE_BASE_TERRAIN && stage != STAGE_INITIAL_WATER_BODIES &&
                        stage != STAGE_DRAINAGE_AND_RUNOFF && stage != STAGE_COMPLETE,
                    "Unsupported terrain generation stage.");
  _generation_stage = stage;
  init();
}

void RidgeHexGrid::set_generation_stage(int stage) {
  if (_generation_stage != stage) {
    generate_terrain(stage);
  }
}

int RidgeHexGrid::get_generation_stage() const { return _generation_stage; }

void RidgeHexGrid::clear_hydrology() {
  _hydrology_terrain.clear();
  _water_features = {};
  _river_routing.clear();
  _terminal_basins.clear();
  _river_proximity.clear();
  refresh_river_network();
}

void RidgeHexGrid::init() {
  _skip_hydrology_rebuild_once = false;
  const TerrainPhaseLogger log(_terrain_log_level);
  log.run("grid layout", [this] { init_col_row_layout(); });
  if (_col_row_layout.empty()) {
    _climate_relief_base.clear();
    _tiles_layout.clear();
    _cube_coord_to_tile_mesh.clear();
    clean_children(*this);
    clear_hydrology();
    refresh_climate_overlay();
    emit_signal("biome_preview_changed");
    return;
  }

  log.run("tile offsets", [this] { calculate_offsets(); });
  log.run("tile creation", [this] { make_tiles(); });

  calculate_geometry();
  refresh_climate_overlay();
  emit_signal("biome_preview_changed");
}

void RidgeHexGrid::calculate_base_geometry() {
  _climate_relief_base.clear();
  const TerrainPhaseLogger log(_terrain_log_level);
  log.run("tile coordinate mapping", [this] { assign_cube_coordinates_map(); });
  log.run("biome grouping", [this] { init_biomes(); });

  if (_terrain_log_level == LOG_VERBOSE) {
    std::uint64_t tile_count = 0;
    for (const auto& row : _tiles_layout) {
      tile_count += row.size();
    }
    const auto group_count = _mountain_groups.size() + _water_groups.size() + _plain_groups.size() + _hill_groups.size();
    print("[Sota terrain] Tiles: ", tile_count, ", biome groups: ", static_cast<std::uint64_t>(group_count));
  }

  const auto groups = all_groups();
  log.run("height preparation", [this, &groups] {
    _distance_map.clear();
    float min_height = std::numeric_limits<float>::max();
    float max_height = std::numeric_limits<float>::lowest();
    for (RidgeGroup& group : groups) {
      assign_neighbours(group.meshes());
      if (group.has_ridge_set()) {
        const auto offset = group.biome() == Biome::MOUNTAIN ? _ridge_config.top_ridge_offset
                                                             : _ridge_config.bottom_ridge_offset;
        group.init_ridges(_distance_map, offset, _divisions);
      }
      for (auto* mesh : group.meshes()) {
        mesh->calculate_initial_heights();
        const auto [low, high] = mesh->get_min_max_height();
        min_height = std::min(min_height, low);
        max_height = std::max(max_height, high);
      }
    }

    const float amplitude = max_height - min_height;
    const float compression = amplitude > 0.0f ? _biomes_plain_hill_gain / amplitude : 0.0f;
    for (RidgeGroup& group : groups) {
      for (auto* mesh : group.meshes()) {
        mesh->set_shift_compress(-min_height, compression);
      }
    }
  });
  log.run("final height calculation", [this, &groups] {
    for (RidgeGroup& group : groups) {
      for (auto* mesh : group.meshes()) {
        mesh->calculate_final_heights(_distance_map, _diameter, _divisions);
      }
    }
  });
  log.run("shared edge alignment", [this] { align_shared_edges(); });
  log.run("normal calculation", [this] { calculate_normals(); });
}

void RidgeHexGrid::calculate_geometry() {
  const TerrainPhaseLogger log(_terrain_log_level);
  log.run("base terrain", [this] { calculate_base_geometry(); });
  if (_generation_stage == STAGE_BASE_TERRAIN) {
    clear_hydrology();
    return;
  }
  if (_skip_hydrology_rebuild_once) {
    _skip_hydrology_rebuild_once = false;
  } else {
    log.run("hydrology", [this] { rebuild_hydrology_terrain(); });
    if (promote_terminal_lakes_to_water_tiles()) {
      // Rebuild biome groups and meshes once so generated lake tiles use WaterMesh,
      // while retaining hydrology computed from the original terrain heights.
      _skip_hydrology_rebuild_once = true;
      calculate_geometry();
      return;
    }
  }
  refresh_river_network();
  if (_terrain_log_level == LOG_VERBOSE) {
    std::uint64_t lakes = 0;
    std::uint64_t oceans = 0;
    for (const auto& body : _water_features.bodies) {
      if (body.type == WaterBodyType::Ocean) {
        ++oceans;
      } else {
        ++lakes;
      }
    }

    std::uint64_t sinks = 0;
    std::uint64_t river_segments = 0;
    for (const auto& [id, flow] : _river_routing) {
      sinks += !flow.downstream.has_value();
      river_segments += flow.river;
    }
    print("[Sota terrain] Hydrology summary: ", static_cast<std::uint64_t>(_water_features.shorelines.size()),
          " shoreline edges, ", lakes, " lakes, ", oceans, " oceans, ", sinks, " sinks, ", river_segments,
          " river segments");
  }
}

bool RidgeHexGrid::promote_terminal_lakes_to_water_tiles() {
  std::unordered_set<int> lake_ids;
  for (const auto& basin : _terminal_basins) {
    if (basin.type == TerminalBasinType::Lake) {
      lake_ids.insert(basin.tiles.begin(), basin.tiles.end());
    }
  }

  bool changed = false;
  for (std::size_t row = 0; row < _tiles_layout.size(); ++row) {
    for (std::size_t col = 0; col < _tiles_layout[row].size(); ++col) {
      auto* tile = static_cast<BiomeTile*>(_tiles_layout[row][col]);
      if (tile->biome() == Biome::WATER) {
        continue;
      }
      const auto layout = _col_row_layout[row][col];
      const int id = calculate_id(layout.x, layout.z);
      if (!lake_ids.contains(id)) {
        continue;
      }
      tile->replace_mesh(make_biome_mesh(Biome::WATER, id, layout));
      tile->set_biome(Biome::WATER);
      changed = true;
    }
  }
  return changed;
}

void RidgeHexGrid::_bind_methods() {
  ClassDB::bind_method(D_METHOD("generate_terrain", "stage"), &RidgeHexGrid::generate_terrain);
  ClassDB::bind_method(D_METHOD("set_generation_stage", "stage"), &RidgeHexGrid::set_generation_stage);
  ClassDB::bind_method(D_METHOD("get_generation_stage"), &RidgeHexGrid::get_generation_stage);
  ADD_PROPERTY(PropertyInfo(Variant::INT, "generation_stage", PROPERTY_HINT_ENUM,
                            "Base terrain:1,Initial water bodies:2,Drainage and runoff:5,Complete terrain:11"),
               "set_generation_stage", "get_generation_stage");
  BIND_CONSTANT(STAGE_BASE_TERRAIN);
  BIND_CONSTANT(STAGE_INITIAL_WATER_BODIES);
  BIND_CONSTANT(STAGE_DRAINAGE_AND_RUNOFF);
  BIND_CONSTANT(STAGE_COMPLETE);
  ClassDB::bind_method(D_METHOD("get_biome_preview_tiles"), &RidgeHexGrid::get_biome_preview_tiles);
  ClassDB::bind_method(D_METHOD("get_water_feature_preview"), &RidgeHexGrid::get_water_feature_preview);
  ClassDB::bind_method(D_METHOD("get_drainage_preview"), &RidgeHexGrid::get_drainage_preview);
  ClassDB::bind_method(D_METHOD("preview_terminal_basins", "runoff", "marsh_threshold", "lake_threshold"),
                       &RidgeHexGrid::preview_terminal_basins);
  ClassDB::bind_method(D_METHOD("preview_river_channels", "downstream", "runoff", "water_tiles", "runoff_threshold",
                               "target_length"), &RidgeHexGrid::preview_river_channels);
  ClassDB::bind_method(D_METHOD("set_render_rivers", "enabled"), &RidgeHexGrid::set_render_rivers);
  ClassDB::bind_method(D_METHOD("get_render_rivers"), &RidgeHexGrid::get_render_rivers);
  ClassDB::bind_method(D_METHOD("set_river_width_scale", "scale"), &RidgeHexGrid::set_river_width_scale);
  ClassDB::bind_method(D_METHOD("get_river_width_scale"), &RidgeHexGrid::get_river_width_scale);
  ADD_PROPERTY(PropertyInfo(Variant::BOOL, "render_rivers"),
               "set_render_rivers", "get_render_rivers");
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "river_width_scale", PROPERTY_HINT_RANGE, "0.5,4.0,0.1"),
               "set_river_width_scale", "get_river_width_scale");
  ClassDB::bind_method(D_METHOD("set_hex_edge_rivers", "enabled"), &RidgeHexGrid::set_hex_edge_rivers);
  ClassDB::bind_method(D_METHOD("get_hex_edge_rivers"), &RidgeHexGrid::get_hex_edge_rivers);
  ADD_PROPERTY(PropertyInfo(Variant::BOOL, "hex_edge_rivers"), "set_hex_edge_rivers", "get_hex_edge_rivers");
  ClassDB::bind_method(D_METHOD("set_river_density", "density"), &RidgeHexGrid::set_river_density);
  ClassDB::bind_method(D_METHOD("get_river_density"), &RidgeHexGrid::get_river_density);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "river_density", PROPERTY_HINT_RANGE, "0.25,4.0,0.05"),
               "set_river_density", "get_river_density");
  ClassDB::bind_method(D_METHOD("set_river_length", "length"), &RidgeHexGrid::set_river_length);
  ClassDB::bind_method(D_METHOD("get_river_length"), &RidgeHexGrid::get_river_length);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "river_length", PROPERTY_HINT_RANGE, "0.25,4.0,0.05"),
               "set_river_length", "get_river_length");
  ADD_SIGNAL(MethodInfo("biome_preview_changed"));

  ClassDB::bind_method(D_METHOD("set_climate_settings", "settings"), &RidgeHexGrid::set_climate_settings);
  ClassDB::bind_method(D_METHOD("get_climate_settings"), &RidgeHexGrid::get_climate_settings);
  ClassDB::bind_method(D_METHOD("get_climate_overlay"), &RidgeHexGrid::get_climate_overlay);
  ClassDB::bind_method(D_METHOD("set_river_moisture_paths", "paths", "widths"),
                       &RidgeHexGrid::set_river_moisture_paths, DEFVAL(Array()));
  ClassDB::bind_method(D_METHOD("clear_river_moisture_paths"), &RidgeHexGrid::clear_river_moisture_paths);
  ClassDB::bind_method(D_METHOD("set_latitude_moisture", "enabled"), &RidgeHexGrid::set_latitude_moisture);
  ClassDB::bind_method(D_METHOD("get_latitude_moisture"), &RidgeHexGrid::get_latitude_moisture);
  ADD_PROPERTY(PropertyInfo(Variant::BOOL, "latitude_moisture"),
               "set_latitude_moisture", "get_latitude_moisture");
  ClassDB::bind_method(D_METHOD("set_moisture_gradient_irregularity", "irregularity"),
                       &RidgeHexGrid::set_moisture_gradient_irregularity);
  ClassDB::bind_method(D_METHOD("get_moisture_gradient_irregularity"),
                       &RidgeHexGrid::get_moisture_gradient_irregularity);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "moisture_gradient_irregularity"),
               "set_moisture_gradient_irregularity", "get_moisture_gradient_irregularity");
  ClassDB::bind_method(D_METHOD("set_restrict_tundra_neighbors", "enabled"), &RidgeHexGrid::set_restrict_tundra_neighbors);
  ClassDB::bind_method(D_METHOD("get_restrict_tundra_neighbors"), &RidgeHexGrid::get_restrict_tundra_neighbors);
  ADD_PROPERTY(PropertyInfo(Variant::BOOL, "restrict_tundra_neighbors"),
               "set_restrict_tundra_neighbors", "get_restrict_tundra_neighbors");
  ClassDB::bind_method(D_METHOD("set_climate_relief", "dune_height", "tundra_height", "dune_direction_degrees",
                               "continuous_dunes"),
                       &RidgeHexGrid::set_climate_relief, DEFVAL(false));
  ClassDB::bind_method(D_METHOD("_refresh_climate_overlay"), &RidgeHexGrid::refresh_climate_overlay);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "climate_settings", PROPERTY_HINT_RESOURCE_TYPE, "ClimateSettings"),
               "set_climate_settings", "get_climate_settings");
  ADD_SIGNAL(MethodInfo("climate_overlay_changed"));

  ClassDB::bind_method(D_METHOD("set_biome_settings", "settings"), &RidgeHexGrid::set_biome_settings);
  ClassDB::bind_method(D_METHOD("get_biome_settings"), &RidgeHexGrid::get_biome_settings);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "biome_settings", PROPERTY_HINT_RESOURCE_TYPE, "BiomeSettings"),
               "set_biome_settings", "get_biome_settings");

  ClassDB::bind_method(D_METHOD("set_biome_elevation_range", "range"), &RidgeHexGrid::set_biome_elevation_range);
  ClassDB::bind_method(D_METHOD("get_biome_elevation_range"), &RidgeHexGrid::get_biome_elevation_range);
  ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "biome_elevation_range"), "set_biome_elevation_range",
               "get_biome_elevation_range");

  ClassDB::bind_method(D_METHOD("set_terrain_log_level", "level"), &RidgeHexGrid::set_terrain_log_level);
  ClassDB::bind_method(D_METHOD("get_terrain_log_level"), &RidgeHexGrid::get_terrain_log_level);
  ADD_PROPERTY(PropertyInfo(Variant::INT, "terrain_log_level", PROPERTY_HINT_ENUM, "Off,Phases,Verbose"),
               "set_terrain_log_level", "get_terrain_log_level");

  ClassDB::bind_method(D_METHOD("set_terraformer", "p_terraformer"), &RidgeHexGrid::set_terraformer);

  ClassDB::bind_method(D_METHOD("get_smooth_normals"), &RidgeHexGrid::get_smooth_normals);
  ClassDB::bind_method(D_METHOD("set_smooth_normals", "p_smooth_normals"), &RidgeHexGrid::set_smooth_normals);
  ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_smooth_normals"), "set_smooth_normals", "get_smooth_normals");

  ADD_GROUP("Ridge params", "ridge_");
  ClassDB::bind_method(D_METHOD("get_ridge_variation_min_bound"), &RidgeHexGrid::get_ridge_variation_min_bound);
  ClassDB::bind_method(D_METHOD("set_ridge_variation_min_bound", "p_ridge_variation_min_bound"),
                       &RidgeHexGrid::set_ridge_variation_min_bound);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ridge_variation_min_bound"), "set_ridge_variation_min_bound",
               "get_ridge_variation_min_bound");
  ClassDB::bind_method(D_METHOD("get_ridge_variation_max_bound"), &RidgeHexGrid::get_ridge_variation_max_bound);
  ClassDB::bind_method(D_METHOD("set_ridge_variation_max_bound", "p_ridge_variation_max_bound"),
                       &RidgeHexGrid::set_ridge_variation_max_bound);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ridge_variation_max_bound"), "set_ridge_variation_max_bound",
               "get_ridge_variation_max_bound");
  ClassDB::bind_method(D_METHOD("get_ridge_top_offset"), &RidgeHexGrid::get_ridge_top_offset);
  ClassDB::bind_method(D_METHOD("set_ridge_top_offset", "p_ridge_top_offset"), &RidgeHexGrid::set_ridge_top_offset);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ridge_top_offset"), "set_ridge_top_offset", "get_ridge_top_offset");
  ClassDB::bind_method(D_METHOD("get_ridge_bottom_offset"), &RidgeHexGrid::get_ridge_bottom_offset);
  ClassDB::bind_method(D_METHOD("set_ridge_bottom_offset", "p_ridge_bottom_offset"),
                       &RidgeHexGrid::set_ridge_bottom_offset);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "ridge_bottom_offset"), "set_ridge_bottom_offset",
               "get_ridge_bottom_offset");

  ADD_GROUP("Biomes params", "biomes_");
  ClassDB::bind_method(D_METHOD("get_biomes_hill_level_ratio"), &RidgeHexGrid::get_biomes_hill_level_ratio);
  ClassDB::bind_method(D_METHOD("set_biomes_hill_level_ratio", "p_biomes_hill_level_ratio"),
                       &RidgeHexGrid::set_biomes_hill_level_ratio);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "biomes_hill_level_ratio"), "set_biomes_hill_level_ratio",
               "get_biomes_hill_level_ratio");
  ClassDB::bind_method(D_METHOD("get_biomes_plain_hill_gain"), &RidgeHexGrid::get_biomes_plain_hill_gain);
  ClassDB::bind_method(D_METHOD("set_biomes_plain_hill_gain", "p_biomes_plain_hill_gain"),
                       &RidgeHexGrid::set_biomes_plain_hill_gain);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "biomes_plain_hill_gain"), "set_biomes_plain_hill_gain",
               "get_biomes_plain_hill_gain");

  ADD_GROUP("Noise", "noise_");
  ClassDB::bind_method(D_METHOD("get_biomes_noise"), &RidgeHexGrid::get_biomes_noise);
  ClassDB::bind_method(D_METHOD("set_biomes_noise", "p_biomes_noise"), &RidgeHexGrid::set_biomes_noise);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "noise_biomes", PROPERTY_HINT_RESOURCE_TYPE, "Noise"), "set_biomes_noise",
               "get_biomes_noise");

  ClassDB::bind_method(D_METHOD("get_hex_noise"), &RidgeHexGrid::get_hex_noise);
  ClassDB::bind_method(D_METHOD("set_hex_noise", "p_hex_noise"), &RidgeHexGrid::set_hex_noise);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "noise_plain_hill", PROPERTY_HINT_RESOURCE_TYPE, "Noise"), "set_hex_noise",
               "get_hex_noise");

  ClassDB::bind_method(D_METHOD("get_ridge_noise"), &RidgeHexGrid::get_ridge_noise);
  ClassDB::bind_method(D_METHOD("set_ridge_noise", "p_ridge_noise"), &RidgeHexGrid::set_ridge_noise);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "noise_mountain_water", PROPERTY_HINT_RESOURCE_TYPE, "Noise"),
               "set_ridge_noise", "get_ridge_noise");

  ADD_GROUP("Textures", "texture_");
  ClassDB::bind_method(D_METHOD("get_plain_texture"), &RidgeHexGrid::get_plain_texture);
  ClassDB::bind_method(D_METHOD("set_plain_texture", "p_texture"), &RidgeHexGrid::set_plain_texture);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture_plain", PROPERTY_HINT_RESOURCE_TYPE, "Texture"),
               "set_plain_texture", "get_plain_texture");

  ClassDB::bind_method(D_METHOD("get_hill_texture"), &RidgeHexGrid::get_hill_texture);
  ClassDB::bind_method(D_METHOD("set_hill_texture", "p_texture"), &RidgeHexGrid::set_hill_texture);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture_hill", PROPERTY_HINT_RESOURCE_TYPE, "Texture"),
               "set_hill_texture", "get_hill_texture");

  ClassDB::bind_method(D_METHOD("get_water_texture"), &RidgeHexGrid::get_water_texture);
  ClassDB::bind_method(D_METHOD("set_water_texture", "p_texture"), &RidgeHexGrid::set_water_texture);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture_water", PROPERTY_HINT_RESOURCE_TYPE, "Texture"),
               "set_water_texture", "get_water_texture");

  ClassDB::bind_method(D_METHOD("get_mountain_texture"), &RidgeHexGrid::get_mountain_texture);
  ClassDB::bind_method(D_METHOD("set_mountain_texture", "p_texture"), &RidgeHexGrid::set_mountain_texture);
  ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture_mountain", PROPERTY_HINT_RESOURCE_TYPE, "Texture"),
               "set_mountain_texture", "get_mountain_texture");
}

void RidgeHexGrid::set_terraformer(const Ref<Terraformer> p_terraformer) {
  p_terraformer->set_ridge_hex_grid(this);
  p_terraformer->set_tiles(&_tiles_layout);

  _tile_processors.push_back(p_terraformer);
}

void RidgeHexGrid::set_smooth_normals(const bool p_smooth_normals) {
  _smooth_normals = p_smooth_normals;
  calculate_normals();
}

void RidgeHexGrid::set_ridge_variation_min_bound(const float p_ridge_variation_min_bound) {
  _ridge_config.variation_min_bound = p_ridge_variation_min_bound;
  init();
}

void RidgeHexGrid::set_ridge_variation_max_bound(const float p_ridge_variation_max_bound) {
  _ridge_config.variation_max_bound = p_ridge_variation_max_bound;
  init();
}

void RidgeHexGrid::set_ridge_top_offset(float p_ridge_top_offset) {
  _ridge_config.top_ridge_offset = p_ridge_top_offset;
  init();
}

void RidgeHexGrid::set_ridge_bottom_offset(float p_ridge_bottom_offset) {
  _ridge_config.bottom_ridge_offset = p_ridge_bottom_offset;
  init();
}

void RidgeHexGrid::set_biomes_hill_level_ratio(float p_biomes_hill_level_ratio) {
  _biomes_hill_level_ratio = p_biomes_hill_level_ratio;
  init();
}

void RidgeHexGrid::set_biomes_plain_hill_gain(float p_biomes_plain_hill_gain) {
  _biomes_plain_hill_gain = p_biomes_plain_hill_gain;
  init();
}

Array RidgeHexGrid::get_biome_preview_tiles() const {
  Array tiles;
  if (_col_row_layout.empty()) {
    return tiles;
  }

  for (const auto& row : _tiles_layout) {
    for (const Tile* tile : row) {
      const auto* biome_tile = static_cast<const BiomeTile*>(tile);
      const auto coord = biome_tile->get_offset_coords();
      const auto center = _id_to_offset_coordinate.at(calculate_id(coord.row, coord.col));

      Vector3Array points;
      for (const auto& point : make_hexagon_at_position(center, _diameter).points()) {
        points.push_back(point);
      }
      Array entry;
      entry.push_back(static_cast<int>(biome_tile->biome()));
      entry.push_back(points);
      tiles.push_back(entry);
    }
  }
  return tiles;
}

void RidgeHexGrid::set_climate_settings(const Ref<ClimateSettings>& settings) {
  if (_climate_overlay.set_settings(settings, Callable(this, "_refresh_climate_overlay"))) {
    refresh_climate_overlay();
  }
}

Ref<ClimateSettings> RidgeHexGrid::get_climate_settings() const {
  return _climate_overlay.settings();
}

Array RidgeHexGrid::get_climate_overlay() const {
  return _climate_overlay.tiles();
}

void RidgeHexGrid::set_latitude_moisture(bool enabled) {
  if (_latitude_moisture != enabled) {
    _latitude_moisture = enabled;
    refresh_climate_overlay();
  }
}

bool RidgeHexGrid::get_latitude_moisture() const { return _latitude_moisture; }

void RidgeHexGrid::set_moisture_gradient_irregularity(float irregularity) {
  irregularity = std::clamp(std::isfinite(irregularity) ? irregularity : 0.0f, 0.0f, 1.0f);
  if (_moisture_gradient_irregularity != irregularity) {
    _moisture_gradient_irregularity = irregularity;
    refresh_climate_overlay();
  }
}

float RidgeHexGrid::get_moisture_gradient_irregularity() const { return _moisture_gradient_irregularity; }

void RidgeHexGrid::set_restrict_tundra_neighbors(bool enabled) {
  if (_restrict_tundra_neighbors != enabled) {
    _restrict_tundra_neighbors = enabled;
    refresh_climate_overlay();
  }
}

bool RidgeHexGrid::get_restrict_tundra_neighbors() const { return _restrict_tundra_neighbors; }

void RidgeHexGrid::set_climate_relief(float dune_height, float tundra_height, float dune_direction_degrees,
                                     bool continuous_dunes) {
  dune_height = std::clamp(std::isfinite(dune_height) ? dune_height : 0.0f, 0.0f, 0.3f);
  tundra_height = std::clamp(std::isfinite(tundra_height) ? tundra_height : 0.0f, 0.0f, 0.3f);
  dune_direction_degrees = std::isfinite(dune_direction_degrees) ? dune_direction_degrees : 0.0f;
  if (_dune_height == dune_height && _tundra_height == tundra_height &&
      _dune_direction_degrees == dune_direction_degrees && _continuous_dunes == continuous_dunes) {
    return;
  }
  _dune_height = dune_height;
  _tundra_height = tundra_height;
  _dune_direction_degrees = dune_direction_degrees;
  _continuous_dunes = continuous_dunes;
  refresh_climate_overlay();
}

void RidgeHexGrid::set_render_rivers(bool enabled) {
  if (_render_rivers != enabled) {
    _render_rivers = enabled;
    refresh_river_network();
  }
}

bool RidgeHexGrid::get_render_rivers() const { return _render_rivers; }

void RidgeHexGrid::set_hex_edge_rivers(bool enabled) {
  if (_hex_edge_rivers != enabled) {
    _hex_edge_rivers = enabled;
    refresh_river_network();
  }
}

bool RidgeHexGrid::get_hex_edge_rivers() const { return _hex_edge_rivers; }

void RidgeHexGrid::set_river_width_scale(float scale) {
  const float clamped = std::clamp(scale, 0.5f, 4.0f);
  if (std::abs(_river_width_scale - clamped) > 0.0001f) {
    _river_width_scale = clamped;
    refresh_river_network();
    emit_signal("biome_preview_changed");
  }
}

float RidgeHexGrid::get_river_width_scale() const { return _river_width_scale; }
void RidgeHexGrid::set_river_density(float density) {
  const float value = std::clamp(density, 0.25f, 4.0f);
  if (std::abs(_river_density - value) > 0.0001f) {
    _river_density = value;
    if (_generation_stage == STAGE_COMPLETE) {
      rebuild_hydrology_terrain();
      refresh_river_network();
    }
    emit_signal("biome_preview_changed");
  }
}
float RidgeHexGrid::get_river_density() const { return _river_density; }
void RidgeHexGrid::set_river_length(float length) {
  const float value = std::clamp(length, 0.25f, 4.0f);
  if (std::abs(_river_length - value) > 0.0001f) {
    _river_length = value;
    if (_generation_stage == STAGE_COMPLETE) {
      rebuild_hydrology_terrain();
      refresh_river_network();
    }
    emit_signal("biome_preview_changed");
  }
}
float RidgeHexGrid::get_river_length() const { return _river_length; }

void RidgeHexGrid::refresh_river_network() {
  if (!_render_rivers || _river_routing.empty()) {
    update_river_mesh(*this, _river_network, {});
    return;
  }

  const bool verbose = _terrain_log_level == LOG_VERBOSE;
  const TerrainPhaseLogger log(verbose ? LOG_VERBOSE : LOG_OFF);
  log.run("river mesh generation", [this, verbose] {
    std::map<int, const SotaMesh*> tiles;
    std::unordered_set<int> submerged_tiles;
    for (const auto& row : _tiles_layout) {
      for (const auto* tile : row) {
        const auto mesh = tile->mesh();
        const int id = mesh->get_id();
        tiles.emplace(id, mesh->inner_mesh());
        // Only promoted lake tiles still have routing entries after becoming water.
        if (static_cast<const BiomeTile*>(tile)->biome() == Biome::WATER && _river_routing.contains(id)) {
          submerged_tiles.insert(id);
        }
      }
    }
    const auto make_network = _hex_edge_rivers ? make_hex_edge_river_network : make_river_network;
    const auto vertices = make_network(_river_routing, tiles, _diameter, submerged_tiles, _river_width_scale);
    const auto water_texture = _texture.find(Biome::WATER);
    update_river_mesh(*this, _river_network, vertices, make_basin_surfaces(_terminal_basins, tiles, false),
                      water_texture == _texture.end() ? Ref<Texture>{} : water_texture->second);
    if (verbose) {
      print("[Sota terrain] ", _hex_edge_rivers ? "Hex-edge" : "Tile-crossing",
            " river mesh triangles: ", vertices.size() / 3);
    }
  });
}

std::vector<int> RidgeHexGrid::terrain_tile_ids() const {
  std::vector<int> ids;
  ids.reserve(_hydrology_terrain.size());
  if (!_col_row_layout.empty()) {
    for (const auto& row : _tiles_layout) {
      for (const auto* tile : row) {
        ids.push_back(tile->mesh()->get_id());
      }
    }
  }
  return ids;
}

Dictionary RidgeHexGrid::get_water_feature_preview() const {
  return make_water_feature_preview(_water_features, _river_routing, terrain_tile_ids(), _terminal_basins);
}

Dictionary RidgeHexGrid::get_drainage_preview() const {
  const auto ids = _generation_stage == STAGE_DRAINAGE_AND_RUNOFF || !_river_routing.empty()
                       ? terrain_tile_ids() : std::vector<int>{};
  return make_drainage_preview(_river_routing, ids);
}

Dictionary RidgeHexGrid::preview_terminal_basins(const FloatArray& runoff, float marsh_threshold,
                                                 float lake_threshold) const {
  ERR_FAIL_COND_V_MSG(_generation_stage != STAGE_DRAINAGE_AND_RUNOFF, Dictionary{},
                      "Basin preview requires the drainage and runoff stage.");
  const auto ids = terrain_tile_ids();
  ERR_FAIL_COND_V_MSG(runoff.size() != static_cast<int64_t>(ids.size()) || !std::isfinite(marsh_threshold) ||
                         !std::isfinite(lake_threshold) || marsh_threshold < 0.0f || lake_threshold < marsh_threshold,
                     Dictionary{}, "Invalid basin runoff field or thresholds.");
  std::map<int, float> weighted_runoff;
  for (std::size_t index = 0; index < ids.size(); ++index) {
    const float value = runoff[index];
    ERR_FAIL_COND_V_MSG(!std::isfinite(value) || value < 0.0f, Dictionary{},
                        "Basin runoff must be finite and nonnegative.");
    weighted_runoff.emplace(ids[index], value);
  }
  auto terrain = _hydrology_terrain;
  auto routing = _river_routing;
  const auto basins = build_terminal_basins(terrain, routing, marsh_threshold, lake_threshold, weighted_runoff);
  for (auto& [id, flow] : routing) {
    flow.river = false;
  }
  const auto water_features = classify_water_features(terrain, TerrainTopology::Bounded);
  std::map<int, const SotaMesh*> tiles;
  for (const auto& row : _tiles_layout) {
    for (const auto* tile : row) {
      const auto mesh = tile->mesh();
      tiles.emplace(mesh->get_id(), mesh->inner_mesh());
    }
  }
  const auto surfaces = make_basin_surfaces(basins, tiles);
  Dictionary preview;
  preview["water_features"] = make_water_feature_preview(water_features, routing, ids, basins, true);
  preview["drainage"] = make_drainage_preview(routing, ids);
  preview["lake_vertices"] = surfaces.lakes;
  preview["marsh_vertices"] = surfaces.marshes;
  return preview;
}

Dictionary RidgeHexGrid::preview_river_channels(const IntArray& downstream, const FloatArray& runoff,
                                                const IntArray& water_tiles, float runoff_threshold,
                                                int target_length) const {
  ERR_FAIL_COND_V_MSG(_generation_stage != STAGE_DRAINAGE_AND_RUNOFF, Dictionary{},
                      "River channel preview requires the drainage and runoff stage.");
  const auto ids = terrain_tile_ids();
  const auto size = static_cast<int64_t>(ids.size());
  ERR_FAIL_COND_V_MSG(downstream.size() != size || runoff.size() != size || !std::isfinite(runoff_threshold) ||
                         runoff_threshold < 0.0f || target_length < 1,
                     Dictionary{}, "Invalid river channel preview inputs.");
  auto terrain = _hydrology_terrain;
  std::vector<int> wet_ids;
  wet_ids.reserve(water_tiles.size());
  for (const int index : water_tiles) {
    ERR_FAIL_COND_V_MSG(index < 0 || index >= size, Dictionary{}, "Invalid water tile index.");
    terrain.at(ids[index]).water = true;
    wet_ids.push_back(ids[index]);
  }
  RiverRouting routing;
  std::map<int, float> weighted_runoff;
  std::map<int, int> indices;
  for (int index = 0; index < size; ++index) {
    const int next = downstream[index];
    const float value = runoff[index];
    ERR_FAIL_COND_V_MSG(next < -1 || next >= size || next == index || !std::isfinite(value) || value < 0.0f,
                        Dictionary{}, "Invalid downstream link or runoff value.");
    const int id = ids[index];
    indices.emplace(id, index);
    if (!terrain.at(id).water || next >= 0) {
      auto& flow = routing[id];
      if (next >= 0) {
        flow.downstream = ids[next];
      }
      weighted_runoff.emplace(id, value);
    }
  }
  select_river_channels(routing, runoff_threshold, target_length, weighted_runoff);
  IntArray rivers;
  for (const auto& [id, flow] : routing) {
    if (flow.river) {
      rivers.push_back(indices.at(id));
      rivers.push_back(indices.at(*flow.downstream));
    }
  }
  const auto proximity = river_proximity(terrain, routing);
  const auto shore_proximity = tile_proximity(terrain, wet_ids);
  FloatArray influence;
  FloatArray shore_influence;
  for (const int id : ids) {
    const auto value = proximity.find(id);
    influence.push_back(value != proximity.end() ? value->second : 0.0f);
    const auto shore = shore_proximity.find(id);
    shore_influence.push_back(shore != shore_proximity.end() ? shore->second : 0.0f);
  }
  Dictionary preview;
  preview["rivers"] = rivers;
  preview["river_proximity"] = influence;
  preview["shore_proximity"] = shore_influence;
  return preview;
}

void RidgeHexGrid::rebuild_hydrology_terrain() {
  if (_generation_stage == STAGE_BASE_TERRAIN) {
    return;
  }
  if (_generation_stage < STAGE_COMPLETE) {
    clear_hydrology();
  } else {
    _hydrology_terrain.clear();
  }
  for (const auto& row : _tiles_layout) {
    for (auto* tile_ptr : row) {
      auto* tile = static_cast<BiomeTile*>(tile_ptr);
      const auto mesh = tile->mesh();
      HydrologyTile input{hydrology_elevation(*mesh->inner_mesh()), tile->biome() == Biome::WATER, false, {}};
      for (auto* neighbour : get_neighbours(tile, std::nullopt)) {
        if (neighbour) {
          input.neighbours.push_back(neighbour->get_id());
        } else {
          input.boundary = true;
        }
      }
      _hydrology_terrain.emplace(mesh->get_id(), std::move(input));
    }
  }
  if (_generation_stage == STAGE_INITIAL_WATER_BODIES) {
    _water_features = classify_water_features(_hydrology_terrain, TerrainTopology::Bounded);
    return;
  }
  if (_generation_stage == STAGE_DRAINAGE_AND_RUNOFF) {
    _river_routing = route_rivers(_hydrology_terrain, std::numeric_limits<std::size_t>::max());
    _water_features = classify_water_features(_hydrology_terrain, TerrainTopology::Bounded);
    return;
  }
  _river_routing = route_rivers(_hydrology_terrain);
  _terminal_basins = build_terminal_basins(_hydrology_terrain, _river_routing);
  select_river_channels(_river_routing, static_cast<std::size_t>(std::round(8.0f / _river_density)),
                        static_cast<std::size_t>(std::round(8.0f * _river_length)));
  _water_features = classify_water_features(_hydrology_terrain, TerrainTopology::Bounded);
  _river_proximity = river_proximity(_hydrology_terrain, _river_routing);
}

void RidgeHexGrid::set_river_moisture_paths(const Array& paths, const Array& widths) {
  ERR_FAIL_COND_MSG(!widths.is_empty() && widths.size() != paths.size(),
                    "River moisture widths must match the supplied paths.");
  std::vector<RiverMoistureSegment> segments;
  for (int i = 0; i < paths.size(); ++i) {
    ERR_FAIL_COND_MSG(paths[i].get_type() != Variant::PACKED_VECTOR3_ARRAY,
                      "River moisture paths must be packed arrays of grid-local Vector3 points.");
    const Vector3Array path = paths[i];
    FloatArray path_widths;
    if (!widths.is_empty()) {
      ERR_FAIL_COND_MSG(widths[i].get_type() != Variant::PACKED_FLOAT32_ARRAY,
                        "River moisture widths must be packed float arrays.");
      path_widths = widths[i];
      ERR_FAIL_COND_MSG(path_widths.size() != path.size(), "Specify one width per river moisture point.");
    }
    for (int point = 0; point < path.size(); ++point) {
      ERR_FAIL_COND_MSG(!path[point].is_finite(), "River moisture points must be finite.");
      ERR_FAIL_COND_MSG(!path_widths.is_empty() && (!std::isfinite(path_widths[point]) || path_widths[point] < 0.0f),
                        "River moisture widths must be finite and nonnegative.");
      if (point == 0) {
        continue;
      }
      const Vector2 start(path[point - 1].x, path[point - 1].z);
      const Vector2 end(path[point].x, path[point].z);
      if (start != end) {
        segments.push_back({start, end, path_widths.is_empty() ? -1.0f : path_widths[point - 1],
                            path_widths.is_empty() ? -1.0f : path_widths[point]});
      }
    }
  }
  if (!_river_moisture_segments || *_river_moisture_segments != segments) {
    _river_moisture_segments = std::move(segments);
    refresh_climate_overlay();
  }
}

void RidgeHexGrid::clear_river_moisture_paths() {
  if (_river_moisture_segments) {
    _river_moisture_segments.reset();
    refresh_climate_overlay();
  }
}

float RidgeHexGrid::climate_river_proximity(int id, const Vector3& center) const {
  if (!_river_moisture_segments) {
    const auto river = _river_proximity.find(id);
    return river == _river_proximity.end() ? 0.0f : river->second;
  }
  if (_diameter <= 0.0f) {
    return 0.0f;
  }

  const Vector2 point(center.x, center.z);
  float proximity = 0.0f;
  for (const auto& [start, end, start_width, end_width] : *_river_moisture_segments) {
    const auto edge = end - start;
    const auto along = std::clamp((point - start).dot(edge) / edge.length_squared(), real_t(0), real_t(1));
    const float width = std::lerp(start_width, end_width, static_cast<float>(along));
    const float reach = width < 0.0f ? _diameter * 2.5f
                                    : std::clamp(_diameter * 0.6f + width * 14.0f, _diameter * 0.6f, _diameter * 2.5f);
    const float influence = std::max(0.0f, 1.0f - static_cast<float>(point.distance_to(start + edge * along)) / reach);
    proximity = std::max(proximity, influence * influence * (3.0f - 2.0f * influence));
  }
  return proximity;
}

void RidgeHexGrid::refresh_climate_overlay() {
  if (_generation_stage < STAGE_COMPLETE) {
    _climate_overlay.clear();
    emit_signal("climate_overlay_changed");
    return;
  }
  const bool restored_relief = restore_climate_relief();
  std::vector<std::pair<SotaMesh*, LandCover>> relief_candidates;
  std::uint64_t tile_count = 0;
  std::uint64_t water_count = 0;
  std::uint64_t unclassified_count = 0;
  std::array<std::uint64_t, 10> land_cover_counts{};
  TerrainPhaseLogger log(_terrain_log_level);
  log.run("climate overlay", [this, &tile_count, &water_count, &unclassified_count,
                              &land_cover_counts, &relief_candidates] {
    _climate_overlay.clear();
    const auto settings = _climate_overlay.settings();
    if (settings.is_valid() && !_col_row_layout.empty()) {
      const ClimateSampler sampler(settings->sampling());
      const auto north_row = _col_row_layout.front().empty() ? 0 : _col_row_layout.front().front().x;
      const auto south_row = _col_row_layout.back().empty() ? north_row : _col_row_layout.back().front().x;
      struct ClimateTile {
        SotaMesh* mesh;
        Biome biome;
        TileClimate climate;
      };
      std::vector<ClimateTile> climate_tiles;
      std::unordered_map<int, LandCover> covers_by_id;
      const float shore_boost = settings->get_shore_moisture_boost();
      std::map<int, float> shore_proximity;
      if (shore_boost > 0.0f) {
        // Use the final water tiles, including lakes promoted during geometry generation.
        std::vector<int> water_tiles;
        for (const auto& row : _tiles_layout) {
          for (const auto* tile : row) {
            if (static_cast<const BiomeTile*>(tile)->biome() == Biome::WATER) {
              water_tiles.push_back(tile->mesh()->get_id());
            }
          }
        }
        shore_proximity = tile_proximity(_hydrology_terrain, water_tiles);
      }
      for (const auto& row : _tiles_layout) {
        for (const auto* tile : row) {
          const auto* biome_tile = static_cast<const BiomeTile*>(tile);
          const auto biome = biome_tile->biome();
          auto& mesh = *tile->mesh()->inner_mesh();
          auto sample = biome == Biome::WATER ? std::nullopt : sampler.sample_grid(mesh.base().center());
          if (sample) {
            // Offset rows increase toward positive Z, the south edge of the grid.
            const float southward = south_row > north_row
                                        ? float(biome_tile->get_offset_coords().row - north_row) / (south_row - north_row)
                                        : 0.5f;
            if (_latitude_moisture) {
              float moisture = 0.8f * southward;
              if (_moisture_gradient_irregularity > 0.0f) {
                // Sample two curves across the grid, then interpolate north to south.
                // This bends both boundaries while keeping moisture increasing down the grid.
                const float x = mesh.base().center().x;
                const auto north = sampler.sample_grid(Vector3(x, 0.0f, 0.0f)).value_or(*sample);
                const auto south = sampler.sample_grid(Vector3(x, 0.0f, 6.0f * _diameter)).value_or(*sample);
                const float variation = std::lerp(north.moisture, south.moisture, southward) - 0.5f;
                moisture += 0.8f * _moisture_gradient_irregularity * variation;
              }
              sample->moisture = std::clamp(moisture, 0.0f, 1.0f);
            }
            if (const auto shore = shore_proximity.find(mesh.get_id()); shore != shore_proximity.end()) {
              sample->moisture = std::min(1.0f, sample->moisture + shore_boost * shore->second);
            }
          }
          const float proximity = sample && settings->get_river_moisture_boost() > 0.0f
                                      ? climate_river_proximity(mesh.get_id(), mesh.base().center())
                                      : 0.0f;
          const auto climate = _climate_overlay.classify(biome, sample, mesh, proximity);
          climate_tiles.push_back({&mesh, biome, climate});
          if (_restrict_tundra_neighbors) {
            covers_by_id.emplace(mesh.get_id(), climate.land_cover);
          }
        }
      }

      for (auto [mesh, biome, climate] : climate_tiles) {
        if (_restrict_tundra_neighbors && climate.land_cover == LandCover::TUNDRA) {
          const auto& neighbors = _hydrology_terrain.at(mesh->get_id()).neighbours;
          const bool needs_buffer = std::any_of(neighbors.begin(), neighbors.end(), [this, &covers_by_id](int id) {
            const auto cover = covers_by_id.at(id);
            return !_hydrology_terrain.at(id).water && cover != LandCover::TUNDRA &&
                   cover != LandCover::BOREAL_FOREST && cover != LandCover::COLD_DESERT;
          });
          if (needs_buffer) {
            climate.land_cover = LandCover::BOREAL_FOREST;
          }
        }
        _climate_overlay.append(climate);
        if ((_dune_height > 0.0f || _tundra_height > 0.0f) &&
            (biome == Biome::PLAIN || biome == Biome::HILL)) {
          relief_candidates.emplace_back(mesh, climate.land_cover);
        }
        ++tile_count;
        if (biome == Biome::WATER) {
          ++water_count;
        } else {
          const auto cover = static_cast<std::size_t>(climate.land_cover);
          if (cover < land_cover_counts.size()) {
            ++land_cover_counts[cover];
          }
          unclassified_count += climate.land_cover == LandCover::NONE;
        }
      }
    }
  });
  if (restored_relief || !relief_candidates.empty()) {
    log.run("climate relief", [this, &relief_candidates, restored_relief] {
      apply_climate_relief(relief_candidates);
      if (restored_relief || !_climate_relief_base.empty()) {
        calculate_normals();
      }
    });
  }
  if (_terrain_log_level == LOG_VERBOSE) {
    print("[Sota terrain] Climate summary: ", tile_count, " tiles, ", water_count, " water, ",
          unclassified_count, " unclassified");
    constexpr std::array<const char*, 10> land_cover_names{
        "none",          "cold desert", "tundra",         "boreal forest", "desert",
        "grassland",     "temperate forest", "hot desert", "savanna",       "tropical forest",
    };
    for (std::size_t cover = 1; cover < land_cover_counts.size(); ++cover) {
      if (land_cover_counts[cover] > 0) {
        print("[Sota terrain]   ", land_cover_names[cover], ": ", land_cover_counts[cover]);
      }
    }
    const auto settings = _climate_overlay.settings();
    if (settings.is_valid()) {
      print("[Sota terrain]   seed: ", settings->get_seed(), ", elevation cooling: ",
            settings->get_elevation_cooling());
    } else {
      print("[Sota terrain]   climate settings: disabled");
    }
  }
  emit_signal("climate_overlay_changed");
}

bool RidgeHexGrid::restore_climate_relief() {
  if (_climate_relief_base.empty()) {
    return false;
  }
  for (const auto& row : _tiles_layout) {
    for (const auto* tile : row) {
      auto* mesh = tile->mesh()->inner_mesh();
      const auto base = _climate_relief_base.find(mesh->get_id());
      if (base != _climate_relief_base.end()) {
        mesh->set_vertices(base->second);
      }
    }
  }
  _climate_relief_base.clear();
  return true;
}

void RidgeHexGrid::apply_climate_relief(const std::vector<std::pair<SotaMesh*, LandCover>>& candidates) {
  if (candidates.empty() || _diameter <= 0.0f) {
    return;
  }
  std::unordered_set<int> protected_tiles;
  for (const auto& edge : _water_features.shorelines) {
    protected_tiles.insert(edge.land_tile);
  }
  for (const auto& [id, flow] : _river_routing) {
    if (flow.river && flow.downstream) {
      protected_tiles.insert(id);
      protected_tiles.insert(*flow.downstream);
    }
  }
  if (_river_moisture_segments) {
    // Authored rivers also need a flat corridor when climate relief is enabled.
    for (const auto& [mesh, cover] : candidates) {
      const auto center = mesh->base().center();
      const Vector2 point(center.x, center.z);
      for (const auto& [start, end, start_width, end_width] : *_river_moisture_segments) {
        const auto edge = end - start;
        const auto along = std::clamp((point - start).dot(edge) / edge.length_squared(), real_t(0), real_t(1));
        const float radius = (_diameter + std::max({0.0f, start_width, end_width})) * 0.5f;
        if (point.distance_squared_to(start + edge * along) <= radius * radius) {
          protected_tiles.insert(mesh->get_id());
          break;
        }
      }
    }
  }

  Ref<FastNoiseLite> stone_noise;
  stone_noise.instantiate();
  stone_noise->set_frequency(2.2f);
  const float angle = _dune_direction_degrees * PI / 180.0;
  const Vector2 wind(std::cos(angle), std::sin(angle));
  const auto across = Vector2(-wind.y, wind.x);
  const float apothem = small_radius(_diameter);
  const auto is_dune_cover = [](LandCover cover) {
    return cover == LandCover::DESERT || cover == LandCover::HOT_DESERT;
  };
  using BoundaryEdge = std::pair<Vector2, Vector2>;
  std::map<int, std::vector<BoundaryEdge>> dune_boundaries;
  if (_continuous_dunes && _dune_height > 0.0f) {
    // Matching edges on two eligible dune tiles are interior to the sand field.
    std::map<DiscreteVertex, std::pair<int, BoundaryEdge>> exposed_edges;
    for (const auto& [mesh, cover] : candidates) {
      const auto id = mesh->get_id();
      if (!is_dune_cover(cover) || protected_tiles.contains(id)) {
        continue;
      }
      const auto corners = mesh->base().points();
      for (std::size_t i = 0; i < corners.size(); ++i) {
        const auto first = corners[i];
        const auto second = corners[(i + 1) % corners.size()];
        const auto midpoint = (first + second) * 0.5f;
        const DiscreteVertex key(std::lround(midpoint.x / (apothem * 0.5f)), 0,
                                 std::lround(midpoint.z / (_diameter * 0.125f)));
        const BoundaryEdge edge{Vector2(first.x, first.z), Vector2(second.x, second.z)};
        const auto [it, inserted] = exposed_edges.try_emplace(key, id, edge);
        if (!inserted) {
          exposed_edges.erase(it);
        }
      }
    }
    for (const auto& [key, boundary] : exposed_edges) {
      dune_boundaries[boundary.first].push_back(boundary.second);
    }
  }

  for (const auto& [mesh, cover] : candidates) {
    const bool dunes = is_dune_cover(cover);
    float height = 0.0f;
    if (dunes) {
      height = _dune_height;
    } else if (cover == LandCover::TUNDRA) {
      height = _tundra_height;
    } else if (cover == LandCover::COLD_DESERT) {
      height = _tundra_height * cold_desert_relief_scale(mesh->get_id());
    }
    if (height <= 0.0f || protected_tiles.contains(mesh->get_id())) {
      continue;
    }

    const auto base = mesh->get_vertices();
    auto vertices = base;
    const auto center = mesh->base().center();
    const bool continuous = dunes && _continuous_dunes;
    const auto fade_width = _diameter * (continuous ? 0.28f : 0.22f);
    std::vector<BoundaryEdge> nearby_boundaries;
    if (continuous) {
      const auto append_boundaries = [&dune_boundaries, &nearby_boundaries](int id) {
        if (const auto it = dune_boundaries.find(id); it != dune_boundaries.end()) {
          nearby_boundaries.insert(nearby_boundaries.end(), it->second.begin(), it->second.end());
        }
      };
      append_boundaries(mesh->get_id());
      for (const auto neighbor : _hydrology_terrain.at(mesh->get_id()).neighbours) {
        append_boundaries(neighbor);
      }
    }
    for (int i = 0; i < vertices.size(); ++i) {
      auto vertex = Vector3(base[i]);
      const auto offset = vertex - center;
      const auto x = std::abs(offset.x);
      const auto z = std::abs(offset.z);
      auto edge_distance = apothem - std::max(x, x * 0.5f + z * (2.0f * apothem / _diameter));
      if (continuous) {
        edge_distance = fade_width;
        const Vector2 point(vertex.x, vertex.z);
        for (const auto& [start, end] : nearby_boundaries) {
          const auto edge = end - start;
          const auto t = std::clamp((point - start).dot(edge) / edge.length_squared(), real_t(0), real_t(1));
          edge_distance = std::min(edge_distance, point.distance_to(start + edge * t));
        }
      }
      if (edge_distance <= _diameter * 0.00005f || vertex.y < 0.0f) {
        continue;
      }
      const auto fade = std::clamp(edge_distance / fade_width, real_t(0.0), real_t(1.0));
      const Vector2 position(vertex.x / _diameter, vertex.z / _diameter);
      real_t shape;
      if (dunes) {
        const auto along = position.dot(wind);
        const auto lateral = position.dot(across);
        const auto wave = continuous
                              ? along * 1.85 + std::sin(lateral * 3.2 + along * 0.7) * 0.25
                                    + std::sin(lateral * 6.1 - along * 1.6) * 0.08
                              : along * 1.05 + std::sin(lateral * 3.2) * 0.11;
        const auto phase = wave - std::floor(wave);
        // The crest has a long windward rise and a shorter lee slope.
        const auto slope = std::min(phase / 0.72, (1.0 - phase) / 0.28);
        shape = slope * slope * (3.0 - 2.0 * slope);
        if (continuous) {
          // Keep the trough smooth and leave a slight slope discontinuity at the crest.
          shape = slope * slope * (2.35 - 1.35 * slope) *
                  (0.74 + 0.26 * std::sin(lateral * 2.3 + along * 1.9));
        }
      } else {
        const auto stone = std::clamp(real_t(0.45f + stone_noise->get_noise_2d(position.x, position.y)),
                                      real_t(0.0), real_t(1.0));
        shape = stone * stone;
      }
      vertex.y += height * _diameter * shape * fade * fade * (3.0f - 2.0f * fade);
      vertices.set(i, vertex);
    }
    if (vertices != base) {
      _climate_relief_base.emplace(mesh->get_id(), base);
      mesh->set_vertices(vertices);
    }
  }
  if (_terrain_log_level == LOG_VERBOSE) {
    print("[Sota terrain] Climate relief tiles: ", static_cast<std::uint64_t>(_climate_relief_base.size()));
  }
}

void RidgeHexGrid::set_biome_settings(const Ref<BiomeSettings>& settings) {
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

Ref<BiomeSettings> RidgeHexGrid::get_biome_settings() const {
  return _biome_settings;
}

void RidgeHexGrid::set_biome_elevation_range(Vector2 range) {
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

Vector2 RidgeHexGrid::get_biome_elevation_range() const {
  return Vector2(_biome_elevation_range.min, _biome_elevation_range.max);
}

void RidgeHexGrid::set_biomes_noise(const Ref<FastNoiseLite> p_biomes_noise) {
  _biomes_noise = p_biomes_noise;
  if (_biomes_noise.ptr()) {
    _biomes_noise->connect("changed", Callable(this, "init"));
    init();
  }
}

void RidgeHexGrid::set_hex_noise(const Ref<FastNoiseLite> p_hex_noise) {
  _plain_noise = p_hex_noise;
  if (_plain_noise.ptr()) {
    _plain_noise->connect("changed", Callable(this, "init"));
    init();
  }
}

void RidgeHexGrid::set_ridge_noise(const Ref<FastNoiseLite> p_ridge_noise) {
  _ridge_noise = p_ridge_noise;
  if (_ridge_noise.ptr()) {
    _ridge_noise->connect("changed", Callable(this, "init"));
    init();
  }
}

void RidgeHexGrid::set_plain_texture(const Ref<Texture> p_texture) {
  _texture[Biome::PLAIN] = p_texture;
  init();
}

void RidgeHexGrid::set_hill_texture(const Ref<Texture> p_texture) {
  _texture[Biome::HILL] = p_texture;
  init();
}

void RidgeHexGrid::set_water_texture(const Ref<Texture> p_texture) {
  _texture[Biome::WATER] = p_texture;
  init();
}

void RidgeHexGrid::set_mountain_texture(const Ref<Texture> p_texture) {
  _texture[Biome::MOUNTAIN] = p_texture;
  init();
}

bool RidgeHexGrid::get_smooth_normals() const { return _smooth_normals; }
Ref<FastNoiseLite> RidgeHexGrid::get_biomes_noise() const { return _biomes_noise; }
Ref<FastNoiseLite> RidgeHexGrid::get_hex_noise() const { return _plain_noise; }
Ref<FastNoiseLite> RidgeHexGrid::get_ridge_noise() const { return _ridge_noise; }
float RidgeHexGrid::get_ridge_variation_min_bound() const { return _ridge_config.variation_min_bound; }
float RidgeHexGrid::get_ridge_variation_max_bound() const { return _ridge_config.variation_max_bound; }
float RidgeHexGrid::get_ridge_top_offset() const { return _ridge_config.top_ridge_offset; }
float RidgeHexGrid::get_ridge_bottom_offset() const { return _ridge_config.bottom_ridge_offset; }
float RidgeHexGrid::get_biomes_hill_level_ratio() const { return _biomes_hill_level_ratio; }
float RidgeHexGrid::get_biomes_plain_hill_gain() const { return _biomes_plain_hill_gain; }
Ref<Texture> RidgeHexGrid::get_plain_texture() const { return _texture.find(Biome::PLAIN)->second; }
Ref<Texture> RidgeHexGrid::get_hill_texture() const { return _texture.find(Biome::HILL)->second; }
Ref<Texture> RidgeHexGrid::get_water_texture() const { return _texture.find(Biome::WATER)->second; }
Ref<Texture> RidgeHexGrid::get_mountain_texture() const { return _texture.find(Biome::MOUNTAIN)->second; }

void RidgeHexGrid::calculate_offsets() {
  for (auto row : _col_row_layout) {
    for (auto val : row) {
      auto x_offset = val.z * pointy_top_x_offset(_diameter);
      x_offset += is_odd(val.x) ? pointy_top_x_offset(_diameter) / 2 : 0;

      auto z_offset = val.x * pointy_top_y_offset(_diameter);
      _id_to_offset_coordinate[calculate_id(val.x, val.z)] = Vector3(x_offset, 0, z_offset);
    }
  }
}

std::vector<std::vector<Biome>> RidgeHexGrid::calculate_biomes() {
  std::vector<std::vector<float>> altitudes;
  for (auto row : _col_row_layout) {
    altitudes.push_back({});
    for (auto val : row) {
      int id = calculate_id(val.x, val.z);
      Vector3 o = _id_to_offset_coordinate[id];
      if (_biomes_noise.ptr()) {
        altitudes.back().push_back(_biomes_noise->get_noise_2d(o.x, o.z));
      } else {
        altitudes.back().push_back(0.0f);
      }
    }
  }

  float min_z = std::numeric_limits<float>::max();
  float max_z = std::numeric_limits<float>::min();

  int row_num = _col_row_layout.size();

  for (int row = 0; row < row_num; ++row) {
    int col_num = _col_row_layout[row].size();
    for (int col = 0; col < col_num; ++col) {
      min_z = std::min(min_z, altitudes[row][col]);
      max_z = std::max(max_z, altitudes[row][col]);
    }
  }

  const auto thresholds = _biome_settings.is_valid() ? _biome_settings->thresholds() : BiomeThresholds{};
  const auto preset_range = _biome_settings.is_valid() ? _biome_settings->elevation_range() : BiomeElevationRange{};
  const auto range = preset_range.is_valid() ? preset_range : _biome_elevation_range;
  return BiomeCalculator(thresholds, range).calculate_biomes(min_z, max_z, altitudes);
}

Ref<RidgeMesh> RidgeHexGrid::make_biome_mesh(Biome biome, int id, Vector3i layout) {
  Ref<ShaderMaterial> mat;
  mat.instantiate();
  if (_shader.ptr()) {
    mat->set_shader(_shader);
  }
  if (_texture[biome].ptr()) {
    mat->set_shader_parameter("water_texture", _texture[Biome::WATER].ptr());
    mat->set_shader_parameter("plain_texture", _texture[Biome::PLAIN].ptr());
    mat->set_shader_parameter("hill_texture", _texture[Biome::HILL].ptr());
    mat->set_shader_parameter("mountain_texture", _texture[Biome::MOUNTAIN].ptr());

    mat->set_shader_parameter("top_offset", _ridge_config.top_ridge_offset);
    mat->set_shader_parameter("bottom_offset", _ridge_config.bottom_ridge_offset);
    mat->set_shader_parameter("hill_level_ratio", _biomes_hill_level_ratio);
  }

  Hexagon hex = make_hexagon_at_position(_id_to_offset_coordinate[id], _diameter);

  ClipOptions clip_options = get_clip_options(layout.x, layout.z);
  RidgeHexMeshParams params{
      .hex_mesh_params = HexMeshParams{id, _divisions, Orientation::Plane, TesselationMode::Iterative, mat,
                                       clip_options, _frame_state, _frame_offset},
      .plain_noise = _plain_noise,
      .ridge_noise = _ridge_noise,
  };

  Ref<RidgeMesh> m = create_ridge_mesh(biome, hex, params);
  return m;
}

BiomeTile* RidgeHexGrid::make_biome_tile(Biome biome, int row, int col) {
  Vector3i val = _col_row_layout[row][col];
  int id = calculate_id(val.x, val.z);

  return make_non_ref<BiomeTile>(make_biome_mesh(biome, id, val), this, biome,
                                 OffsetCoordinates{.row = val.x, .col = val.z}, row, col);
}

void RidgeHexGrid::make_tiles() {
  _tiles_layout.clear();
  clean_children(*this);

  std::vector<std::vector<Biome>> biomes = calculate_biomes();

  int row_num = _col_row_layout.size();
  for (int row = 0; row < row_num; ++row) {
    int col_num = _col_row_layout[row].size();
    _tiles_layout.push_back({});
    for (int col = 0; col < col_num; ++col) {
      Biome biome = biomes[row][col];

      _tiles_layout.back().push_back(make_biome_tile(biome, row, col));
    }
  }
}

std::vector<TileMesh*> RidgeHexGrid::meshes() {
  std::vector<TileMesh*> res;

  for (auto& row : _tiles_layout) {
    for (auto& tile_ptr : row) {
      res.push_back(tile_ptr->mesh().ptr());
    }
  }

  return res;
}

void RidgeHexGrid::calculate_normals() { SmoothShadesProcessor(meshes()).calculate_normals(_smooth_normals); }

void RidgeHexGrid::init_biomes() {
  _mountain_groups.clear();
  _water_groups.clear();
  _plain_groups.clear();
  _hill_groups.clear();

  BiomeGroups mountain_groups = collect_biome_groups(Biome::MOUNTAIN);
  for (auto group : mountain_groups) {
    _mountain_groups.emplace_back(group, std::make_unique<RidgeSet>(_ridge_config), Biome::MOUNTAIN);
  }

  BiomeGroups plain_groups = collect_biome_groups(Biome::PLAIN);
  for (auto group : plain_groups) {
    _plain_groups.emplace_back(group, Biome::PLAIN);
  }

  BiomeGroups hill_groups = collect_biome_groups(Biome::HILL);
  for (auto group : hill_groups) {
    _hill_groups.emplace_back(group, Biome::HILL);
  }

  BiomeGroups water_groups = collect_biome_groups(Biome::WATER);
  for (auto group : water_groups) {
    _water_groups.emplace_back(group, std::make_unique<RidgeSet>(_ridge_config), Biome::WATER);
  }
}

void RidgeHexGrid::update_biome(BiomeTile* biome_tile, Biome new_biome) {
  if (biome_tile->biome() == new_biome) {
    return;
  }

  const auto layout = _col_row_layout[biome_tile->row()][biome_tile->col()];
  const int id = calculate_id(layout.x, layout.z);
  biome_tile->replace_mesh(make_biome_mesh(new_biome, id, layout));
  biome_tile->set_biome(new_biome);

  calculate_geometry();
  refresh_climate_overlay();
  emit_signal("biome_preview_changed");
}

static bool is_member_of_group(const GroupOfRidgeMeshes* group, TileMesh* tile_mesh) {
  RidgeMesh* ridge_mesh = dynamic_cast<RidgeMesh*>(tile_mesh);
  return std::find(group->begin(), group->end(), ridge_mesh) != group->end();
};

Neighbours RidgeHexGrid::get_neighbours(BiomeTile* biome_tile, std::optional<const GroupOfRidgeMeshes*> group) {
  CubeCoordinates cube_cur = biome_tile->get_cube_coords();
  Neighbours hexagon_neighbours = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
  std::vector<CubeCoordinates> neighbours_hexes_coord = neighbours(cube_cur);

  for (unsigned int i = 0; i < neighbours_hexes_coord.size(); ++i) {
    CubeCoordinates n = neighbours_hexes_coord[i];
    const auto it = _cube_coord_to_tile_mesh.find(n);
    if (it != _cube_coord_to_tile_mesh.end() && (!group || is_member_of_group(*group, it->second))) {
      hexagon_neighbours[i] = it->second;
    }
  }
  return hexagon_neighbours;
}

void RidgeHexGrid::assign_neighbours(const GroupOfRidgeMeshes& group) {
  for (auto& row : _tiles_layout) {
    for (auto& tile_ptr : row) {
      BiomeTile* tile = dynamic_cast<BiomeTile*>(tile_ptr);
      if (!is_member_of_group(&group, tile->mesh().ptr())) {
        continue;
      }

      tile->set_neighbours(get_neighbours(tile, std::make_optional(&group)));
    }
  }
}

void RidgeHexGrid::assign_cube_coordinates_map() {
  _cube_coord_to_tile_mesh.clear();
  for (auto& row : _tiles_layout) {
    for (auto& tile_ptr : row) {
      BiomeTile* tile = dynamic_cast<BiomeTile*>(tile_ptr);
      _cube_coord_to_tile_mesh[tile->get_cube_coords()] = tile_ptr->mesh().ptr();
    }
  }
}

void RidgeHexGrid::align_shared_edges() {
  struct EdgeSample {
    SotaMesh* first_mesh;
    Vector3 position;
    bool shared = false;
  };
  struct TileEdges {
    SotaMesh* mesh;
    std::vector<std::pair<int, DiscreteVertex>> samples;
  };

  std::map<DiscreteVertex, EdgeSample> samples;
  std::vector<TileEdges> tile_edges;
  const float hex_radius = radius(_diameter);
  const float hex_apothem = small_radius(_diameter);
  const float x_step = hex_apothem / (_divisions * 2);
  const float z_step = hex_radius / (_divisions * 4);
  const float edge_tolerance = hex_radius * 0.00005f;

  for (const auto& row : _tiles_layout) {
    for (auto* tile : row) {
      auto* ridge_mesh = static_cast<RidgeMesh*>(tile->mesh().ptr());
      auto* mesh = ridge_mesh->inner_mesh();
      const auto center = mesh->base().center();
      const auto& base_vertices = ridge_mesh->initial_vertices();
      const auto vertices = mesh->get_vertices();
      auto& tile_entry = tile_edges.emplace_back(TileEdges{mesh, {}});

      for (int i = 0; i < base_vertices.size(); ++i) {
        const auto offset = Vector3(base_vertices[i]) - center;
        const auto x = std::abs(offset.x);
        const auto z = std::abs(offset.z);
        const bool on_edge = std::abs(x - hex_apothem) <= edge_tolerance ||
                             std::abs(z + x * hex_radius / (2 * hex_apothem) - hex_radius) <= edge_tolerance;
        if (offset.y != 0 || !on_edge) {
          continue;
        }

        // Match top-surface samples on the tessellation lattice, including clipped rows.
        const auto p = Vector3(vertices[i]);
        const DiscreteVertex key(std::lround(p.x / x_step), 0, std::lround(p.z / z_step));
        auto& sample = samples.try_emplace(key, EdgeSample{mesh, p}).first->second;
        sample.shared |= sample.first_mesh != mesh;
        // Never lift a submerged edge while closing a seam.
        sample.position.y = std::min(sample.position.y, p.y);
        tile_entry.samples.emplace_back(i, key);
      }
    }
  }

  for (const auto& tile : tile_edges) {
    auto vertices = tile.mesh->get_vertices();
    bool changed = false;
    for (const auto& [index, key] : tile.samples) {
      const auto& sample = samples.at(key);
      if (sample.shared && Vector3(vertices[index]) != sample.position) {
        vertices.set(index, sample.position);
        changed = true;
      }
    }
    if (changed) {
      tile.mesh->set_vertices(vertices);
    }
  }
}

// RectRidgeHexGrid definitions
void RectRidgeHexGrid::_bind_methods() {
  ClassDB::bind_method(D_METHOD("get_height"), &RectRidgeHexGrid::get_height);
  ClassDB::bind_method(D_METHOD("set_height", "p_height"), &RectRidgeHexGrid::set_height);
  ADD_PROPERTY(PropertyInfo(Variant::INT, "_height"), "set_height", "get_height");

  ClassDB::bind_method(D_METHOD("get_width"), &RectRidgeHexGrid::get_width);
  ClassDB::bind_method(D_METHOD("set_width", "p_width"), &RectRidgeHexGrid::set_width);
  ADD_PROPERTY(PropertyInfo(Variant::INT, "_width"), "set_width", "get_width");

  ClassDB::bind_method(D_METHOD("get_clipped_option"), &RectRidgeHexGrid::get_clipped_option);
  ClassDB::bind_method(D_METHOD("set_clipped_option", "p_clipped_option"), &RectRidgeHexGrid::set_clipped_option);
  ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_clipped"), "set_clipped_option", "get_clipped_option");

  ClassDB::bind_method(D_METHOD("set_biomes"), &RectRidgeHexGrid::set_biomes);
}

void RectRidgeHexGrid::set_height(const int p_height) {
  _height = p_height > 1 ? p_height : 1;
  init();
}

void RectRidgeHexGrid::set_width(const int p_width) {
  _width = p_width > 1 ? p_width : 1;
  init();
}

void RectRidgeHexGrid::set_clipped_option(const bool p_clipped_option) {
  _clipped = p_clipped_option;
  init();
}

int RectRidgeHexGrid::get_height() const { return _height; }
int RectRidgeHexGrid::get_width() const { return _width; }
bool RectRidgeHexGrid::get_clipped_option() const { return _clipped; }

void RectRidgeHexGrid::init_col_row_layout() {
  _col_row_layout = RectangularUtility::get_offset_coords_layout(_height, _width);
}

int RectRidgeHexGrid::calculate_id(int row, int col) const {
  return RectangularUtility::calculate_id(row, col, _width);
}

BiomeGroups RectRidgeHexGrid::collect_biome_groups(Biome b) {
  int height = _col_row_layout.size();
  int width = _col_row_layout[0].size();
  algo::DSU<RidgeMesh*> u(height, width);

  auto flat = [width](int i, int j) { return i * width + j; };
  for (auto row : _col_row_layout) {
    for (Vector3i v : row) {
      int i = v.x;
      int j = v.z;
      BiomeTile* tile = dynamic_cast<BiomeTile*>(_tiles_layout[i][j]);
      Biome biome = tile->biome();
      if (biome != b) {
        continue;
      }
      RidgeMesh* mesh = dynamic_cast<RidgeMesh*>(tile->mesh().ptr());
      u.push(flat(i, j), mesh);
      u.make_union(flat(i, j), flat(i - 1, j));
      if (_cube_coord_to_tile_mesh.contains(offsetToCube(OffsetCoordinates{i - 1, j + 1}))) {
        u.make_union(flat(i, j), flat(i - 1, j + 1));
      }
      if (_cube_coord_to_tile_mesh.contains(offsetToCube(OffsetCoordinates{i - 1, j - 1}))) {
        u.make_union(flat(i, j), flat(i - 1, j - 1));
      }
      if (_cube_coord_to_tile_mesh.contains(offsetToCube(OffsetCoordinates{i, j - 1}))) {
        u.make_union(flat(i, j), flat(i, j - 1));
      }
    }
  }
  return u.groups();
}

ClipOptions RectRidgeHexGrid::get_clip_options(int row, int col) const {
  if (!_clipped) {
    return {.left = false, .right = false, .up = false, .down = false};
  }
  return {.left = col == 0 && !is_odd(row),
          .right = col == (_width - 1) && is_odd(row),
          .up = row == (_height - 1),
          .down = row == 0};
}

void RectRidgeHexGrid::set_biomes(String str, int row_num, int col_num) {
  int n = str.length();
  if (n != (row_num * col_num)) {
    print("Wrong number of biomes in set_biomes method ");
    return;
  }
  for (int i = 0; i < n; ++i) {
    char c = str[i];
    if (c != 'P' && c != 'H' && c != 'M' && c != 'W') {
      print("Unknown type of terrain in set_biomes method");
    }
  }

  for (int i = 0; i < n; ++i) {
    int row = i / row_num;
    int col = i % col_num;
    _tiles_layout[row][col]->destroy();
    char c = str[i];
    switch (c) {
      case 'P':
        _tiles_layout[row][col] = make_biome_tile(Biome::PLAIN, row, col);
        break;
      case 'H':
        _tiles_layout[row][col] = make_biome_tile(Biome::HILL, row, col);
        break;
      case 'M':
        _tiles_layout[row][col] = make_biome_tile(Biome::MOUNTAIN, row, col);
        break;
      case 'W':
        _tiles_layout[row][col] = make_biome_tile(Biome::WATER, row, col);
        break;
    }
  }

  calculate_geometry();
  refresh_climate_overlay();
  emit_signal("biome_preview_changed");
}

// HexagonalRidgeHexGrid definitions
void HexagonalRidgeHexGrid::_bind_methods() {
  ClassDB::bind_method(D_METHOD("get_size"), &HexagonalRidgeHexGrid::get_size);
  ClassDB::bind_method(D_METHOD("set_size", "p_size"), &HexagonalRidgeHexGrid::set_size);
  ADD_PROPERTY(PropertyInfo(Variant::INT, "_size"), "set_size", "get_size");
  ClassDB::bind_method(D_METHOD("set_excluded_tile_ids", "ids"), &HexagonalRidgeHexGrid::set_excluded_tile_ids);
  ClassDB::bind_method(D_METHOD("get_excluded_tile_ids"), &HexagonalRidgeHexGrid::get_excluded_tile_ids);
  ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "excluded_tile_ids"),
               "set_excluded_tile_ids", "get_excluded_tile_ids");

  ClassDB::bind_method(D_METHOD("set_biomes"), &HexagonalRidgeHexGrid::set_biomes);
}

void HexagonalRidgeHexGrid::set_size(const int p_size) {
  _size = p_size > 1 ? p_size : 1;
  init();
}

int HexagonalRidgeHexGrid::get_size() const { return _size; }

void HexagonalRidgeHexGrid::set_excluded_tile_ids(const IntArray& ids) {
  if (_excluded_tile_ids == ids) {
    return;
  }
  _excluded_tile_ids = ids;
  init();
}

IntArray HexagonalRidgeHexGrid::get_excluded_tile_ids() const { return _excluded_tile_ids; }

void HexagonalRidgeHexGrid::init_col_row_layout() {
  _col_row_layout = HexagonalUtility::get_offset_coords_layout(_size);
  if (_excluded_tile_ids.is_empty()) {
    return;
  }
  const std::unordered_set<int> excluded(_excluded_tile_ids.begin(), _excluded_tile_ids.end());
  for (auto& row : _col_row_layout) {
    std::erase_if(row, [this, &excluded](const Vector3i& coordinates) {
      return excluded.contains(calculate_id(coordinates.x, coordinates.z));
    });
  }
  std::erase_if(_col_row_layout, [](const auto& row) { return row.empty(); });
}

int HexagonalRidgeHexGrid::calculate_id(int row, int col) const {
  return HexagonalUtility::calculate_id(row, col, _size);
}

BiomeGroups HexagonalRidgeHexGrid::collect_biome_groups(Biome b) {
  int width = _size * 2 + 1;
  algo::DSU<RidgeMesh*> u(width, width);

  auto flat = [width](int i, int j) { return i * width + j; };
  for (auto& row : _tiles_layout) {
    for (auto& tile_ptr : row) {
      BiomeTile* tile = dynamic_cast<BiomeTile*>(tile_ptr);
      Biome biome = tile->biome();
      if (biome != b) {
        continue;
      }
      auto offset_coords = tile->get_offset_coords();
      int i = offset_coords.row;
      int j = offset_coords.col;
      RidgeMesh* mesh = dynamic_cast<RidgeMesh*>(tile->mesh().ptr());
      u.push(flat(i, j), mesh);
      u.make_union(flat(i, j), flat(i - 1, j));
      if (_cube_coord_to_tile_mesh.contains(offsetToCube(OffsetCoordinates{i - 1, j + 1}))) {
        u.make_union(flat(i, j), flat(i - 1, j + 1));
      }
      if (_cube_coord_to_tile_mesh.contains(offsetToCube(OffsetCoordinates{i - 1, j - 1}))) {
        u.make_union(flat(i, j), flat(i - 1, j - 1));
      }
      if (_cube_coord_to_tile_mesh.contains(offsetToCube(OffsetCoordinates{i, j - 1}))) {
        u.make_union(flat(i, j), flat(i, j - 1));
      }
    }
  }
  return u.groups();
}

ClipOptions HexagonalRidgeHexGrid::get_clip_options(int row, int col) const {
  return {.left = false, .right = false, .up = false, .down = false};
}

void HexagonalRidgeHexGrid::set_biomes(String str, int size) {
  int n = std::accumulate(_tiles_layout.begin(), _tiles_layout.end(), 0,
                          [](int acc, const std::vector<Tile*>& row_of_tiles) { return acc + row_of_tiles.size(); });
  if (n != str.length()) {
    print("Wrong number of biomes in set_biomes method ");
    return;
  }
  for (int i = 0; i < n; ++i) {
    char c = str[i];
    if (c != 'P' && c != 'H' && c != 'M' && c != 'W') {
      print("Unknown type of terrain in set_biomes method");
    }
  }

  int str_index = 0;
  for (std::vector<Tile*>& row_of_tiles : _tiles_layout) {
    for (Tile* tile : row_of_tiles) {
      auto* biome_tile = dynamic_cast<BiomeTile*>(tile);
      int row = biome_tile->row();
      int col = biome_tile->col();
      _tiles_layout[row][col]->destroy();

      char c = str[str_index];
      switch (c) {
        case 'P':
          _tiles_layout[row][col] = make_biome_tile(Biome::PLAIN, row, col);
          break;
        case 'H':
          _tiles_layout[row][col] = make_biome_tile(Biome::HILL, row, col);
          break;
        case 'M':
          _tiles_layout[row][col] = make_biome_tile(Biome::MOUNTAIN, row, col);
          break;
        case 'W':
          _tiles_layout[row][col] = make_biome_tile(Biome::WATER, row, col);
          break;
      }
      ++str_index;
    }
  }

  calculate_geometry();
  refresh_climate_overlay();
  emit_signal("biome_preview_changed");
}

}  // namespace sota
