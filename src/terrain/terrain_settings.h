#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "misc/biome_classification.h"
#include "misc/climate_classification.h"
#include "misc/climate_sampling_settings.h"
#include "primitives/polygon_geometry.h"
#include "ridge_impl/ridge_config.h"

namespace sota {

enum class TerrainLayout { RectangularGrid, HexagonalGrid, Polyhedron };
enum class PolyhedronMeshStyle { Prism, Noise, Ridge };
enum class NoiseAlgorithm { Simplex, SimplexSmooth, Cellular, Perlin, ValueCubic, Value };
enum class NoiseFractalType { None, Fbm, Ridged, PingPong };
enum class NoiseCellularDistance { Euclidean, EuclideanSquared, Manhattan, Hybrid };
enum class NoiseCellularReturn {
  CellValue,
  Distance,
  Distance2,
  Distance2Add,
  Distance2Sub,
  Distance2Mul,
  Distance2Div
};
enum class NoiseDomainWarpType { Simplex, SimplexReduced, BasicGrid };
enum class NoiseDomainWarpFractalType { None, Progressive, Independent };

// Portable sampling values corresponding to the noise type in parameters.yaml.
struct TerrainNoiseSettings {
  bool operator==(const TerrainNoiseSettings&) const = default;

  NoiseAlgorithm algorithm = NoiseAlgorithm::SimplexSmooth;
  std::int32_t seed = 0;
  float frequency = 0.01f;
  geometry::Point offset{};
  NoiseFractalType fractal_type = NoiseFractalType::Fbm;
  int fractal_octaves = 5;
  float fractal_lacunarity = 2.0f;
  float fractal_gain = 0.5f;
  float fractal_weighted_strength = 0.0f;
  float fractal_ping_pong_strength = 2.0f;
  NoiseCellularDistance cellular_distance_function = NoiseCellularDistance::Euclidean;
  NoiseCellularReturn cellular_return_type = NoiseCellularReturn::Distance;
  float cellular_jitter = 1.0f;
  bool domain_warp_enabled = false;
  NoiseDomainWarpType domain_warp_type = NoiseDomainWarpType::Simplex;
  float domain_warp_amplitude = 30.0f;
  float domain_warp_frequency = 0.05f;
  NoiseDomainWarpFractalType domain_warp_fractal_type = NoiseDomainWarpFractalType::Progressive;
  int domain_warp_fractal_octaves = 5;
  float domain_warp_fractal_lacunarity = 6.0f;
  float domain_warp_fractal_gain = 0.5f;

  bool is_valid() const {
    const std::array<double, 13> values{
        frequency,
        offset.x,
        offset.y,
        offset.z,
        fractal_lacunarity,
        fractal_gain,
        fractal_weighted_strength,
        fractal_ping_pong_strength,
        cellular_jitter,
        domain_warp_amplitude,
        domain_warp_frequency,
        domain_warp_fractal_lacunarity,
        domain_warp_fractal_gain,
    };
    return std::ranges::all_of(values, [](double value) { return std::isfinite(value); });
  }
};

// Defaults mirror the native ridge-grid profile. Use make_terrain_settings
// from the generated catalog to construct the authoritative YAML profiles.
struct TerrainSettings {
  // 1. Base terrain
  TerrainLayout layout = TerrainLayout::HexagonalGrid;
  int grid_size = 0;
  int grid_height = 0;
  int grid_width = 0;
  float tile_diameter = 1.0f;
  int divisions = 3;
  int patch_resolution = 1;
  PolyhedronMeshStyle polyhedron_mesh_style = PolyhedronMeshStyle::Prism;
  float prism_water_height = 0.0f;
  float prism_plain_height = 0.02f;
  float prism_hill_height = 0.07f;
  float prism_mountain_height = 0.15f;
  std::vector<int> excluded_tile_ids;
  bool clipped = false;
  bool frame_enabled = false;
  float frame_offset = 0.0f;
  BiomeThresholds biome_thresholds;
  BiomeElevationRange biome_elevation_range;
  std::optional<TerrainNoiseSettings> biome_noise;
  std::optional<TerrainNoiseSettings> plain_hill_noise;
  std::optional<TerrainNoiseSettings> ridge_noise;
  float plain_hill_gain = 0.1f;
  float hill_level_ratio = 0.7f;
  float compression_factor = 0.1f;
  RidgeConfig ridge;

  // 3–4. Temperature and atmosphere
  bool climate_enabled = false;
  ClimateSamplingSettings climate_sampling;
  float elevation_cooling = 0.0f;
  bool latitude_moisture = false;
  float moisture_gradient_irregularity = 0.0f;

  // 6–7. Basins and channels
  float marsh_runoff_threshold = 6.0f;
  float lake_runoff_threshold = 20.0f;
  float channel_runoff_threshold = 2.0f;
  float river_density = 1.0f;
  float river_length = 1.0f;

  // 8–9. Local moisture and land cover
  float river_moisture_boost = 0.0f;
  float shore_moisture_boost = 0.0f;
  ClimateThresholds climate_thresholds;
  bool restrict_tundra_neighbors = false;

  // 10. Climate relief
  float river_width_scale = 0.8f;
  bool hex_edge_rivers = false;
  float dune_height = 0.0f;
  float tundra_height = 0.0f;
  float dune_direction_degrees = 0.0f;
  bool continuous_dunes = false;

  // 11. Rendering and vegetation
  bool smooth_normals = false;
  bool render_rivers = false;
  bool shore_banks_enabled = false;
  bool climate_surface_enabled = false;
  float surface_blend_width = 0.16f;
  bool vegetation_enabled = false;
  float vegetation_density = 1.0f;

  // Checks the portable parameter constraints, including legacy zero layout
  // dimensions before initialization. Generation readiness is a separate concern.
  bool is_valid() const {
    const std::array values{
        tile_diameter,
        prism_water_height,
        prism_plain_height,
        prism_hill_height,
        prism_mountain_height,
        frame_offset,
        plain_hill_gain,
        hill_level_ratio,
        compression_factor,
        ridge.variation_min_bound,
        ridge.variation_max_bound,
        ridge.top_ridge_offset,
        ridge.bottom_ridge_offset,
        elevation_cooling,
        moisture_gradient_irregularity,
        marsh_runoff_threshold,
        lake_runoff_threshold,
        channel_runoff_threshold,
        river_density,
        river_length,
        river_moisture_boost,
        shore_moisture_boost,
        river_width_scale,
        dune_height,
        tundra_height,
        dune_direction_degrees,
        surface_blend_width,
        vegetation_density,
    };
    if (!std::ranges::all_of(values, [](float value) { return std::isfinite(value); })) {
      return false;
    }

    const auto within = [](float value, float minimum, float maximum) { return minimum <= value && value <= maximum; };
    const bool elevation_range_valid =
        (biome_elevation_range.min == 0.0f && biome_elevation_range.max == 0.0f) || biome_elevation_range.is_valid();
    const bool noise_valid = (!biome_noise || biome_noise->is_valid()) &&
                             (!plain_hill_noise || plain_hill_noise->is_valid()) &&
                             (!ridge_noise || ridge_noise->is_valid());
    return grid_size >= 0 && grid_height >= 0 && grid_width >= 0 && divisions >= 1 && tile_diameter >= 0.0f &&
           frame_offset >= 0.0f && biome_thresholds.is_valid() && elevation_range_valid && noise_valid &&
           ridge.variation_min_bound <= ridge.variation_max_bound && climate_sampling.is_valid() &&
           climate_thresholds.is_valid() && elevation_cooling >= 0.0f &&
           within(moisture_gradient_irregularity, 0.0f, 1.0f) && marsh_runoff_threshold >= 0.0f &&
           marsh_runoff_threshold <= lake_runoff_threshold && channel_runoff_threshold >= 0.0f &&
           within(river_density, 0.25f, 4.0f) && within(river_length, 0.25f, 4.0f) &&
           within(river_moisture_boost, 0.0f, 1.0f) && within(shore_moisture_boost, 0.0f, 1.0f) &&
           within(river_width_scale, 0.5f, 4.0f) && within(dune_height, 0.0f, 0.3f) &&
           within(tundra_height, 0.0f, 0.3f) && surface_blend_width >= 0.0f;
  }
};

using AssetReference = std::optional<std::string>;
using AssetMap = std::map<std::string, AssetReference>;

// The selected adapter supplies concrete resource identifiers separately
// from TerrainSettings and TerrainState. These types carry no engine objects.
struct TerrainAdapterSettings {
  AssetReference shader;
  AssetMap biome_textures{{"plain", {}}, {"hill", {}}, {"mountain", {}}, {"water", {}}};
  AssetMap surface_profiles;
  AssetMap vegetation_assets{{"palm", {}}, {"grass", {}}, {"spruce", {}}, {"shrub", {}},
                             {"broadleaf", {}}, {"acacia", {}}, {"cactus", {}}, {"pine", {}},
                             {"sedge", {}}, {"birch", {}}};
};

}  // namespace sota
