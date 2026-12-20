#pragma once

#include <map>  // for map
#include <memory>
#include <optional>
#include <unordered_map>  // for unordered_map
#include <utility>        // for pair
#include <vector>         // for vector

#include "core/hex_grid.h"  // for HexGrid
#include "misc/biome_settings.h"
#include "misc/climate_overlay.h"
#include "misc/water_feature_preview.h"
#include "misc/cube_coordinates.h"
#include "misc/types.h"                     // for Biome, ClipOptions
#include "ridge_impl/ridge_based_object.h"  // for RidgeBased
#include "ridge_impl/ridge_group.h"         // for BiomeGroups, GroupOfRidge...
#include "ridge_impl/ridge_set.h"
#include "ridge_impl/terraformer.h"
#include "ridge_mesh.h"
#include "tal/arrays.h"
#include "tal/godot_core.h"
#include "tal/godot_string.h"
#include "tal/noise.h"      // for FastNoiseLite
#include "tal/reference.h"  // for Ref
#include "tal/texture.h"    // for Texture
#include "tal/vector2.h"
#include "tal/vector3.h"
#include "tal/vector3i.h"
#include "tal/wrapped.h"  // for GDCLASS

namespace sota {

class RiverMesh;

class BiomeTile;

class RidgeHexGrid : public HexGrid, public RidgeBased {
  GDCLASS(RidgeHexGrid, HexGrid)

 public:
  RidgeHexGrid();

  enum GenerationStage {
    STAGE_BASE_TERRAIN = 1,
    STAGE_INITIAL_WATER_BODIES = 2,
    STAGE_TEMPERATURE = 3,
    STAGE_ATMOSPHERE = 4,
    STAGE_DRAINAGE_AND_RUNOFF = 5,
    STAGE_BASINS = 6,
    STAGE_CHANNELS = 7,
    STAGE_LOCAL_MOISTURE = 8,
    STAGE_LAND_COVER = 9,
    STAGE_CLIMATE_RELIEF = 10,
    STAGE_COMPLETE = 11
  };

  /// Generate through the requested stage. Intermediate stages will be added as the pipeline is split.
  void generate_terrain(int stage);
  void set_generation_stage(int stage);
  int get_generation_stage() const;

  void set_terraformer(const Ref<Terraformer> p_terraformer);

  void set_biomes_noise(const Ref<FastNoiseLite> p_biomes_noise);
  Ref<FastNoiseLite> get_biomes_noise() const;

  /// A zero vector selects local elevation bounds.
  void set_biome_settings(const Ref<BiomeSettings>& settings);
  Ref<BiomeSettings> get_biome_settings() const;

  Array get_biome_preview_tiles() const;
  Dictionary get_water_feature_preview() const;
  Dictionary get_drainage_preview() const;
  Dictionary get_drainage_fields() const;
  Dictionary select_channels_for_basins(Dictionary fields, float threshold, int target_length) const;
  Dictionary accumulate_runoff(const Dictionary& drainage, const FloatArray& local_runoff) const;
  Dictionary preview_terminal_basins(const FloatArray& runoff, float marsh_threshold, float lake_threshold) const;
  Dictionary preview_river_channels(const IntArray& downstream, const FloatArray& runoff, const IntArray& water_tiles,
                                    float runoff_threshold, int target_length) const;
  Vector3Array preview_river_ribbons(const IntArray& links, const FloatArray& runoff, const IntArray& water_tiles,
                                    const Array& final_vertices = {}) const;
  void set_render_rivers(bool enabled);
  bool get_render_rivers() const;
  void set_hex_edge_rivers(bool enabled);
  bool get_hex_edge_rivers() const;
  void set_river_width_scale(float scale);
  float get_river_width_scale() const;
  void set_river_density(float density);
  float get_river_density() const;
  void set_river_length(float length);
  float get_river_length() const;
  void set_marsh_runoff_threshold(float value);
  float get_marsh_runoff_threshold() const { return _marsh_runoff_threshold; }
  void set_lake_runoff_threshold(float value);
  float get_lake_runoff_threshold() const { return _lake_runoff_threshold; }
  void set_channel_runoff_threshold(float value);
  float get_channel_runoff_threshold() const { return _channel_runoff_threshold; }

  void set_climate_settings(const Ref<ClimateSettings>& settings);
  Ref<ClimateSettings> get_climate_settings() const;
  Array get_climate_overlay() const;
  FloatArray get_temperature_field() const;
  Dictionary get_atmospheric_fields() const;
  Dictionary get_native_basin_fields() const { return _basin_fields.duplicate(true); }
  Dictionary get_native_river_fields() const { return _channel_fields.duplicate(true); }
  Dictionary get_native_local_moisture_fields() const { return _local_moisture_fields.duplicate(true); }
  Dictionary get_native_land_cover_fields() const { return _land_cover_fields.duplicate(true); }
  Dictionary get_native_relief_fields() const { return _relief_fields.duplicate(true); }
  Dictionary calculate_local_moisture(Dictionary fields) const;
  Dictionary calculate_land_cover(Dictionary fields) const;
  Dictionary calculate_climate_relief(Dictionary fields, float dune_height, float tundra_height, float direction) const;
  int classify_land_cover(float temperature, float moisture, const Ref<ClimateSettings>& settings) const;
  // Supply authored centerlines and optional full widths in grid-local coordinates.
  void set_river_moisture_paths(const Array& paths, const Array& widths = {});
  void clear_river_moisture_paths();
  void set_latitude_moisture(bool enabled);
  bool get_latitude_moisture() const;
  void set_moisture_gradient_irregularity(float irregularity);
  float get_moisture_gradient_irregularity() const;
  void set_restrict_tundra_neighbors(bool enabled);
  bool get_restrict_tundra_neighbors() const;
  void set_climate_relief(float dune_height, float tundra_height, float dune_direction_degrees,
                          bool continuous_dunes = false);
  const HydrologyTerrain& hydrology_terrain() const { return _hydrology_terrain; }
  const WaterFeatures& water_features() const { return _water_features; }
  const RiverRouting& river_routing() const { return _river_routing; }

  void set_biome_elevation_range(Vector2 range);
  Vector2 get_biome_elevation_range() const;

  void set_hex_noise(const Ref<FastNoiseLite> p_hex_noise);
  Ref<FastNoiseLite> get_hex_noise() const;

  void set_ridge_noise(const Ref<FastNoiseLite> p_ridge_noise);
  Ref<FastNoiseLite> get_ridge_noise() const;

  void set_plain_texture(const Ref<Texture> p_texture);
  Ref<Texture> get_plain_texture() const;

  void set_hill_texture(const Ref<Texture> p_texture);
  Ref<Texture> get_hill_texture() const;

  void set_water_texture(const Ref<Texture> p_texture);
  Ref<Texture> get_water_texture() const;

  void set_mountain_texture(const Ref<Texture> p_texture);
  Ref<Texture> get_mountain_texture() const;

  void set_ridge_variation_min_bound(float p_ridge_variation_min_bound);
  float get_ridge_variation_min_bound() const;

  void set_ridge_variation_max_bound(float p_ridge_variation_max_bound);
  float get_ridge_variation_max_bound() const;

  void set_ridge_top_offset(float p_ridge_top_offset);
  float get_ridge_top_offset() const;

  void set_ridge_bottom_offset(float p_ridge_bottom_offset);
  float get_ridge_bottom_offset() const;

  void set_biomes_hill_level_ratio(float p_biomes_hill_level_ratio);
  float get_biomes_hill_level_ratio() const;

  void set_biomes_plain_hill_gain(float p_biomes_plain_hill_gain);
  float get_biomes_plain_hill_gain() const;

  void set_terrain_log_level(int level);
  int get_terrain_log_level() const;

  void set_smooth_normals(bool p_smooth_normals);
  bool get_smooth_normals() const;

  std::vector<Ref<MatrixProcessor>> _tile_processors;

  void update_biome(BiomeTile* biome_tile, Biome new_biome);

  Neighbours get_neighbours(BiomeTile* biome_tile, std::optional<const GroupOfRidgeMeshes*> group);

 protected:
  friend BiomeTile;  // It's OK for BiomeTiles to ping their parent, e.g. in 'on_click' handler

  void process_tile(int row, int col) {
    for (Ref<MatrixProcessor> processor : _tile_processors) {
      processor->process(row, col);
    }
  }

  DiscreteVertexToDistance _distance_map;

  BiomeElevationRange _biome_elevation_range;
  Ref<BiomeSettings> _biome_settings;
  ClimateOverlay _climate_overlay;
  HydrologyTerrain _initial_hydrology_terrain;
  WaterFeatures _initial_water_features;
  RiverRouting _initial_routing;
  RiverRouting _basin_routing;
  std::map<int, float> _local_runoff;
  std::map<int, float> _weighted_runoff;
  float _marsh_runoff_threshold = 6.0f;
  float _lake_runoff_threshold = 20.0f;
  float _channel_runoff_threshold = 2.0f;
  HydrologyTerrain _hydrology_terrain;
  WaterFeatures _water_features;
  RiverRouting _river_routing;
  std::vector<TerminalBasin> _terminal_basins;
  std::map<int, float> _river_proximity;
  struct RiverMoistureSegment {
    Vector2 start;
    Vector2 end;
    float start_width;
    float end_width;

    bool operator==(const RiverMoistureSegment& other) const {
      return start == other.start && end == other.end && start_width == other.start_width && end_width == other.end_width;
    }
  };
  std::optional<std::vector<RiverMoistureSegment>> _river_moisture_segments;
  float climate_river_proximity(int id, const Vector3& center) const;
  void refresh_climate_overlay(int first_stage = STAGE_LOCAL_MOISTURE);
  void rebuild_hydrology_terrain(int first_stage = STAGE_INITIAL_WATER_BODIES);
  void regenerate_from_stage(int first_stage);
  void climate_settings_changed();
  FloatArray calculate_temperature_field() const;
  Dictionary calculate_atmospheric_fields() const;
  FloatArray _temperature_field;
  Dictionary _atmospheric_fields;
  Dictionary _basin_fields;
  Dictionary _channel_fields;
  Dictionary _local_moisture_fields;
  Dictionary _land_cover_fields;
  Dictionary _relief_fields;
  std::optional<ClimateSamplingSettings> _previous_sampling;
  ClimateThresholds _previous_thresholds;
  float _previous_cooling = 0.0f;
  float _previous_river_boost = 0.0f;
  float _previous_shore_boost = 0.0f;

  static void _bind_methods();

  void init() override;
  void calculate_geometry();
  void make_tiles() override;

  BiomeTile* make_biome_tile(Biome biome, int row, int col);

 private:
  std::unordered_map<Biome, Ref<Texture>> _texture;

  Ref<FastNoiseLite> _biomes_noise;
  Ref<FastNoiseLite> _plain_noise;
  Ref<FastNoiseLite> _ridge_noise;
  void set_generation_noise(Ref<FastNoiseLite>& field, const Ref<FastNoiseLite>& value);

  int _terrain_log_level{0};
  int _generation_stage{STAGE_COMPLETE};
  bool _smooth_normals{false};
  float _biomes_hill_level_ratio{0.7};
  float _biomes_plain_hill_gain{0.1f};
  std::unordered_map<int, Vector3> _id_to_offset_coordinate;

  void assign_neighbours(const GroupOfRidgeMeshes& group);
  void calculate_base_geometry();
  void capture_base_terrain();
  void refresh_selected_channels();
  struct BaseTile {
    Biome biome;
    Vector3 center;
    float summit;
    Vector3Array vertices;
  };
  std::map<int, BaseTile> _base_tiles;
  void clear_hydrology();
  std::vector<int> terrain_tile_ids() const;
  void align_shared_edges();
  void refresh_river_network();
  void refresh_water_surface();
  Dictionary basin_surface_fields(const WaterFeatures& water_features, const RiverRouting& routing,
                                  const std::vector<TerminalBasin>& basins) const;
  bool restore_climate_relief();
  void apply_climate_relief(const std::vector<std::pair<SotaMesh*, LandCover>>& candidates);

  float _dune_height = 0.0f;
  bool _latitude_moisture = false;
  float _moisture_gradient_irregularity = 0.0f;
  bool _restrict_tundra_neighbors = false;
  float _tundra_height = 0.0f;
  float _dune_direction_degrees = 0.0f;
  bool _continuous_dunes = false;
  std::map<int, Vector3Array> _climate_relief_base;

  bool _render_rivers = false;
  bool _hex_edge_rivers = false;
  float _river_width_scale = 0.8f;
  float _river_density = 1.0f;
  float _river_length = 1.0f;
  RiverMesh* _river_network = nullptr;
  RiverMesh* _water_surface = nullptr;

  virtual BiomeGroups collect_biome_groups(Biome b) = 0;
  virtual ClipOptions get_clip_options(int row, int col) const = 0;

  void init_biomes();

  void assign_cube_coordinates_map();
  void calculate_normals() override;
  void calculate_offsets();
  std::vector<std::vector<Biome>> calculate_biomes();

  std::vector<TileMesh*> meshes();

  Ref<RidgeMesh> make_biome_mesh(Biome biome, int id, Vector3i layout);
};

class RectRidgeHexGrid : public RidgeHexGrid {
  GDCLASS(RectRidgeHexGrid, RidgeHexGrid)
 public:
  void set_height(const int p_height);
  int get_height() const;

  void set_width(const int p_width);
  int get_width() const;

  void set_clipped_option(bool p_clipped_option);
  bool get_clipped_option() const;

  void init_col_row_layout() override;
  int calculate_id(int row, int col) const override;
  BiomeGroups collect_biome_groups(Biome b) override;
  ClipOptions get_clip_options(int row, int col) const override;
  void set_biomes(String str, int row_num, int col_num);

 protected:
  int _height{0};
  int _width{0};
  bool _clipped{false};
  static void _bind_methods();
};

class HexagonalRidgeHexGrid : public RidgeHexGrid {
  GDCLASS(HexagonalRidgeHexGrid, RidgeHexGrid)
 public:
  void set_size(const int p_size);
  int get_size() const;
  void set_excluded_tile_ids(const IntArray& ids);
  IntArray get_excluded_tile_ids() const;

  void init_col_row_layout() override;
  int calculate_id(int row, int col) const override;
  BiomeGroups collect_biome_groups(Biome b) override;
  ClipOptions get_clip_options(int row, int col) const override;
  void set_biomes(String str, int size);

 protected:
  int _size{0};
  static void _bind_methods();

 private:
  IntArray _excluded_tile_ids;
};
}  // namespace sota
