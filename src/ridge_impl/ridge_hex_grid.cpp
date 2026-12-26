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
#include "ridge_impl/sota_shoreline.h"
#include "ridge_impl/shore_geometry.h"
#include "ridge_impl/grid_vegetation.h"
#include "terrain_catalog.generated.h"
#include "terrain/terrain_snapshot_conversion.h"
#include "terrain/terrain_climate.h"
#include "terrain/terrain_hydrology.h"
#include "terrain/terrain_surface.h"
#include "terrain/terrain_snapshot_summary.h"
#include "ridge_impl/river_mesh.h"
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

Vector3 native_point(const geometry::Point& point) {
  return Vector3(static_cast<real_t>(point.x), static_cast<real_t>(point.y), static_cast<real_t>(point.z));
}

FloatArray packed_scalar_field(const std::optional<TileScalarField>& field, const std::vector<TileId>& ids) {
  FloatArray values;
  if (!field || field->size() != ids.size()) {
    return values;
  }
  for (const auto id : ids) {
    const auto found = field->find(id);
    if (found == field->end()) {
      return {};
    }
    values.push_back(found->second);
  }
  return values;
}

Dictionary water_level_preview(const TileScalarField& levels, const std::vector<TileId>& ids) {
  Dictionary result;
  for (std::size_t index = 0; index < ids.size(); ++index) {
    const auto found = levels.find(ids[index]);
    if (found != levels.end()) {
      result[static_cast<int>(index)] = found->second;
    }
  }
  return result;
}

Dictionary drainage_field_preview(const RiverRouting& routing, const std::vector<TileId>& ids,
                                  const TileScalarField& local, const TileScalarField& accumulated) {
  const auto drainage = make_drainage_preview(routing, ids);
  FloatArray contributions;
  FloatArray runoff;
  float peak = 0.0f;
  for (const int id : ids) {
    contributions.push_back(local.contains(id) ? local.at(id) : 0.0f);
    const float value = accumulated.contains(id) ? accumulated.at(id) : 0.0f;
    runoff.push_back(value);
    peak = std::max(peak, value);
  }
  FloatArray normalized;
  for (const float value : runoff) {
    normalized.push_back(peak > 0.0f ? std::sqrt(value / peak) : 0.0f);
  }
  Dictionary fields;
  fields["downstream"] = drainage["downstream"];
  fields["contributing_tiles"] = drainage["runoff"];
  fields["local_runoff"] = contributions;
  fields["runoff"] = runoff;
  fields["normalized_runoff"] = normalized;
  return fields;
}

IntArray packed_land_cover(const LandCoverField& covers, const std::vector<TileId>& ids) {
  IntArray values;
  for (const int id : ids) {
    values.push_back(static_cast<int>(covers.at(id)));
  }
  return values;
}

ByteArray packed_snow(const TileFlagField& snow, const std::vector<TileId>& ids) {
  ByteArray values;
  for (const int id : ids) {
    values.push_back(snow.at(id));
  }
  return values;
}

Vector3Array packed_triangles(const TerrainTriangleMesh& triangles) {
  Vector3Array vertices;
  vertices.resize(static_cast<int64_t>(triangles.size() * 3));
  int64_t index = 0;
  for (const auto& triangle : triangles) {
    for (const auto& point : triangle) {
      vertices.set(index++, native_point(point));
    }
  }
  return vertices;
}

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

// Spatial index of the actual native ribbon triangles in the XZ plane.
class RibbonFootprint {
 public:
  RibbonFootprint(const Vector3Array& vertices, float cell_size) : _cell_size(std::max(cell_size, 0.0001f)) {
    for (int index = 0; index + 2 < vertices.size(); index += 3) {
      std::array<Vector2, 3> triangle;
      for (int corner = 0; corner < 3; ++corner) {
        const Vector3 vertex = vertices[index + corner];
        triangle[corner] = Vector2(vertex.x, vertex.z);
      }
      const auto min = cell(Vector2(std::min({triangle[0].x, triangle[1].x, triangle[2].x}),
                                    std::min({triangle[0].y, triangle[1].y, triangle[2].y})));
      const auto max = cell(Vector2(std::max({triangle[0].x, triangle[1].x, triangle[2].x}),
                                    std::max({triangle[0].y, triangle[1].y, triangle[2].y})));
      for (int x = min.first; x <= max.first; ++x) {
        for (int y = min.second; y <= max.second; ++y) {
          _buckets[{x, y}].push_back(triangle);
        }
      }
    }
  }

  float distance_to(Vector2 point, float limit) const {
    const auto min = cell(point - Vector2(limit, limit));
    const auto max = cell(point + Vector2(limit, limit));
    real_t distance_squared = limit * limit;
    for (int x = min.first; x <= max.first; ++x) {
      for (int y = min.second; y <= max.second; ++y) {
        const auto bucket = _buckets.find({x, y});
        if (bucket == _buckets.end()) {
          continue;
        }
        for (const auto& triangle : bucket->second) {
          bool positive = false;
          bool negative = false;
          for (int corner = 0; corner < 3; ++corner) {
            const auto start = triangle[corner];
            const auto edge = triangle[(corner + 1) % 3] - start;
            const auto cross = edge.cross(point - start);
            positive |= cross > 0;
            negative |= cross < 0;
            const auto length = edge.length_squared();
            const auto t = length > 0 ? std::clamp((point - start).dot(edge) / length, real_t(0), real_t(1)) : 0;
            distance_squared = std::min(distance_squared, point.distance_squared_to(start + edge * t));
          }
          if (triangle[1] != triangle[0] && (triangle[1] - triangle[0]).cross(triangle[2] - triangle[0]) != 0 &&
              !(positive && negative)) {
            return 0.0f;
          }
        }
      }
    }
    return std::sqrt(distance_squared);
  }

 private:
  std::pair<int, int> cell(Vector2 point) const {
    return {static_cast<int>(std::floor(point.x / _cell_size)), static_cast<int>(std::floor(point.y / _cell_size))};
  }
  float _cell_size;
  std::map<std::pair<int, int>, std::vector<std::array<Vector2, 3>>> _buckets;
};

float smooth_fade(float start, float end, float value) {
  const float t = std::clamp((value - start) / (end - start), 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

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

std::optional<std::vector<Biome>> decode_authored_biomes(const String& symbols) {
  std::vector<Biome> biomes;
  biomes.reserve(static_cast<std::size_t>(symbols.length()));
  for (int index = 0; index < symbols.length(); ++index) {
    switch (symbols[index]) {
      case 'P':
        biomes.push_back(Biome::PLAIN);
        break;
      case 'H':
        biomes.push_back(Biome::HILL);
        break;
      case 'M':
        biomes.push_back(Biome::MOUNTAIN);
        break;
      case 'W':
        biomes.push_back(Biome::WATER);
        break;
      default:
        print("Unknown type of terrain in set_biomes method");
        return std::nullopt;
    }
  }
  return biomes;
}

}  // namespace

RidgeHexGrid::RidgeHexGrid() : _executor(TerrainExecutionProfileId::RidgeGrid) {
  bind_terrain_passes();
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
  ERR_FAIL_COND_MSG(stage < STAGE_BASE_TERRAIN || stage > STAGE_COMPLETE,
                    "Unsupported terrain generation stage.");
  _generation_stage = stage;
  if (base_geometry().empty()) {
    init();
  } else {
    auto snapshot_update = _snapshot_availability.begin_update();
    if (!execute_terrain()) {
      return;
    }
    snapshot_update.complete(_generation_stage);
    emit_signal("biome_preview_changed");
  }
}

void RidgeHexGrid::set_generation_stage(int stage) {
  if (_generation_stage != stage) {
    generate_terrain(stage);
  }
}

int RidgeHexGrid::get_generation_stage() const { return _generation_stage; }

void RidgeHexGrid::clear_hydrology() {
  _relief_river_vertices.reset();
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

void RidgeHexGrid::init() {
  auto snapshot_update = _snapshot_availability.begin_update();
  _authored_biomes.reset();
  const TerrainPhaseLogger log(_terrain_log_level);
  log.run("grid layout", [this] { init_col_row_layout(); });
  if (_col_row_layout.empty()) {
    _relief_changed_tiles.clear();
    _tiles_layout.clear();
    _cube_coord_to_tile_mesh.clear();
    clean_children(*this);
    if (!calculate_geometry()) {
      return;
    }
    snapshot_update.complete(STAGE_BASE_TERRAIN);
    emit_signal("biome_preview_changed");
    return;
  }

  log.run("tile offsets", [this] { calculate_offsets(); });
  log.run("tile creation", [this] { make_tiles(); });

  if (!calculate_geometry()) {
    return;
  }
  snapshot_update.complete(_generation_stage);
  emit_signal("biome_preview_changed");
}

void RidgeHexGrid::calculate_base_geometry() {
  _relief_changed_tiles.clear();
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

bool RidgeHexGrid::calculate_geometry() {
  _executor.invalidate(TerrainPassId::BaseTerrain);
  return execute_terrain();
}

void RidgeHexGrid::bind_terrain_passes() {
  _executor.bind(TerrainExecutionId::GenerateBaseTerrain,
                 [this](const TerrainPass&, const TerrainState&, TerrainState& outputs, const TerrainSettings&) {
    const TerrainPhaseLogger log(_terrain_log_level);
    bool captured = false;
    log.run("base terrain", [this, &outputs, &captured] {
      clear_hydrology();
      if (!_col_row_layout.empty()) {
        calculate_base_geometry();
      }
      captured = capture_base_terrain(outputs);
    });
    return captured;
  });
  _executor.bind(TerrainExecutionId::ClassifyInitialWater,
                 [this](const TerrainPass&, const TerrainState& inputs, TerrainState& outputs, const TerrainSettings&) {
    const TerrainPhaseLogger log(_terrain_log_level);
    log.run("initial water bodies", [&inputs, &outputs] {
      outputs.initial_water_classification = classify_water_features(*inputs.base_hydrology, *inputs.topology);
    });
    return true;
  });
  _executor.bind(TerrainExecutionId::CalculateTemperature,
                 [this](const TerrainPass&, const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings) {
    const TerrainPhaseLogger log(_terrain_log_level);
    log.run("temperature", [&] {
      const ClimateSampler sampler(settings.climate_sampling);
      outputs.temperature = calculate_grid_temperature(*inputs.base_geometry, settings, [&](const geometry::Point& point) {
        return sampler.sample_grid(native_point(point));
      });
    });
    return true;
  });
  _executor.bind(TerrainExecutionId::CalculateAtmosphere,
                 [this](const TerrainPass&, const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings) {
    const TerrainPhaseLogger log(_terrain_log_level);
    log.run("atmospheric moisture and precipitation", [&] {
      const ClimateSampler sampler(settings.climate_sampling);
      auto fields = calculate_grid_atmosphere(*inputs.base_geometry, *inputs.initial_water_classification,
                                              *inputs.temperature, settings, [&](const geometry::Point& point) {
        return sampler.sample_grid(native_point(point));
      });
      outputs.atmospheric_moisture = std::move(fields.moisture);
      outputs.precipitation = std::move(fields.precipitation);
    });
    return true;
  });
  _executor.bind(TerrainExecutionId::CalculateDrainageAndRunoff,
                 [this](const TerrainPass&, const TerrainState& inputs, TerrainState& outputs, const TerrainSettings&) {
    const TerrainPhaseLogger log(_terrain_log_level);
    log.run("drainage and runoff", [&] { calculate_grid_drainage(inputs, outputs); });
    return true;
  });
  _executor.bind(TerrainExecutionId::CalculateBasins,
                 [this](const TerrainPass&, const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings) {
    const TerrainPhaseLogger log(_terrain_log_level);
    log.run("lakes and basins", [&] {
      calculate_grid_basins(inputs, outputs, settings);
    });
    return true;
  });
  _executor.bind(TerrainExecutionId::SelectRiverChannels,
                 [this](const TerrainPass&, const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings) {
    const TerrainPhaseLogger log(_terrain_log_level);
    log.run("river channel selection", [&] { select_grid_channels(inputs, outputs, settings); });
    return true;
  });
  _executor.bind(TerrainExecutionId::CalculateLocalMoisture,
                 [this](const TerrainPass&, const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings) {
    const TerrainPhaseLogger log(_terrain_log_level);
    log.run("local moisture", [&] {
      outputs.local_moisture = calculate_grid_local_moisture(*inputs.base_geometry, *inputs.atmospheric_moisture,
          *inputs.river_proximity, *inputs.shore_proximity, inputs.authored_rivers, settings);
    });
    return true;
  });
  _executor.bind(TerrainExecutionId::ClassifyLandCover,
                 [this](const TerrainPass&, const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings) {
    const TerrainPhaseLogger log(_terrain_log_level);
    log.run("land cover", [&] {
      auto fields = classify_grid_land_cover(*inputs.base_biomes, *inputs.base_hydrology,
          *inputs.temperature, *inputs.local_moisture, *inputs.wet_tiles, settings);
      _climate_overlay.clear();
      for (const int id : terrain_tile_ids()) {
        TileClimate climate;
        climate.land_cover = fields.cover.at(id);
        if (climate.land_cover != LandCover::NONE) {
          climate.sample = ClimateSample{inputs.local_moisture->at(id), inputs.temperature->at(id)};
        }
        _climate_overlay.append(climate);
      }
      outputs.land_cover = std::move(fields.cover);
      outputs.snow_potential = std::move(fields.snow);
    });
    return true;
  });
  _executor.bind(TerrainExecutionId::CalculateClimateRelief,
                 [this](const TerrainPass&, const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings) {
    const TerrainPhaseLogger log(_terrain_log_level);
    log.run("climate relief", [&] { run_climate_relief(inputs, settings); });
    return capture_final_geometry(outputs);
  });
  _executor.bind(TerrainExecutionId::PrepareRenderingAndVegetation,
                 [this](const TerrainPass&, const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings) {
    const TerrainPhaseLogger log(_terrain_log_level);
    bool success = false;
    log.run("rendering and vegetation", [&] { success = prepare_render_geometry(inputs, outputs, settings); });
    return success;
  });
}

void RidgeHexGrid::clear_after_stage(int stage) {
  const bool climate_enabled = _climate_overlay.settings().is_valid();
  if (!climate_enabled || stage < STAGE_LAND_COVER) {
    _climate_overlay.clear();
  }
  if (stage < STAGE_CLIMATE_RELIEF) {
    if (restore_climate_relief()) {
      calculate_normals();
    }
    _relief_river_vertices.reset();
  }
}

bool RidgeHexGrid::execute_terrain(bool notify) {
  const int stage = _col_row_layout.empty() ? int(STAGE_BASE_TERRAIN) : _generation_stage;
  _executor.set_authored_inputs(_authored_biomes, _authored_rivers);
  clear_after_stage(stage);
  const TerrainPhaseLogger log(_terrain_log_level);
  bool success = false;
  log.run("hydrology", [this, stage, &success] {
    success = _executor.execute(stage, resolved_terrain_settings(), resolved_adapter_settings());
  });
  if (_terrain_log_level != LOG_OFF) {
    for (const auto& entry : _executor.trace()) {
      const auto pass = std::ranges::find(profile_ridge_grid_passes, entry.id, &TerrainPass::id);
      if (entry.status == TerrainPassStatus::Skipped) {
        print("[Sota terrain] Skipped ", String(pass->name.data()));
      }
    }
  }
  if (!success) {
    apply_render_geometry({});
    emit_signal("render_geometry_changed");
    sync_hydrology_views();
    printerr("Terrain pass execution failed. Inspect get_terrain_execution_trace().");
    return false;
  }
  if (stage < STAGE_COMPLETE || std::ranges::any_of(_executor.trace(), [](const auto& entry) {
        return entry.id == TerrainPassId::RenderingAndVegetation && entry.status == TerrainPassStatus::Executed;
      })) {
    apply_render_geometry(_executor.state());
    emit_signal("render_geometry_changed");
  }
  sync_hydrology_views();
  log_hydrology_summary();
  if (notify) {
    emit_signal("climate_overlay_changed");
  }
  return true;
}

Array RidgeHexGrid::get_terrain_execution_trace() const {
  return make_terrain_execution_trace(_executor, TerrainExecutionProfileId::RidgeGrid);
}

void RidgeHexGrid::log_hydrology_summary() const {
  if (_terrain_log_level == LOG_VERBOSE) {
    std::uint64_t lakes = 0;
    std::uint64_t oceans = 0;
    for (const auto& body : generated_water().bodies) {
      if (body.type == WaterBodyType::Ocean) {
        ++oceans;
      } else {
        ++lakes;
      }
    }

    std::uint64_t sinks = 0;
    std::uint64_t river_segments = 0;
    for (const auto& [id, flow] : preview_routing()) {
      sinks += !flow.downstream.has_value();
      river_segments += flow.river;
    }
    print("[Sota terrain] Hydrology summary: ", static_cast<std::uint64_t>(generated_water().shorelines.size()),
          " shoreline edges, ", lakes, " lakes, ", oceans, " oceans, ", sinks, " sinks, ", river_segments,
          " river segments");
  }
}

void RidgeHexGrid::_bind_methods() {
  ClassDB::bind_method(D_METHOD("generate_terrain", "stage"), &RidgeHexGrid::generate_terrain);
  ClassDB::bind_method(D_METHOD("set_generation_stage", "stage"), &RidgeHexGrid::set_generation_stage);
  ClassDB::bind_method(D_METHOD("get_generation_stage"), &RidgeHexGrid::get_generation_stage);
  ADD_PROPERTY(PropertyInfo(Variant::INT, "generation_stage", PROPERTY_HINT_ENUM,
                            "Base terrain:1,Initial water bodies:2,Temperature:3,Atmosphere:4,Drainage and runoff:5,Basins:6,Channels:7,Local moisture:8,Land cover:9,Climate relief:10,Complete terrain:11"),
               "set_generation_stage", "get_generation_stage");
  ClassDB::bind_method(D_METHOD("set_marsh_runoff_threshold", "value"), &RidgeHexGrid::set_marsh_runoff_threshold);
  ClassDB::bind_method(D_METHOD("get_marsh_runoff_threshold"), &RidgeHexGrid::get_marsh_runoff_threshold);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "marsh_runoff_threshold", PROPERTY_HINT_RANGE, "0,100,0.05,or_greater"),
               "set_marsh_runoff_threshold", "get_marsh_runoff_threshold");
  ClassDB::bind_method(D_METHOD("set_lake_runoff_threshold", "value"), &RidgeHexGrid::set_lake_runoff_threshold);
  ClassDB::bind_method(D_METHOD("get_lake_runoff_threshold"), &RidgeHexGrid::get_lake_runoff_threshold);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "lake_runoff_threshold", PROPERTY_HINT_RANGE, "0,100,0.05,or_greater"),
               "set_lake_runoff_threshold", "get_lake_runoff_threshold");
  ClassDB::bind_method(D_METHOD("set_channel_runoff_threshold", "value"), &RidgeHexGrid::set_channel_runoff_threshold);
  ClassDB::bind_method(D_METHOD("get_channel_runoff_threshold"), &RidgeHexGrid::get_channel_runoff_threshold);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "channel_runoff_threshold", PROPERTY_HINT_RANGE, "0,100,0.05,or_greater"),
               "set_channel_runoff_threshold", "get_channel_runoff_threshold");
  ClassDB::bind_method(D_METHOD("get_native_basin_fields"), &RidgeHexGrid::get_native_basin_fields);
  ClassDB::bind_method(D_METHOD("get_native_river_fields"), &RidgeHexGrid::get_native_river_fields);
  ClassDB::bind_method(D_METHOD("get_native_local_moisture_fields"), &RidgeHexGrid::get_native_local_moisture_fields);
  ClassDB::bind_method(D_METHOD("get_native_land_cover_fields"), &RidgeHexGrid::get_native_land_cover_fields);
  ClassDB::bind_method(D_METHOD("get_native_relief_fields"), &RidgeHexGrid::get_native_relief_fields);
  BIND_CONSTANT(STAGE_BASE_TERRAIN);
  BIND_CONSTANT(STAGE_INITIAL_WATER_BODIES);
  BIND_CONSTANT(STAGE_TEMPERATURE);
  BIND_CONSTANT(STAGE_ATMOSPHERE);
  BIND_CONSTANT(STAGE_DRAINAGE_AND_RUNOFF);
  BIND_CONSTANT(STAGE_BASINS);
  BIND_CONSTANT(STAGE_CHANNELS);
  BIND_CONSTANT(STAGE_LOCAL_MOISTURE);
  BIND_CONSTANT(STAGE_LAND_COVER);
  BIND_CONSTANT(STAGE_CLIMATE_RELIEF);
  BIND_CONSTANT(STAGE_COMPLETE);
  ClassDB::bind_method(D_METHOD("select_channels_for_basins", "fields", "threshold", "target_length"), &RidgeHexGrid::select_channels_for_basins);
  ClassDB::bind_method(D_METHOD("get_drainage_fields"), &RidgeHexGrid::get_drainage_fields);
  ClassDB::bind_method(D_METHOD("accumulate_runoff", "drainage", "local_runoff"), &RidgeHexGrid::accumulate_runoff);
  ClassDB::bind_method(D_METHOD("calculate_climate_relief", "fields", "dune_height", "tundra_height", "direction"), &RidgeHexGrid::calculate_climate_relief);
  ClassDB::bind_method(D_METHOD("calculate_local_moisture", "fields"), &RidgeHexGrid::calculate_local_moisture);
  ClassDB::bind_method(D_METHOD("calculate_land_cover", "fields"), &RidgeHexGrid::calculate_land_cover);
  ClassDB::bind_method(D_METHOD("classify_land_cover", "temperature", "moisture", "settings"), &RidgeHexGrid::classify_land_cover);
  ClassDB::bind_method(D_METHOD("get_temperature_field"), &RidgeHexGrid::get_temperature_field);
  ClassDB::bind_method(D_METHOD("get_atmospheric_fields"), &RidgeHexGrid::get_atmospheric_fields);
  ClassDB::bind_method(D_METHOD("get_terrain_snapshot_summary"), &RidgeHexGrid::get_terrain_snapshot_summary);
  ClassDB::bind_method(D_METHOD("get_terrain_execution_trace"), &RidgeHexGrid::get_terrain_execution_trace);
  ClassDB::bind_method(D_METHOD("get_biome_preview_tiles", "base_biomes_only"), &RidgeHexGrid::get_biome_preview_tiles, DEFVAL(false));
  ClassDB::bind_method(D_METHOD("get_render_geometry"), &RidgeHexGrid::get_render_geometry);
  ADD_SIGNAL(MethodInfo("render_geometry_changed"));
  ClassDB::bind_method(D_METHOD("get_water_feature_preview"), &RidgeHexGrid::get_water_feature_preview);
  ClassDB::bind_method(D_METHOD("get_shoreline_paths"), &RidgeHexGrid::get_shoreline_paths);
  ClassDB::bind_method(D_METHOD("get_drainage_preview"), &RidgeHexGrid::get_drainage_preview);
  ClassDB::bind_method(D_METHOD("preview_terminal_basins", "runoff", "marsh_threshold", "lake_threshold"),
                       &RidgeHexGrid::preview_terminal_basins);
  ClassDB::bind_method(D_METHOD("preview_river_channels", "downstream", "runoff", "water_tiles", "runoff_threshold",
                               "target_length"), &RidgeHexGrid::preview_river_channels);
  ClassDB::bind_method(D_METHOD("preview_river_ribbons", "links", "runoff", "water_tiles", "final_vertices"),
                       &RidgeHexGrid::preview_river_ribbons, DEFVAL(Array()));
  ClassDB::bind_method(D_METHOD("set_render_rivers", "enabled"), &RidgeHexGrid::set_render_rivers);
  ClassDB::bind_method(D_METHOD("get_render_rivers"), &RidgeHexGrid::get_render_rivers);
  ClassDB::bind_method(D_METHOD("set_shore_banks_enabled", "enabled"), &RidgeHexGrid::set_shore_banks_enabled);
  ClassDB::bind_method(D_METHOD("get_shore_banks_enabled"), &RidgeHexGrid::get_shore_banks_enabled);
  ADD_PROPERTY(PropertyInfo(Variant::BOOL, "shore_banks_enabled"), "set_shore_banks_enabled", "get_shore_banks_enabled");
  ClassDB::bind_method(D_METHOD("set_climate_surface_enabled", "enabled"), &RidgeHexGrid::set_climate_surface_enabled);
  ClassDB::bind_method(D_METHOD("get_climate_surface_enabled"), &RidgeHexGrid::get_climate_surface_enabled);
  ADD_PROPERTY(PropertyInfo(Variant::BOOL, "climate_surface_enabled"), "set_climate_surface_enabled", "get_climate_surface_enabled");
  ClassDB::bind_method(D_METHOD("set_vegetation_enabled", "enabled"), &RidgeHexGrid::set_vegetation_enabled);
  ClassDB::bind_method(D_METHOD("get_vegetation_enabled"), &RidgeHexGrid::get_vegetation_enabled);
  ADD_PROPERTY(PropertyInfo(Variant::BOOL, "vegetation_enabled"), "set_vegetation_enabled", "get_vegetation_enabled");
  ClassDB::bind_method(D_METHOD("set_vegetation_density", "density"), &RidgeHexGrid::set_vegetation_density);
  ClassDB::bind_method(D_METHOD("get_vegetation_density"), &RidgeHexGrid::get_vegetation_density);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "vegetation_density", PROPERTY_HINT_RANGE, "0,3,0.1"),
               "set_vegetation_density", "get_vegetation_density");
  ClassDB::bind_method(D_METHOD("set_surface_blend_width", "width"), &RidgeHexGrid::set_surface_blend_width);
  ClassDB::bind_method(D_METHOD("get_surface_blend_width"), &RidgeHexGrid::get_surface_blend_width);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "surface_blend_width", PROPERTY_HINT_RANGE, "0,1,0.01,or_greater"),
               "set_surface_blend_width", "get_surface_blend_width");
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
  ClassDB::bind_method(D_METHOD("_refresh_climate_overlay"), &RidgeHexGrid::climate_settings_changed);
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
  if (_smooth_normals != p_smooth_normals) {
    _smooth_normals = p_smooth_normals;
    calculate_normals();
    regenerate_terrain(false);
  }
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

TerrainState RidgeHexGrid::get_terrain_state_snapshot() const {
  if (_snapshot_availability.available_through(STAGE_BASE_TERRAIN) && !_executor.running()) {
    return _executor.state();
  }
  return {};
}

Array RidgeHexGrid::get_biome_preview_tiles(bool base_biomes_only) const {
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
      const auto hydrology = generated_hydrology().find(tile->mesh()->get_id());
      const auto biome = !base_biomes_only && _generation_stage == STAGE_COMPLETE && hydrology != generated_hydrology().end() &&
                         hydrology->second.water ? Biome::WATER : biome_tile->biome();
      entry.push_back(static_cast<int>(biome));
      entry.push_back(points);
      tiles.push_back(entry);
    }
  }
  return tiles;
}

void RidgeHexGrid::set_climate_settings(const Ref<ClimateSettings>& settings) {
  if (_climate_overlay.set_settings(settings, Callable(this, "_refresh_climate_overlay"))) {
    climate_settings_changed();
  }
}

Ref<ClimateSettings> RidgeHexGrid::get_climate_settings() const {
  return _climate_overlay.settings();
}

Array RidgeHexGrid::get_climate_overlay() const {
  return _climate_overlay.tiles();
}

FloatArray RidgeHexGrid::get_temperature_field() const {
  return packed_scalar_field(_executor.state().temperature, terrain_tile_ids());
}

Dictionary RidgeHexGrid::get_atmospheric_fields() const {
  const auto ids = terrain_tile_ids();
  const auto& state = _executor.state();
  Dictionary fields;
  fields["moisture"] = packed_scalar_field(state.atmospheric_moisture, ids);
  fields["precipitation"] = packed_scalar_field(state.precipitation, ids);
  return fields;
}

Dictionary RidgeHexGrid::get_native_local_moisture_fields() const {
  const auto& state = _executor.state();
  if (!state.local_moisture) {
    return {};
  }
  auto fields = get_native_river_fields();
  fields["local_moisture"] = packed_scalar_field(state.local_moisture, terrain_tile_ids());
  return fields;
}

Dictionary RidgeHexGrid::get_native_land_cover_fields() const {
  const auto& state = _executor.state();
  if (!state.land_cover) {
    return {};
  }
  auto fields = get_native_local_moisture_fields();
  const auto ids = terrain_tile_ids();
  fields["land_cover"] = packed_land_cover(*state.land_cover, ids);
  fields["snow"] = packed_snow(*state.snow_potential, ids);
  return fields;
}

Dictionary RidgeHexGrid::get_native_relief_fields() const {
  const auto& state = _executor.state();
  if (!state.final_geometry || !_relief_river_vertices) {
    return {};
  }
  auto fields = get_native_land_cover_fields();
  Array vertices;
  IntArray changed;
  const auto ids = terrain_tile_ids();
  for (std::size_t index = 0; index < ids.size(); ++index) {
    vertices.push_back(packed_triangles(state.final_geometry->at(ids[index])));
    if (_relief_changed_tiles.contains(ids[index])) {
      changed.push_back(static_cast<int>(index));
    }
  }
  fields["final_vertices"] = vertices;
  fields["relief_tiles"] = changed;
  fields["river_vertices"] = *_relief_river_vertices;
  return fields;
}

Dictionary RidgeHexGrid::calculate_local_moisture(Dictionary fields) const {
  const auto& state = _executor.state();
  if (fields.is_empty() || _climate_overlay.settings().is_null()) {
    return {};
  }
  const auto ids = terrain_tile_ids();
  const FloatArray shore = fields["shore_proximity"];
  const FloatArray river = fields["river_proximity"];
  if (!state.atmospheric_moisture && shore.is_empty() && river.is_empty()) {
    fields["local_moisture"] = FloatArray{};
    return fields;
  }
  const auto shores = snapshot_scalar_field(ids, shore);
  const auto rivers = snapshot_scalar_field(ids, river);
  ERR_FAIL_COND_V(!shores || !rivers || !state.atmospheric_moisture, Dictionary{});
  const std::optional<TileMoistureField> local = calculate_grid_local_moisture(base_geometry(),
      *state.atmospheric_moisture, *rivers, *shores, state.authored_rivers, resolved_terrain_settings());
  fields["local_moisture"] = packed_scalar_field(local, ids);
  return fields;
}

int RidgeHexGrid::classify_land_cover(float temperature, float moisture, const Ref<ClimateSettings>& settings) const {
  if (settings.is_null()) {
    return static_cast<int>(LandCover::NONE);
  }
  return static_cast<int>(classify_climate(Biome::PLAIN, {moisture, temperature}, settings->thresholds())
                              .value_or(TileClimate{}).land_cover);
}

Dictionary RidgeHexGrid::calculate_land_cover(Dictionary fields) const {
  const auto& state = _executor.state();
  if (fields.is_empty() || _climate_overlay.settings().is_null()) {
    return {};
  }
  const auto ids = terrain_tile_ids();
  const FloatArray moisture = fields["local_moisture"];
  const IntArray wet_tiles = fields["wet_tiles"];
  const auto local = snapshot_scalar_field(ids, moisture);
  ERR_FAIL_COND_V(!local || (!state.temperature && !ids.empty()), Dictionary{});
  static const TileTemperatureField empty;
  TileIdSet wet;
  for (const int index : wet_tiles) {
    if (const auto id = snapshot_tile_id_at(ids, index)) {
      wet.insert(*id);
    }
  }
  const auto classified = classify_grid_land_cover(base_biomes(), base_hydrology(),
      state.temperature ? *state.temperature : empty, *local, wet, resolved_terrain_settings());
  fields["land_cover"] = packed_land_cover(classified.cover, ids);
  fields["snow"] = packed_snow(classified.snow, ids);
  return fields;
}

Dictionary RidgeHexGrid::calculate_climate_relief(Dictionary fields, float dune_height, float tundra_height,
                                                   float direction) const {
  if (fields.is_empty()) {
    return {};
  }
  const Dictionary features = fields["water_features"];
  const Dictionary drainage = fields["drainage"];
  IntArray links = features["rivers"];
  links = links.duplicate();
  const IntArray downstream = drainage["downstream"];
  const IntArray wet = fields["wet_tiles"];
  const IntArray cover_values = fields["land_cover"];
  const auto ids = terrain_tile_ids();
  const auto covers = snapshot_land_cover_field(ids, cover_values);
  ERR_FAIL_COND_V(!covers || _diameter <= 0.0f, Dictionary{});
  std::unordered_set<int> selected;
  for (int index = 0; index < links.size(); index += 2) {
    selected.insert(links[index]);
  }
  const Array basins = features["basins"];
  for (const auto& entry : basins) {
    const Dictionary basin = entry;
    const IntArray path = basin["overflow"];
    for (int index = 1; index < path.size(); ++index) {
      const int source = path[index - 1];
      if (!selected.contains(source) && downstream[source] == path[index]) {
        links.push_back(source);
        links.push_back(path[index]);
        selected.insert(source);
      }
    }
  }
  const FloatArray runoff = drainage["runoff"];
  auto settings = resolved_terrain_settings();
  settings.dune_height = dune_height;
  settings.tundra_height = tundra_height;
  settings.dune_direction_degrees = direction;
  auto preview = calculate_relief_preview(links, runoff, wet, *covers, settings);
  fields["final_vertices"] = preview.vertices;
  fields["relief_tiles"] = preview.changed_tiles;
  fields["river_vertices"] = preview.river_vertices;
  return fields;
}

RidgeHexGrid::ReliefPreview RidgeHexGrid::calculate_relief_preview(const IntArray& links, const FloatArray& runoff,
    const IntArray& wet, const LandCoverField& covers, const TerrainSettings& settings) const {
  const auto ids = terrain_tile_ids();
  Array base_vertices_by_tile;
  for (const int id : ids) {
    base_vertices_by_tile.push_back(base_vertices(id));
  }
  RiverGeometryDiagnostics diagnostics;
  const auto base_ribbons = build_river_ribbons(links, runoff, wet, base_vertices_by_tile, &diagnostics);
  const RibbonFootprint footprint(base_ribbons, settings.tile_diameter * 0.25f);
  const float spacing = settings.tile_diameter / (2.0f * settings.divisions);
  const float clearance = spacing + settings.tile_diameter * 0.16f;
  Ref<FastNoiseLite> stone_noise;
  stone_noise.instantiate();
  stone_noise->set_frequency(2.2f);
  const float angle = settings.dune_direction_degrees * PI / 180.0f;
  const Vector2 wind(std::cos(angle), std::sin(angle));
  const Vector2 across(-wind.y, wind.x);
  Array final_vertices;
  IntArray changed_tiles;
  for (std::size_t index = 0; index < ids.size(); ++index) {
    const auto& base = base_geometry().at(ids[index]);
    const auto biome = base_biomes().at(ids[index]);
    const Vector3Array original = base_vertices_by_tile[index];
    auto vertices = original;
    const auto cover = covers.at(ids[index]);
    const bool dunes = cover == LandCover::DESERT || cover == LandCover::HOT_DESERT;
    const float height = dunes ? settings.dune_height : cover == LandCover::TUNDRA ? settings.tundra_height :
                         cover == LandCover::COLD_DESERT ? settings.tundra_height * 0.55f : 0.0f;
    if (height > 0.0f && (biome == Biome::PLAIN || biome == Biome::HILL)) {
      const Vector2 center(base.center.x, base.center.z);
      const float apothem = small_radius(settings.tile_diameter);
      for (int vertex_index = 0; vertex_index < vertices.size(); ++vertex_index) {
        auto vertex = Vector3(original[vertex_index]);
        if (vertex.y < 0.0f) {
          continue;
        }
        const Vector2 point(vertex.x, vertex.z);
        const auto offset = (point - center).abs();
        const float edge_distance = apothem - std::max(offset.x, offset.x * real_t(0.5) + offset.y * real_t(std::sqrt(3.0f) * 0.5f));
        if (edge_distance <= settings.tile_diameter * 0.00005f) {
          continue;
        }
        const float fade = std::min(smooth_fade(0.0f, settings.tile_diameter * 0.22f, edge_distance),
                                    smooth_fade(spacing, clearance, footprint.distance_to(point, clearance)));
        const auto position = point / settings.tile_diameter;
        float shape;
        if (dunes) {
          const auto wave = position.dot(wind) * 1.05f + std::sin(position.dot(across) * 3.2f) * 0.11f;
          const auto phase = wave - std::floor(wave);
          const auto slope = std::min(phase / 0.72f, (1.0f - phase) / 0.28f);
          shape = slope * slope * (3.0f - 2.0f * slope);
        } else {
          const float stone = std::clamp(0.45f + stone_noise->get_noise_2d(position.x, position.y), 0.0f, 1.0f);
          shape = stone * stone;
        }
        vertex.y += height * settings.tile_diameter * shape * fade;
        vertices.set(vertex_index, vertex);
      }
    }
    if (vertices != original) {
      changed_tiles.push_back(static_cast<int>(index));
    }
    final_vertices.push_back(vertices);
  }
  auto ribbons = base_ribbons;
  if (!changed_tiles.is_empty()) {
    diagnostics = {};
    ribbons = build_river_ribbons(links, runoff, wet, final_vertices, &diagnostics);
  }
  return {final_vertices, ribbons, changed_tiles, std::move(diagnostics)};
}

void RidgeHexGrid::set_latitude_moisture(bool enabled) {
  if (_latitude_moisture != enabled) {
    _latitude_moisture = enabled;
    regenerate_terrain();
  }
}

bool RidgeHexGrid::get_latitude_moisture() const { return _latitude_moisture; }

void RidgeHexGrid::set_moisture_gradient_irregularity(float irregularity) {
  irregularity = std::clamp(std::isfinite(irregularity) ? irregularity : 0.0f, 0.0f, 1.0f);
  if (_moisture_gradient_irregularity != irregularity) {
    _moisture_gradient_irregularity = irregularity;
    regenerate_terrain();
  }
}

float RidgeHexGrid::get_moisture_gradient_irregularity() const { return _moisture_gradient_irregularity; }

void RidgeHexGrid::set_restrict_tundra_neighbors(bool enabled) {
  if (_restrict_tundra_neighbors != enabled) {
    _restrict_tundra_neighbors = enabled;
    regenerate_terrain();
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
  regenerate_terrain();
}

void RidgeHexGrid::set_render_rivers(bool enabled) {
  if (_render_rivers != enabled) {
    _render_rivers = enabled;
    regenerate_terrain(false);
  }
}

bool RidgeHexGrid::get_render_rivers() const { return _render_rivers; }

void RidgeHexGrid::set_shore_banks_enabled(bool enabled) {
  if (_shore_banks_enabled != enabled) {
    _shore_banks_enabled = enabled;
    regenerate_terrain(false);
  }
}

bool RidgeHexGrid::get_shore_banks_enabled() const { return _shore_banks_enabled; }

void RidgeHexGrid::set_climate_surface_enabled(bool enabled) {
  if (_climate_surface_enabled != enabled) {
    _climate_surface_enabled = enabled;
    regenerate_terrain(false);
  }
}

bool RidgeHexGrid::get_climate_surface_enabled() const { return _climate_surface_enabled; }

void RidgeHexGrid::set_surface_blend_width(float width) {
  ERR_FAIL_COND_MSG(!std::isfinite(width), "Surface blend width must be finite.");
  width = std::max(width, 0.0f);
  if (_surface_blend_width != width) {
    _surface_blend_width = width;
    regenerate_terrain(false);
  }
}

float RidgeHexGrid::get_surface_blend_width() const { return _surface_blend_width; }

void RidgeHexGrid::set_vegetation_enabled(bool enabled) {
  if (_vegetation_enabled != enabled) {
    _vegetation_enabled = enabled;
    regenerate_terrain(false);
  }
}

bool RidgeHexGrid::get_vegetation_enabled() const { return _vegetation_enabled; }

void RidgeHexGrid::set_vegetation_density(float density) {
  ERR_FAIL_COND_MSG(!std::isfinite(density), "Vegetation density must be finite.");
  density = std::max(density, 0.0f);
  if (_vegetation_density != density) {
    _vegetation_density = density;
    regenerate_terrain(false);
  }
}

float RidgeHexGrid::get_vegetation_density() const { return _vegetation_density; }

void RidgeHexGrid::set_hex_edge_rivers(bool enabled) {
  if (_hex_edge_rivers != enabled) {
    _hex_edge_rivers = enabled;
    regenerate_terrain();
  }
}

bool RidgeHexGrid::get_hex_edge_rivers() const { return _hex_edge_rivers; }

void RidgeHexGrid::set_river_width_scale(float scale) {
  const float clamped = std::clamp(scale, 0.5f, 4.0f);
  if (std::abs(_river_width_scale - clamped) > 0.0001f) {
    _river_width_scale = clamped;
    regenerate_terrain();
  }
}

float RidgeHexGrid::get_river_width_scale() const { return _river_width_scale; }
void RidgeHexGrid::set_river_density(float density) {
  const float value = std::clamp(density, 0.25f, 4.0f);
  if (std::abs(_river_density - value) > 0.0001f) {
    _river_density = value;
    regenerate_terrain();
  }
}
float RidgeHexGrid::get_river_density() const { return _river_density; }
void RidgeHexGrid::set_river_length(float length) {
  const float value = std::clamp(length, 0.25f, 4.0f);
  if (std::abs(_river_length - value) > 0.0001f) {
    _river_length = value;
    regenerate_terrain();
  }
}
float RidgeHexGrid::get_river_length() const { return _river_length; }

void RidgeHexGrid::set_marsh_runoff_threshold(float value) {
  value = std::clamp(value, 0.0f, _lake_runoff_threshold);
  if (_marsh_runoff_threshold != value) {
    _marsh_runoff_threshold = value;
    regenerate_terrain();
  }
}

void RidgeHexGrid::set_lake_runoff_threshold(float value) {
  value = std::max(value, _marsh_runoff_threshold);
  if (_lake_runoff_threshold != value) {
    _lake_runoff_threshold = value;
    regenerate_terrain();
  }
}

void RidgeHexGrid::set_channel_runoff_threshold(float value) {
  value = std::max(value, 0.0f);
  if (_channel_runoff_threshold != value) {
    _channel_runoff_threshold = value;
    regenerate_terrain();
  }
}

bool RidgeHexGrid::prepare_render_geometry(const TerrainState& inputs, TerrainState& outputs,
                                          const TerrainSettings& settings) const {
  outputs.water_surface_geometry = prepare_basin_geometry(*inputs.terminal_basins, *inputs.water_levels,
                                                         *inputs.base_geometry);
  if (!outputs.water_surface_geometry) {
    return false;
  }
  outputs.river_surface_geometry.emplace();
  auto& diagnostics = outputs.river_geometry_diagnostics.emplace();
  if (settings.render_rivers && !inputs.selected_channels->empty()) {
    std::map<int, const SotaMesh*> tiles;
    std::map<int, Vector3Array> geometry;
    std::unordered_set<int> submerged_tiles;
    for (const auto& row : _tiles_layout) {
      for (const auto* tile : row) {
        const auto mesh = tile->mesh();
        const int id = mesh->get_id();
        tiles.emplace(id, mesh->inner_mesh());
        geometry.emplace(id, packed_triangles(inputs.final_geometry->at(id)));
        if (inputs.final_hydrology->at(id).water) {
          submerged_tiles.insert(id);
        }
      }
    }
    const auto make_network = settings.hex_edge_rivers ? make_hex_edge_river_network : make_river_network;
    auto render_routing = *inputs.selected_channels;
    for (auto& [id, flow] : render_routing) {
      if (uses_precipitation_runoff(inputs)) {
        flow.runoff = static_cast<std::size_t>(std::clamp(std::round(static_cast<double>(inputs.accumulated_runoff->at(id)) * 8.0), 1.0, 1000000.0));
      }
    }
    Vector3Array vertices;
    if (_relief_river_vertices && !settings.continuous_dunes) {
      vertices = *_relief_river_vertices;
      diagnostics = _relief_river_diagnostics;
    } else {
      vertices = make_network(render_routing, tiles, settings.tile_diameter, submerged_tiles,
                              settings.river_width_scale, geometry, &diagnostics);
    }
    outputs.river_surface_geometry = snapshot_triangles(vertices);
    if (_terrain_log_level == LOG_VERBOSE) {
      print("[Sota terrain] ", settings.hex_edge_rivers ? "Hex-edge" : "Tile-crossing",
            " river mesh triangles: ", vertices.size() / 3);
    }
  }
  if (!outputs.river_surface_geometry) {
    return false;
  }
  if (settings.shore_banks_enabled &&
      !prepare_shore_geometry(inputs, *outputs.river_surface_geometry, settings.tile_diameter,
                              *outputs.water_surface_geometry)) {
    return false;
  }
  if (settings.climate_surface_enabled) {
    outputs.terrain_surface_attributes = calculate_grid_surface_attributes(inputs, settings, terrain_tile_ids());
  }
  if (settings.vegetation_enabled) {
    outputs.vegetation_instances = calculate_grid_vegetation(inputs, settings, *outputs.water_surface_geometry,
                                                            *outputs.river_surface_geometry, terrain_tile_ids());
  }
  return true;
}

Dictionary RidgeHexGrid::get_render_geometry() const {
  const auto& state = _executor.state();
  if (_executor.running() || !state.final_geometry || !state.water_surface_geometry ||
      !state.river_surface_geometry) {
    return {};
  }
  const auto& surfaces = *state.water_surface_geometry;
  IntArray ids;
  IntArray water_ids;
  IntArray relief_ids;
  Dictionary final_vertices;
  Dictionary shore_banks;
  Vector3Array water;
  Vector3Array marshes;
  for (const int id : terrain_tile_ids()) {
    ids.push_back(id);
    final_vertices[id] = packed_triangles(state.final_geometry->at(id));
    if (_relief_changed_tiles.contains(id)) {
      relief_ids.push_back(id);
    }
    if (const auto found = surfaces.water.find(id); found != surfaces.water.end()) {
      water_ids.push_back(id);
      water.append_array(packed_triangles(found->second));
    }
    if (const auto found = surfaces.shore_banks.find(id); found != surfaces.shore_banks.end()) {
      shore_banks[id] = packed_triangles(found->second);
    }
  }
  for (const auto& basin : *state.terminal_basins) {
    if (basin.type == TerminalBasinType::Marsh) {
      for (const int id : basin.tiles) {
        if (const auto found = surfaces.marshes.find(id); found != surfaces.marshes.end()) {
          marshes.append_array(packed_triangles(found->second));
        }
      }
    }
  }
  Dictionary geometry;
  geometry["tile_ids"] = ids;
  geometry["water_tile_ids"] = water_ids;
  geometry["relief_tile_ids"] = relief_ids;
  geometry["final_vertices"] = final_vertices;
  geometry["shore_banks_by_id"] = shore_banks;
  geometry["water_vertices"] = water;
  geometry["marsh_vertices"] = marshes;
  geometry["river_vertices"] = packed_triangles(*state.river_surface_geometry);
  geometry["river_mouth_vertices"] = packed_triangles(surfaces.river_mouths);
  if (state.terrain_surface_attributes) {
    Dictionary attributes;
    for (const auto& [id, surface] : *state.terrain_surface_attributes) {
      Dictionary entry;
      IntArray neighbours;
      for (const auto& neighbour : surface.blend_neighbours) {
        neighbours.push_back(neighbour.value_or(-1));
      }
      entry["surface_cover"] = static_cast<int>(surface.surface_cover);
      entry["blend_neighbours"] = neighbours;
      entry["blend_inner_radius"] = surface.blend_inner_radius;
      entry["blend_outer_radius"] = surface.blend_outer_radius;
      entry["snow_coverage"] = surface.snow_coverage;
      if (surface.mountain_snowline) {
        entry["mountain_snowline"] = Vector2((*surface.mountain_snowline)[0], (*surface.mountain_snowline)[1]);
      }
      attributes[id] = entry;
    }
    geometry["surface_attributes_by_id"] = attributes;
  }
  if (state.vegetation_instances) {
    Array instances;
    for (const auto& plant : *state.vegetation_instances) {
      Dictionary entry;
      entry["tile_id"] = plant.tile_id;
      entry["asset_id"] = String(plant.asset_id.c_str());
      entry["position"] = native_point(plant.position);
      entry["rotation"] = native_point(plant.rotation_radians);
      entry["scale"] = native_point(plant.scale);
      instances.push_back(entry);
    }
    geometry["vegetation_instances"] = instances;
  }
  return geometry;
}

void RidgeHexGrid::apply_render_geometry(const TerrainState& state) {
  const bool complete = state.water_surface_geometry.has_value();
  for (const auto& row : _tiles_layout) {
    for (auto* tile : row) {
      const auto id = tile->mesh()->get_id();
      tile->set_visible(!complete || !state.final_hydrology->contains(id) || !state.final_hydrology->at(id).water);
    }
  }
  const auto texture = _texture.find(Biome::WATER);
  const auto water_texture = texture == _texture.end() ? Ref<Texture>{} : texture->second;
  update_river_mesh(*this, _river_network,
                    state.river_surface_geometry ? packed_triangles(*state.river_surface_geometry) : Vector3Array{},
                    {}, water_texture);
  if (!complete || (state.final_water_classification->bodies.empty() && state.terminal_basins->empty())) {
    if (_water_surface) {
      _water_surface->set_mesh({});
    }
    return;
  }
  const auto& surfaces = *state.water_surface_geometry;
  Vector3Array water;
  Vector3Array marshes;
  for (const int id : terrain_tile_ids()) {
    if (const auto found = surfaces.water.find(id); found != surfaces.water.end()) {
      water.append_array(packed_triangles(found->second));
    }
  }
  for (const auto& basin : *state.terminal_basins) {
    if (basin.type == TerminalBasinType::Marsh) {
      for (const int id : basin.tiles) {
        if (const auto found = surfaces.marshes.find(id); found != surfaces.marshes.end()) {
          marshes.append_array(packed_triangles(found->second));
        }
      }
    }
  }
  if (!_water_surface) {
    _water_surface = memnew(RiverMesh);
    _water_surface->set_name("WaterSurface");
    add_child(_water_surface, false, Node::INTERNAL_MODE_BACK);
  }
  _water_surface->set_network({}, water, marshes, water_texture, false);
}

std::vector<int> RidgeHexGrid::terrain_tile_ids() const {
  std::vector<int> ids;
  ids.reserve(base_hydrology().size());
  if (!_col_row_layout.empty()) {
    for (const auto& row : _tiles_layout) {
      for (const auto* tile : row) {
        ids.push_back(tile->mesh()->get_id());
      }
    }
  }
  return ids;
}

const HydrologyTerrain& RidgeHexGrid::generated_hydrology() const {
  const auto& state = _executor.state();
  static const HydrologyTerrain empty;
  return state.final_hydrology ? *state.final_hydrology : state.initial_water_classification ? base_hydrology() : empty;
}

const WaterFeatures& RidgeHexGrid::generated_water() const {
  const auto& state = _executor.state();
  return state.final_water_classification ? *state.final_water_classification : initial_water();
}

RiverRouting RidgeHexGrid::preview_routing() const {
  const auto& state = _executor.state();
  if (state.selected_channels) {
    return *state.selected_channels;
  }
  if (state.basin_routing) {
    auto routing = *state.basin_routing;
    for (auto& [id, flow] : routing) {
      flow.river = false;
    }
    return routing;
  }
  return state.initial_routing.value_or(RiverRouting{});
}

const HydrologyTerrain& RidgeHexGrid::hydrology_terrain() const {
  if (!_hydrology_view) {
    _hydrology_view.emplace(generated_hydrology());
  }
  return *_hydrology_view;
}

const WaterFeatures& RidgeHexGrid::water_features() const {
  if (!_water_view) {
    _water_view.emplace(generated_water());
  }
  return *_water_view;
}

const RiverRouting& RidgeHexGrid::river_routing() const {
  if (!_routing_view) {
    _routing_view.emplace(preview_routing());
  }
  return *_routing_view;
}

void RidgeHexGrid::sync_hydrology_views() {
  if (_hydrology_view) {
    *_hydrology_view = generated_hydrology();
  }
  if (_water_view) {
    *_water_view = generated_water();
  }
  if (_routing_view) {
    *_routing_view = preview_routing();
  }
}

Dictionary RidgeHexGrid::get_water_feature_preview() const {
  const auto& state = _executor.state();
  static const std::vector<TerminalBasin> empty;
  return make_water_feature_preview(generated_water(), preview_routing(), terrain_tile_ids(),
                                    state.terminal_basins ? *state.terminal_basins : empty);
}

Array RidgeHexGrid::get_shoreline_paths() const {
  const Dictionary water = get_water_feature_preview();
  return SotaShoreline::trace(get_biome_preview_tiles(), water["shorelines"]);
}

Dictionary RidgeHexGrid::get_drainage_preview() const {
  const auto& state = _executor.state();
  static const RiverRouting empty;
  const auto& routing = state.basin_routing ? *state.basin_routing : state.initial_routing ? *state.initial_routing : empty;
  const auto ids = _generation_stage == STAGE_DRAINAGE_AND_RUNOFF || !routing.empty()
                       ? terrain_tile_ids() : std::vector<int>{};
  return make_drainage_preview(routing, ids);
}

Dictionary RidgeHexGrid::get_drainage_fields() const {
  const auto& state = _executor.state();
  static const RiverRouting empty;
  static const TileScalarField empty_field;
  const auto ids = state.initial_routing ? terrain_tile_ids() : std::vector<int>{};
  return drainage_field_preview(state.initial_routing ? *state.initial_routing : empty, ids,
      state.local_runoff ? *state.local_runoff : empty_field,
      state.initial_accumulated_runoff ? *state.initial_accumulated_runoff : empty_field);
}

Dictionary RidgeHexGrid::get_native_basin_fields() const {
  const auto& state = _executor.state();
  if (!state.basin_routing) {
    return {};
  }
  const auto ids = terrain_tile_ids();
  Dictionary result = basin_surface_fields(*state.terminal_basins, *state.water_levels, *state.base_geometry);
  auto routing = *state.basin_routing;
  for (auto& [id, flow] : routing) {
    flow.river = false;
  }
  result["water_features"] = make_water_feature_preview(*state.final_water_classification, routing, ids,
                                                         *state.terminal_basins, true);
  result["water_levels"] = water_level_preview(*state.water_levels, ids);
  result["drainage"] = drainage_field_preview(routing, ids, *state.local_runoff, *state.accumulated_runoff);
  return result;
}

Dictionary RidgeHexGrid::get_native_river_fields() const {
  const auto& state = _executor.state();
  if (!state.selected_channels) {
    return {};
  }
  const auto ids = terrain_tile_ids();
  Dictionary fields = get_native_basin_fields();
  fields["water_features"] = make_water_feature_preview(*state.final_water_classification, *state.selected_channels,
                                                         ids, *state.terminal_basins, true);
  fields["river_proximity"] = packed_scalar_field(state.river_proximity, ids);
  fields["shore_proximity"] = packed_scalar_field(state.shore_proximity, ids);
  IntArray wet;
  std::map<TileId, int> indices;
  for (std::size_t index = 0; index < ids.size(); ++index) {
    indices.emplace(ids[index], static_cast<int>(index));
  }
  for (const int id : wet_tile_order(*state.final_water_classification, *state.terminal_basins)) {
    wet.push_back(indices.at(id));
  }
  fields["wet_tiles"] = wet;
  return fields;
}

Dictionary RidgeHexGrid::accumulate_runoff(const Dictionary& drainage, const FloatArray& local_runoff) const {
  const IntArray downstream = drainage["downstream"];
  const IntArray counts = drainage["runoff"];
  ERR_FAIL_COND_V(downstream.size() != counts.size() || local_runoff.size() != counts.size(), Dictionary{});
  RiverRouting routing;
  std::map<int, float> local;
  for (int index = 0; index < counts.size(); ++index) {
    const int next = downstream[index];
    ERR_FAIL_COND_V(next < -1 || next >= counts.size() || counts[index] < 0 ||
                    !std::isfinite(local_runoff[index]) || local_runoff[index] < 0.0f, Dictionary{});
    local.emplace(index, local_runoff[index]);
    if (counts[index] > 0) {
      auto& flow = routing[index];
      flow.runoff = counts[index];
      if (next >= 0) {
        flow.downstream = next;
      }
    }
  }
  const auto weighted = accumulate_weighted_runoff(routing, local);
  FloatArray runoff;
  float peak = 0.0f;
  for (int index = 0; index < counts.size(); ++index) {
    const float value = weighted.at(index);
    runoff.push_back(value);
    peak = std::max(peak, value);
  }
  FloatArray normalized;
  for (const float value : runoff) {
    normalized.push_back(peak > 0.0f ? std::sqrt(value / peak) : 0.0f);
  }
  Dictionary fields;
  fields["downstream"] = downstream;
  fields["contributing_tiles"] = counts;
  fields["local_runoff"] = local_runoff;
  fields["runoff"] = runoff;
  fields["normalized_runoff"] = normalized;
  return fields;
}

Dictionary RidgeHexGrid::preview_terminal_basins(const FloatArray& runoff, float marsh_threshold,
                                                 float lake_threshold) const {
  ERR_FAIL_COND_V_MSG(_generation_stage < STAGE_DRAINAGE_AND_RUNOFF, Dictionary{},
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
  auto terrain = base_hydrology();
  auto routing = _executor.state().initial_routing.value_or(RiverRouting{});
  const auto basins = build_terminal_basins(terrain, routing, marsh_threshold, lake_threshold, weighted_runoff);
  for (auto& [id, flow] : routing) {
    flow.river = false;
  }
  const auto water_features = classify_water_features(terrain, TerrainTopology::Bounded);
  const auto levels = calculate_water_levels(base_hydrology(), water_features, basins);
  auto fields = basin_surface_fields(basins, levels, base_geometry());
  fields["water_features"] = make_water_feature_preview(water_features, routing, ids, basins, true);
  fields["water_levels"] = water_level_preview(levels, ids);
  fields["drainage"] = make_drainage_preview(routing, ids);
  return fields;
}

std::optional<WaterSurfaceGeometry> RidgeHexGrid::prepare_basin_geometry(
    const std::vector<TerminalBasin>& basins, const TileScalarField& water_levels,
    const BaseTerrainGeometry& base) const {
  std::map<int, const SotaMesh*> tiles;
  std::unordered_set<int> clipped;
  for (const auto& row : _tiles_layout) {
    for (const auto* tile : row) {
      const auto mesh = tile->mesh();
      tiles.emplace(mesh->get_id(), mesh->inner_mesh());
      const auto coord = static_cast<const BiomeTile*>(tile)->get_offset_coords();
      const auto clip = get_clip_options(coord.row, coord.col);
      if (clip.left || clip.right || clip.up || clip.down) {
        clipped.insert(mesh->get_id());
      }
    }
  }
  std::map<int, Vector3Array> geometry;
  for (const auto& [id, tile] : base) {
    geometry.emplace(id, packed_triangles(tile.triangles));
  }
  const auto native_surfaces = make_basin_surfaces(basins, tiles, false, geometry);
  WaterSurfaceGeometry surfaces;
  for (const auto& [id, level] : water_levels) {
    const auto& tile = base.at(id);
    Vector3Array surface;
    if (clipped.contains(id)) {
      surface = geometry.at(id);
      for (int vertex = 0; vertex < surface.size(); ++vertex) {
        auto point = Vector3(surface[vertex]);
        point.y = level;
        surface.set(vertex, point);
      }
    } else {
      auto center = native_point(tile.center);
      center.y = level;
      for (std::size_t corner = 0; corner < tile.corners.size(); ++corner) {
        auto first = native_point(tile.corners[corner]);
        auto second = native_point(tile.corners[(corner + 1) % tile.corners.size()]);
        first.y = second.y = level;
        surface.push_back(center);
        surface.push_back(first);
        surface.push_back(second);
      }
    }
    auto triangles = snapshot_triangles(surface);
    if (!triangles) {
      return std::nullopt;
    }
    surfaces.water.emplace(id, std::move(*triangles));
  }
  for (const auto& [id, vertices] : native_surfaces.marsh_tiles) {
    auto triangles = snapshot_triangles(vertices);
    if (!triangles) {
      return std::nullopt;
    }
    surfaces.marshes.emplace(id, std::move(*triangles));
  }
  return surfaces;
}

Dictionary RidgeHexGrid::basin_surface_fields(const std::vector<TerminalBasin>& basins,
                                               const TileScalarField& water_levels,
                                               const BaseTerrainGeometry& base) const {
  const auto surfaces = prepare_basin_geometry(basins, water_levels, base);
  if (!surfaces) {
    return {};
  }
  TileIdSet generated_lakes;
  for (const auto& basin : basins) {
    if (basin.type == TerminalBasinType::Lake) {
      generated_lakes.insert(basin.tiles.begin(), basin.tiles.end());
    }
  }
  IntArray lake_surface_tiles;
  Dictionary lake_surfaces;
  Dictionary water_surfaces;
  Dictionary marsh_surfaces;
  Vector3Array water_vertices;
  Vector3Array lake_vertices;
  Vector3Array marsh_vertices;
  const auto ids = terrain_tile_ids();
  for (std::size_t i = 0; i < ids.size(); ++i) {
    const int id = ids[i];
    if (const auto found = surfaces->water.find(id); found != surfaces->water.end()) {
      const auto vertices = packed_triangles(found->second);
      water_vertices.append_array(vertices);
      water_surfaces[id] = vertices;
      if (generated_lakes.contains(id)) {
        lake_surface_tiles.push_back(static_cast<int>(i));
        lake_surfaces[static_cast<int>(i)] = vertices;
        lake_vertices.append_array(vertices);
      }
    }
  }
  for (const auto& [id, triangles] : surfaces->marshes) {
    marsh_surfaces[id] = packed_triangles(triangles);
  }
  for (const auto& basin : basins) {
    if (basin.type == TerminalBasinType::Marsh) {
      for (const int id : basin.tiles) {
        if (const auto found = surfaces->marshes.find(id); found != surfaces->marshes.end()) {
          marsh_vertices.append_array(packed_triangles(found->second));
        }
      }
    }
  }
  Dictionary preview;
  preview["lake_surface_tiles"] = lake_surface_tiles;
  preview["lake_surfaces"] = lake_surfaces;
  preview["water_surfaces_by_id"] = water_surfaces;
  preview["marsh_surfaces_by_id"] = marsh_surfaces;
  preview["water_vertices"] = water_vertices;
  preview["lake_vertices"] = lake_vertices;
  preview["marsh_vertices"] = marsh_vertices;
  return preview;
}

Dictionary RidgeHexGrid::select_channels_for_basins(Dictionary fields, float threshold, int target_length) const {
  if (fields.is_empty()) {
    return {};
  }
  Dictionary features = fields["water_features"];
  const Dictionary drainage = fields["drainage"];
  IntArray downstream = drainage["downstream"];
  downstream = downstream.duplicate();
  IntArray wet_tiles;
  std::map<int, int> wet_regions;
  std::unordered_set<int> overflow_sources;
  int region = 0;
  const Array bodies = features["bodies"];
  for (const auto& entry : bodies) {
    const Dictionary body = entry;
    const IntArray tiles = body["tiles"];
    for (const int index : tiles) {
      wet_regions[index] = region;
      wet_tiles.push_back(index);
    }
    ++region;
  }
  const Array basins = features["basins"];
  for (const auto& entry : basins) {
    const Dictionary basin = entry;
    if (static_cast<bool>(basin["marsh"])) {
      const IntArray tiles = basin["tiles"];
      for (const int index : tiles) {
        wet_regions[index] = region;
        wet_tiles.push_back(index);
      }
      ++region;
    }
    const IntArray overflow = basin["overflow"];
    for (int index = 0; index + 1 < overflow.size(); ++index) {
      overflow_sources.insert(overflow[index]);
    }
  }
  for (const auto& [index, wet_region] : wet_regions) {
    ERR_FAIL_COND_V(index < 0 || index >= downstream.size(), Dictionary{});
    const int next = downstream[index];
    if (next >= 0 && (!overflow_sources.contains(index) ||
                     (wet_regions.contains(next) && wet_regions.at(next) == wet_region))) {
      downstream.set(index, -1);
    }
  }
  const Dictionary selection = preview_river_channels(downstream, drainage["runoff"], wet_tiles, threshold, target_length);
  if (selection.is_empty()) {
    return {};
  }
  features["rivers"] = selection["rivers"];
  fields["water_features"] = features;
  fields["river_proximity"] = selection["river_proximity"];
  fields["shore_proximity"] = selection["shore_proximity"];
  fields["wet_tiles"] = wet_tiles;
  return fields;
}

Dictionary RidgeHexGrid::preview_river_channels(const IntArray& downstream, const FloatArray& runoff,
                                                const IntArray& water_tiles, float runoff_threshold,
                                                int target_length) const {
  ERR_FAIL_COND_V_MSG(_generation_stage < STAGE_DRAINAGE_AND_RUNOFF, Dictionary{},
                      "River channel preview requires the drainage and runoff stage.");
  const auto ids = terrain_tile_ids();
  const auto size = static_cast<int64_t>(ids.size());
  ERR_FAIL_COND_V_MSG(downstream.size() != size || runoff.size() != size || !std::isfinite(runoff_threshold) ||
                         runoff_threshold < 0.0f || target_length < 1,
                     Dictionary{}, "Invalid river channel preview inputs.");
  auto terrain = base_hydrology();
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

Vector3Array RidgeHexGrid::preview_river_ribbons(const IntArray& links, const FloatArray& runoff,
                                               const IntArray& water_tiles, const Array& final_vertices) const {
  return build_river_ribbons(links, runoff, water_tiles, final_vertices, nullptr);
}

Vector3Array RidgeHexGrid::build_river_ribbons(const IntArray& links, const FloatArray& runoff,
                                              const IntArray& water_tiles, const Array& final_vertices,
                                              RiverGeometryDiagnostics* diagnostics) const {
  ERR_FAIL_COND_V_MSG(_generation_stage < STAGE_DRAINAGE_AND_RUNOFF, Vector3Array{},
                      "River ribbon preview requires the drainage and runoff stage.");
  const auto ids = terrain_tile_ids();
  const auto size = static_cast<int64_t>(ids.size());
  ERR_FAIL_COND_V_MSG(links.size() % 2 != 0 || runoff.size() != size ||
                          (!final_vertices.is_empty() && final_vertices.size() != size),
                      Vector3Array{}, "Invalid river ribbon field or geometry layout.");
  std::unordered_set<int> submerged;
  for (const int index : water_tiles) {
    ERR_FAIL_COND_V_MSG(index < 0 || index >= size, Vector3Array{}, "Invalid submerged tile index.");
    submerged.insert(ids[index]);
  }
  RiverRouting routing;
  for (int index = 0; index < size; ++index) {
    ERR_FAIL_COND_V_MSG(!std::isfinite(runoff[index]) || runoff[index] < 0.0f, Vector3Array{}, "Invalid river runoff.");
    if (!submerged.contains(ids[index])) {
      routing[ids[index]] = RiverFlow{};
    }
  }
  for (int i = 0; i < links.size(); i += 2) {
    const int source = links[i];
    const int target = links[i + 1];
    ERR_FAIL_COND_V_MSG(source < 0 || source >= size || target < 0 || target >= size || source == target,
                        Vector3Array{}, "Invalid river link.");
    const int id = ids[source];
    const int downstream = ids[target];
    const auto& neighbors = generated_hydrology().at(id).neighbours;
    ERR_FAIL_COND_V_MSG(std::find(neighbors.begin(), neighbors.end(), downstream) == neighbors.end(),
                        Vector3Array{}, "River links must connect adjacent tiles.");
    auto& flow = routing[id];
    ERR_FAIL_COND_V_MSG(flow.downstream && *flow.downstream != downstream, Vector3Array{}, "Conflicting river links.");
    flow.downstream = downstream;
    flow.river = true;
    // The existing ribbon renderer expresses its widths in contributing-tile units.
    // Convert normalized precipitation runoff without changing stage 7 selection.
    flow.runoff = static_cast<std::size_t>(std::clamp(std::round(static_cast<double>(runoff[source]) * 8.0), 1.0, 1000000.0));
  }
  std::map<int, const SotaMesh*> tiles;
  for (const auto& row : _tiles_layout) {
    for (const auto* tile : row) {
      const auto mesh = tile->mesh();
      tiles.emplace(mesh->get_id(), mesh->inner_mesh());
    }
  }
  std::map<int, Vector3Array> geometry;
  if (!final_vertices.is_empty()) {
    for (int index = 0; index < size; ++index) {
      ERR_FAIL_COND_V_MSG(final_vertices[index].get_type() != Variant::PACKED_VECTOR3_ARRAY, Vector3Array{},
                          "Final river terrain must contain vertex arrays.");
      const Vector3Array vertices = final_vertices[index];
      const auto base = tiles.at(ids[index])->get_vertices();
      ERR_FAIL_COND_V_MSG(vertices.size() != base.size(), Vector3Array{},
                          "Final river terrain must retain the base triangle layout.");
      for (int vertex = 0; vertex < vertices.size(); ++vertex) {
        ERR_FAIL_COND_V_MSG(!vertices[vertex].is_finite() ||
                                !vertices[vertex].slide(Vector3(0, 1, 0)).is_equal_approx(base[vertex].slide(Vector3(0, 1, 0))),
                            Vector3Array{}, "Final river terrain may only change base vertex elevations.");
      }
      geometry.emplace(ids[index], vertices);
    }
  }
  const auto make_network = _hex_edge_rivers ? make_hex_edge_river_network : make_river_network;
  return make_network(routing, tiles, _diameter, submerged, _river_width_scale, geometry, diagnostics);
}

bool RidgeHexGrid::capture_base_terrain(TerrainState& outputs) {
  auto& geometry = outputs.base_geometry.emplace();
  auto& biomes = outputs.base_biomes.emplace();
  auto& hydrology = outputs.base_hydrology.emplace();
  outputs.topology = TerrainTopology::Bounded;
  for (const auto& row : _tiles_layout) {
    for (auto* tile_ptr : row) {
      auto* tile = static_cast<BiomeTile*>(tile_ptr);
      const auto mesh = tile->mesh();
      const int id = mesh->get_id();
      const auto vertices = mesh->inner_mesh()->get_vertices();
      const auto center = _id_to_offset_coordinate.at(id);
      float summit = 0.0f;
      for (const auto& vertex : vertices) {
        summit = std::max(summit, static_cast<float>(vertex.y - center.y));
      }
      auto point = snapshot_point(center);
      auto corners = snapshot_points(mesh->inner_mesh()->base().points());
      auto triangles = snapshot_triangles(vertices);
      if (!point || !corners || corners->size() != 6 || !triangles || !std::isfinite(summit)) {
        return false;
      }
      HydrologyTile input{hydrology_elevation(*mesh->inner_mesh()), tile->biome() == Biome::WATER, false, {}};
      for (auto* neighbour : get_neighbours(tile, std::nullopt)) {
        if (neighbour) {
          input.neighbours.push_back(neighbour->get_id());
        } else {
          input.boundary = true;
        }
      }
      if (!geometry.emplace(id, BaseTerrainTile{*point, std::move(*corners), std::move(*triangles), summit}).second ||
          !biomes.emplace(id, tile->biome()).second || !hydrology.emplace(id, std::move(input)).second) {
        return false;
      }
    }
  }
  return true;
}

const BaseTerrainGeometry& RidgeHexGrid::base_geometry() const {
  static const BaseTerrainGeometry empty;
  const auto& field = _executor.state().base_geometry;
  return field ? *field : empty;
}

const TileBiomeField& RidgeHexGrid::base_biomes() const {
  static const TileBiomeField empty;
  const auto& field = _executor.state().base_biomes;
  return field ? *field : empty;
}

const HydrologyTerrain& RidgeHexGrid::base_hydrology() const {
  static const HydrologyTerrain empty;
  const auto& field = _executor.state().base_hydrology;
  return field ? *field : empty;
}

const WaterFeatures& RidgeHexGrid::initial_water() const {
  static const WaterFeatures empty;
  const auto& field = _executor.state().initial_water_classification;
  return field ? *field : empty;
}

Vector3Array RidgeHexGrid::base_vertices(TileId id) const {
  return packed_triangles(base_geometry().at(id).triangles);
}

void RidgeHexGrid::regenerate_terrain(bool notify) {
  auto snapshot_update = _snapshot_availability.begin_update();
  if (base_geometry().empty() && _col_row_layout.empty() && !_executor.state().topology) {
    // No initialized layout yet. The initial generation consumes current settings.
    snapshot_update.complete();
    return;
  }
  if (!execute_terrain(notify)) {
    return;
  }
  snapshot_update.complete(_col_row_layout.empty() ? int(STAGE_BASE_TERRAIN) : _generation_stage);
  if (notify) {
    emit_signal("biome_preview_changed");
  }
}

void RidgeHexGrid::climate_settings_changed() {
  regenerate_terrain();
}


void RidgeHexGrid::set_river_moisture_paths(const Array& paths, const Array& widths) {
  ERR_FAIL_COND_MSG(!widths.is_empty() && widths.size() != paths.size(),
                    "River moisture widths must match the supplied paths.");
  AuthoredRiverPaths authored_paths;
  authored_paths.reserve(static_cast<std::size_t>(paths.size()));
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
    AuthoredRiverPath authored_path;
    authored_path.points.reserve(static_cast<std::size_t>(path.size()));
    authored_path.widths.reserve(static_cast<std::size_t>(path_widths.size()));
    for (int point = 0; point < path.size(); ++point) {
      ERR_FAIL_COND_MSG(!path[point].is_finite(), "River moisture points must be finite.");
      ERR_FAIL_COND_MSG(!path_widths.is_empty() && (!std::isfinite(path_widths[point]) || path_widths[point] < 0.0f),
                        "River moisture widths must be finite and nonnegative.");
      const auto position = Vector3(path[point]);
      authored_path.points.push_back({position.x, position.y, position.z});
      if (!path_widths.is_empty()) {
        authored_path.widths.push_back(path_widths[point]);
      }
    }
    authored_paths.push_back(std::move(authored_path));
  }
  // The full authored input participates in dependency invalidation, including
  // changes to the original 3D points which leave projected segments unchanged.
  if (_authored_rivers != authored_paths) {
    _authored_rivers = std::move(authored_paths);
    regenerate_terrain();
  }
}

void RidgeHexGrid::clear_river_moisture_paths() {
  if (_authored_rivers) {
    _authored_rivers.reset();
    regenerate_terrain();
  }
}

void RidgeHexGrid::run_climate_relief(const TerrainState& inputs, const TerrainSettings& settings) {
  const bool restored = restore_climate_relief();
  _relief_river_vertices.reset();
  if (inputs.land_cover && settings.tile_diameter > 0.0f) {
    const auto ids = terrain_tile_ids();
    std::map<TileId, int> indices;
    for (std::size_t index = 0; index < ids.size(); ++index) {
      indices.emplace(ids[index], static_cast<int>(index));
    }
    IntArray links;
    TileIdSet selected;
    for (const auto& [id, flow] : *inputs.selected_channels) {
      if (flow.river) {
        links.push_back(indices.at(id));
        links.push_back(indices.at(*flow.downstream));
        selected.insert(id);
      }
    }
    for (const auto& basin : *inputs.terminal_basins) {
      for (std::size_t index = 1; index < basin.overflow.size(); ++index) {
        const int source = basin.overflow[index - 1];
        const int target = basin.overflow[index];
        if (!selected.contains(source) && inputs.basin_routing->at(source).downstream == target) {
          links.push_back(indices.at(source));
          links.push_back(indices.at(target));
          selected.insert(source);
        }
      }
    }
    IntArray wet;
    for (const int id : *inputs.wet_tiles) {
      wet.push_back(indices.at(id));
    }
    const auto runoff = packed_scalar_field(inputs.accumulated_runoff, ids);
    auto preview = calculate_relief_preview(links, runoff, wet, *inputs.land_cover, settings);
    _relief_river_vertices = std::move(preview.river_vertices);
    _relief_river_diagnostics = std::move(preview.diagnostics);
    std::vector<std::pair<SotaMesh*, LandCover>> candidates;
    int index = 0;
    for (const auto& row : _tiles_layout) {
      for (const auto* tile : row) {
        auto* mesh = tile->mesh()->inner_mesh();
        const int id = ids[index];
        if (settings.continuous_dunes) {
          const auto biome = inputs.base_biomes->at(id);
          if (biome == Biome::PLAIN || biome == Biome::HILL) {
            candidates.emplace_back(mesh, inputs.land_cover->at(id));
          }
        } else {
          const Vector3Array final = preview.vertices[index];
          if (final != base_vertices(id)) {
            _relief_changed_tiles.insert(id);
            mesh->set_vertices(final);
          }
        }
        ++index;
      }
    }
    if (settings.continuous_dunes) {
      apply_climate_relief(candidates, inputs, settings);
    }
  }
  if (restored || !_relief_changed_tiles.empty()) {
    calculate_normals();
  }
}

bool RidgeHexGrid::restore_climate_relief() {
  if (_relief_changed_tiles.empty()) {
    return false;
  }
  for (const auto& row : _tiles_layout) {
    for (const auto* tile : row) {
      auto* mesh = tile->mesh()->inner_mesh();
      if (_relief_changed_tiles.contains(mesh->get_id())) {
        mesh->set_vertices(base_vertices(mesh->get_id()));
      }
    }
  }
  _relief_changed_tiles.clear();
  return true;
}

void RidgeHexGrid::apply_climate_relief(const std::vector<std::pair<SotaMesh*, LandCover>>& candidates,
                                          const TerrainState& inputs, const TerrainSettings& settings) {
  if (candidates.empty() || settings.tile_diameter <= 0.0f) {
    return;
  }
  std::unordered_set<int> protected_tiles;
  for (const auto& edge : inputs.final_water_classification->shorelines) {
    protected_tiles.insert(edge.land_tile);
  }
  for (const auto& [id, flow] : *inputs.selected_channels) {
    if (flow.river && flow.downstream) {
      protected_tiles.insert(id);
      protected_tiles.insert(*flow.downstream);
    }
  }
  if (inputs.authored_rivers) {
    const auto segments = project_authored_rivers(*inputs.authored_rivers);
    for (const auto& [mesh, cover] : candidates) {
      const auto center = mesh->base().center();
      if (authored_river_protects_tile({center.x, center.y, center.z}, segments, settings.tile_diameter)) {
        protected_tiles.insert(mesh->get_id());
      }
    }
  }

  Ref<FastNoiseLite> stone_noise;
  stone_noise.instantiate();
  stone_noise->set_frequency(2.2f);
  const float angle = settings.dune_direction_degrees * PI / 180.0;
  const Vector2 wind(std::cos(angle), std::sin(angle));
  const auto across = Vector2(-wind.y, wind.x);
  const float apothem = small_radius(settings.tile_diameter);
  const auto is_dune_cover = [](LandCover cover) {
    return cover == LandCover::DESERT || cover == LandCover::HOT_DESERT;
  };
  using BoundaryEdge = std::pair<Vector2, Vector2>;
  std::map<int, std::vector<BoundaryEdge>> dune_boundaries;
  if (settings.continuous_dunes && settings.dune_height > 0.0f) {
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
                                 std::lround(midpoint.z / (settings.tile_diameter * 0.125f)));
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
      height = settings.dune_height;
    } else if (cover == LandCover::TUNDRA) {
      height = settings.tundra_height;
    } else if (cover == LandCover::COLD_DESERT) {
      height = settings.tundra_height * cold_desert_relief_scale(mesh->get_id());
    }
    if (height <= 0.0f || protected_tiles.contains(mesh->get_id())) {
      continue;
    }

    const auto base = mesh->get_vertices();
    auto vertices = base;
    const auto center = mesh->base().center();
    const bool continuous = dunes && settings.continuous_dunes;
    const auto fade_width = settings.tile_diameter * (continuous ? 0.28f : 0.22f);
    std::vector<BoundaryEdge> nearby_boundaries;
    if (continuous) {
      const auto append_boundaries = [&dune_boundaries, &nearby_boundaries](int id) {
        if (const auto it = dune_boundaries.find(id); it != dune_boundaries.end()) {
          nearby_boundaries.insert(nearby_boundaries.end(), it->second.begin(), it->second.end());
        }
      };
      append_boundaries(mesh->get_id());
      for (const auto neighbor : inputs.final_hydrology->at(mesh->get_id()).neighbours) {
        append_boundaries(neighbor);
      }
    }
    for (int i = 0; i < vertices.size(); ++i) {
      auto vertex = Vector3(base[i]);
      const auto offset = vertex - center;
      const auto x = std::abs(offset.x);
      const auto z = std::abs(offset.z);
      auto edge_distance = apothem - std::max(x, x * 0.5f + z * (2.0f * apothem / settings.tile_diameter));
      if (continuous) {
        edge_distance = fade_width;
        const Vector2 point(vertex.x, vertex.z);
        for (const auto& [start, end] : nearby_boundaries) {
          const auto edge = end - start;
          const auto t = std::clamp((point - start).dot(edge) / edge.length_squared(), real_t(0), real_t(1));
          edge_distance = std::min(edge_distance, point.distance_to(start + edge * t));
        }
      }
      if (edge_distance <= settings.tile_diameter * 0.00005f || vertex.y < 0.0f) {
        continue;
      }
      const auto fade = std::clamp(edge_distance / fade_width, real_t(0.0), real_t(1.0));
      const Vector2 position(vertex.x / settings.tile_diameter, vertex.z / settings.tile_diameter);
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
      vertex.y += height * settings.tile_diameter * shape * fade * fade * (3.0f - 2.0f * fade);
      vertices.set(i, vertex);
    }
    if (vertices != base) {
      _relief_changed_tiles.insert(mesh->get_id());
      mesh->set_vertices(vertices);
    }
  }
  if (_terrain_log_level == LOG_VERBOSE) {
    print("[Sota terrain] Climate relief tiles: ", static_cast<std::uint64_t>(_relief_changed_tiles.size()));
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

void RidgeHexGrid::set_generation_noise(Ref<FastNoiseLite>& field, const Ref<FastNoiseLite>& value) {
  if (field == value) {
    return;
  }
  const auto previous = field;
  const Callable regenerate(this, "init");
  field = value;
  // A noise resource can be shared by multiple inputs on the same grid.
  if (previous.is_valid() && previous != _biomes_noise && previous != _plain_noise && previous != _ridge_noise &&
      previous->is_connected("changed", regenerate)) {
    previous->disconnect("changed", regenerate);
  }
  if (field.is_valid() && !field->is_connected("changed", regenerate)) {
    field->connect("changed", regenerate);
  }
  init();
}

void RidgeHexGrid::set_biomes_noise(const Ref<FastNoiseLite> p_biomes_noise) {
  set_generation_noise(_biomes_noise, p_biomes_noise);
}

void RidgeHexGrid::set_hex_noise(const Ref<FastNoiseLite> p_hex_noise) {
  set_generation_noise(_plain_noise, p_hex_noise);
}

void RidgeHexGrid::set_ridge_noise(const Ref<FastNoiseLite> p_ridge_noise) {
  set_generation_noise(_ridge_noise, p_ridge_noise);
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

void RidgeHexGrid::record_authored_biome(TileId id, Biome biome) {
  if (!_authored_biomes) {
    _authored_biomes.emplace();
  }
  _authored_biomes->insert_or_assign(id, biome);
}

void RidgeHexGrid::update_biome(BiomeTile* biome_tile, Biome new_biome) {
  if (biome_tile->biome() == new_biome) {
    return;
  }

  auto snapshot_update = _snapshot_availability.begin_update();
  const auto layout = _col_row_layout[biome_tile->row()][biome_tile->col()];
  const int id = calculate_id(layout.x, layout.z);
  biome_tile->replace_mesh(make_biome_mesh(new_biome, id, layout));
  biome_tile->set_biome(new_biome);
  record_authored_biome(id, new_biome);

  if (!calculate_geometry()) {
    return;
  }
  snapshot_update.complete(get_generation_stage());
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
  if (row_num < 0 || col_num < 0 || static_cast<int64_t>(row_num) * col_num != str.length() ||
      static_cast<std::size_t>(row_num) > _tiles_layout.size()) {
    print("Wrong number of biomes in set_biomes method");
    return;
  }
  for (int row = 0; row < row_num; ++row) {
    if (static_cast<std::size_t>(col_num) > _tiles_layout[row].size()) {
      print("Biome assignments exceed the grid layout");
      return;
    }
  }
  const auto biomes = decode_authored_biomes(str);
  if (!biomes) {
    return;
  }

  auto snapshot_update = _snapshot_availability.begin_update();
  std::size_t index = 0;
  for (int row = 0; row < row_num; ++row) {
    for (int col = 0; col < col_num; ++col) {
      const auto biome = (*biomes)[index++];
      _tiles_layout[row][col]->destroy();
      _tiles_layout[row][col] = make_biome_tile(biome, row, col);
      record_authored_biome(_tiles_layout[row][col]->id(), biome);
    }
  }

  if (!calculate_geometry()) {
    return;
  }
  snapshot_update.complete(get_generation_stage());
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
    print("Wrong number of biomes in set_biomes method");
    return;
  }
  const auto biomes = decode_authored_biomes(str);
  if (!biomes) {
    return;
  }

  auto snapshot_update = _snapshot_availability.begin_update();
  std::size_t index = 0;
  for (int row = 0; row < static_cast<int>(_tiles_layout.size()); ++row) {
    for (int col = 0; col < static_cast<int>(_tiles_layout[row].size()); ++col) {
      const auto biome = (*biomes)[index++];
      _tiles_layout[row][col]->destroy();
      _tiles_layout[row][col] = make_biome_tile(biome, row, col);
      record_authored_biome(_tiles_layout[row][col]->id(), biome);
    }
  }

  if (!calculate_geometry()) {
    return;
  }
  snapshot_update.complete(get_generation_stage());
  emit_signal("biome_preview_changed");
}

}  // namespace sota
