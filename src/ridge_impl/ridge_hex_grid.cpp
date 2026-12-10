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

void RidgeHexGrid::init() {
  _skip_hydrology_rebuild_once = false;
  const TerrainPhaseLogger log(_terrain_log_level);
  log.run("grid layout", [this] { init_col_row_layout(); });
  if (_col_row_layout.empty()) {
    _hydrology_terrain.clear();
    _water_features = {};
    _river_routing.clear();
    _terminal_basins.clear();
    _river_proximity.clear();
    refresh_river_network();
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

void RidgeHexGrid::calculate_geometry() {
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
  ClassDB::bind_method(D_METHOD("get_biome_preview_tiles"), &RidgeHexGrid::get_biome_preview_tiles);
  ClassDB::bind_method(D_METHOD("get_water_feature_preview"), &RidgeHexGrid::get_water_feature_preview);
  ClassDB::bind_method(D_METHOD("set_render_rivers", "enabled"), &RidgeHexGrid::set_render_rivers);
  ClassDB::bind_method(D_METHOD("get_render_rivers"), &RidgeHexGrid::get_render_rivers);
  ADD_PROPERTY(PropertyInfo(Variant::BOOL, "render_rivers"),
               "set_render_rivers", "get_render_rivers");
  ADD_SIGNAL(MethodInfo("biome_preview_changed"));

  ClassDB::bind_method(D_METHOD("set_climate_settings", "settings"), &RidgeHexGrid::set_climate_settings);
  ClassDB::bind_method(D_METHOD("get_climate_settings"), &RidgeHexGrid::get_climate_settings);
  ClassDB::bind_method(D_METHOD("get_climate_overlay"), &RidgeHexGrid::get_climate_overlay);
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

void RidgeHexGrid::set_render_rivers(bool enabled) {
  if (_render_rivers != enabled) {
    _render_rivers = enabled;
    refresh_river_network();
  }
}

bool RidgeHexGrid::get_render_rivers() const { return _render_rivers; }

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
    const auto vertices = make_river_network(_river_routing, tiles, _diameter, submerged_tiles);
    const auto water_texture = _texture.find(Biome::WATER);
    update_river_mesh(*this, _river_network, vertices, make_basin_surfaces(_terminal_basins, tiles, false),
                      water_texture == _texture.end() ? Ref<Texture>{} : water_texture->second);
    if (verbose) {
      print("[Sota terrain] River mesh triangles: ", vertices.size() / 3);
    }
  });
}

Dictionary RidgeHexGrid::get_water_feature_preview() const {
  std::vector<int> ids;
  ids.reserve(_hydrology_terrain.size());
  if (!_col_row_layout.empty()) {
    for (const auto& row : _tiles_layout) {
      for (const auto* tile : row) {
        ids.push_back(tile->mesh()->get_id());
      }
    }
  }
  return make_water_feature_preview(_water_features, _river_routing, ids, _terminal_basins);
}

void RidgeHexGrid::rebuild_hydrology_terrain() {
  _hydrology_terrain.clear();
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
  _river_routing = route_rivers(_hydrology_terrain);
  _terminal_basins = build_terminal_basins(_hydrology_terrain, _river_routing);
  _water_features = classify_water_features(_hydrology_terrain, TerrainTopology::Bounded);
  _river_proximity = river_proximity(_hydrology_terrain, _river_routing);
}

void RidgeHexGrid::refresh_climate_overlay() {
  std::uint64_t tile_count = 0;
  std::uint64_t water_count = 0;
  std::uint64_t snow_count = 0;
  std::uint64_t unclassified_count = 0;
  std::array<std::uint64_t, 10> land_cover_counts{};
  TerrainPhaseLogger log(_terrain_log_level);
  log.run("climate overlay", [this, &tile_count, &water_count, &snow_count, &unclassified_count,
                              &land_cover_counts] {
    _climate_overlay.clear();
    const auto settings = _climate_overlay.settings();
    if (settings.is_valid() && !_col_row_layout.empty()) {
      const ClimateSampler sampler(settings->sampling());
      for (const auto& row : _tiles_layout) {
        for (const auto* tile : row) {
          const auto biome = static_cast<const BiomeTile*>(tile)->biome();
          const auto& mesh = *tile->mesh()->inner_mesh();
          const auto sample = biome == Biome::WATER ? std::nullopt : sampler.sample_grid(mesh.base().center());
          const auto river = _river_proximity.find(mesh.get_id());
          const float proximity = river != _river_proximity.end() ? river->second : 0.0f;
          const TileClimate climate = _climate_overlay.append(biome, sample, mesh, proximity);
          ++tile_count;
          if (biome == Biome::WATER) {
            ++water_count;
          } else {
            const auto cover = static_cast<std::size_t>(climate.land_cover);
            if (cover < land_cover_counts.size()) {
              ++land_cover_counts[cover];
            }
            if (climate.land_cover == LandCover::NONE) {
              ++unclassified_count;
            }
            if (climate.snow_covered) {
              ++snow_count;
            }
          }
        }
      }
    }
  });
  if (_terrain_log_level == LOG_VERBOSE) {
    print("[Sota terrain] Climate summary: ", tile_count, " tiles, ", water_count, " water, ", snow_count,
          " snow, ", unclassified_count, " unclassified");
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

  ClassDB::bind_method(D_METHOD("set_biomes"), &HexagonalRidgeHexGrid::set_biomes);
}

void HexagonalRidgeHexGrid::set_size(const int p_size) {
  _size = p_size > 1 ? p_size : 1;
  init();
}

int HexagonalRidgeHexGrid::get_size() const { return _size; }

void HexagonalRidgeHexGrid::init_col_row_layout() {
  _col_row_layout = HexagonalUtility::get_offset_coords_layout(_size);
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
