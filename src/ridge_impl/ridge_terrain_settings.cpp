#include "ridge_impl/ridge_hex_grid.h"
#include "misc/terrain_godot_settings.h"

namespace sota {

TerrainSettings RidgeHexGrid::resolved_terrain_settings() const {
  TerrainSettings settings;
  if (const auto* rectangular = Object::cast_to<RectRidgeHexGrid>(this)) {
    settings.layout = TerrainLayout::RectangularGrid;
    settings.grid_height = rectangular->get_height();
    settings.grid_width = rectangular->get_width();
    settings.clipped = rectangular->get_clipped_option();
  } else if (const auto* hexagonal = Object::cast_to<HexagonalRidgeHexGrid>(this)) {
    settings.layout = TerrainLayout::HexagonalGrid;
    settings.grid_size = hexagonal->get_size();
    for (const int id : hexagonal->get_excluded_tile_ids()) {
      settings.excluded_tile_ids.push_back(id);
    }
  }
  settings.tile_diameter = _diameter;
  settings.divisions = _divisions;
  settings.frame_enabled = _frame_state;
  settings.frame_offset = _frame_offset;
  settings.biome_thresholds = _biome_settings.is_valid() ? _biome_settings->thresholds() : BiomeThresholds{};
  const auto preset_range = _biome_settings.is_valid() ? _biome_settings->elevation_range() : BiomeElevationRange{};
  settings.biome_elevation_range = preset_range.is_valid() ? preset_range : _biome_elevation_range;
  settings.biome_noise = read_terrain_noise_settings(_biomes_noise);
  settings.plain_hill_noise = read_terrain_noise_settings(_plain_noise);
  settings.ridge_noise = read_terrain_noise_settings(_ridge_noise);
  settings.plain_hill_gain = _biomes_plain_hill_gain;
  settings.hill_level_ratio = _biomes_hill_level_ratio;
  settings.ridge = _ridge_config;
  const auto climate = _climate_overlay.settings();
  settings.climate_enabled = climate.is_valid();
  if (climate.is_valid()) {
    settings.climate_sampling = climate->sampling();
    settings.climate_thresholds = climate->thresholds();
    settings.elevation_cooling = climate->get_elevation_cooling();
    settings.river_moisture_boost = climate->get_river_moisture_boost();
    settings.shore_moisture_boost = climate->get_shore_moisture_boost();
  }
  settings.latitude_moisture = _latitude_moisture;
  settings.moisture_gradient_irregularity = _moisture_gradient_irregularity;
  settings.marsh_runoff_threshold = _marsh_runoff_threshold;
  settings.lake_runoff_threshold = _lake_runoff_threshold;
  settings.channel_runoff_threshold = _channel_runoff_threshold;
  settings.river_density = _river_density;
  settings.river_length = _river_length;
  settings.restrict_tundra_neighbors = _restrict_tundra_neighbors;
  settings.river_width_scale = _river_width_scale;
  settings.hex_edge_rivers = _hex_edge_rivers;
  settings.dune_height = _dune_height;
  settings.tundra_height = _tundra_height;
  settings.dune_direction_degrees = _dune_direction_degrees;
  settings.continuous_dunes = _continuous_dunes;
  settings.smooth_normals = _smooth_normals;
  settings.render_rivers = _render_rivers;
  settings.shore_banks_enabled = _shore_banks_enabled;
  settings.climate_surface_enabled = _climate_surface_enabled;
  settings.surface_blend_width = _surface_blend_width;
  settings.vegetation_enabled = _vegetation_enabled;
  settings.vegetation_density = _vegetation_density;
  return settings;
}

TerrainAdapterSettings RidgeHexGrid::resolved_adapter_settings() const {
  TerrainAdapterSettings settings;
  settings.shader = terrain_asset_reference(_shader);
  settings.biome_textures["plain"] = terrain_asset_reference(get_plain_texture());
  settings.biome_textures["hill"] = terrain_asset_reference(get_hill_texture());
  settings.biome_textures["mountain"] = terrain_asset_reference(get_mountain_texture());
  settings.biome_textures["water"] = terrain_asset_reference(get_water_texture());
  return settings;
}

}  // namespace sota
