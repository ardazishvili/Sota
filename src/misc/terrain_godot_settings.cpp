#include "misc/terrain_godot_settings.h"

namespace sota {

std::optional<TerrainNoiseSettings> read_terrain_noise_settings(const Ref<FastNoiseLite>& noise) {
  if (noise.is_null()) {
    return std::nullopt;
  }
  TerrainNoiseSettings settings;
  // Godot and the portable enums use the same ordinal order for all of these
  // choices. Keep explicit native names for the algorithm mapping.
  switch (noise->get_noise_type()) {
    case FastNoiseLite::TYPE_SIMPLEX: settings.algorithm = NoiseAlgorithm::Simplex; break;
    case FastNoiseLite::TYPE_SIMPLEX_SMOOTH: settings.algorithm = NoiseAlgorithm::SimplexSmooth; break;
    case FastNoiseLite::TYPE_CELLULAR: settings.algorithm = NoiseAlgorithm::Cellular; break;
    case FastNoiseLite::TYPE_PERLIN: settings.algorithm = NoiseAlgorithm::Perlin; break;
    case FastNoiseLite::TYPE_VALUE_CUBIC: settings.algorithm = NoiseAlgorithm::ValueCubic; break;
    case FastNoiseLite::TYPE_VALUE: settings.algorithm = NoiseAlgorithm::Value; break;
  }
  settings.seed = noise->get_seed();
  settings.frequency = noise->get_frequency();
  const auto offset = noise->get_offset();
  settings.offset = {offset.x, offset.y, offset.z};
  settings.fractal_type = static_cast<NoiseFractalType>(noise->get_fractal_type());
  settings.fractal_octaves = noise->get_fractal_octaves();
  settings.fractal_lacunarity = noise->get_fractal_lacunarity();
  settings.fractal_gain = noise->get_fractal_gain();
  settings.fractal_weighted_strength = noise->get_fractal_weighted_strength();
  settings.fractal_ping_pong_strength = noise->get_fractal_ping_pong_strength();
  settings.cellular_distance_function = static_cast<NoiseCellularDistance>(noise->get_cellular_distance_function());
  settings.cellular_return_type = static_cast<NoiseCellularReturn>(noise->get_cellular_return_type());
  settings.cellular_jitter = noise->get_cellular_jitter();
  settings.domain_warp_enabled = noise->is_domain_warp_enabled();
  settings.domain_warp_type = static_cast<NoiseDomainWarpType>(noise->get_domain_warp_type());
  settings.domain_warp_amplitude = noise->get_domain_warp_amplitude();
  settings.domain_warp_frequency = noise->get_domain_warp_frequency();
  settings.domain_warp_fractal_type = static_cast<NoiseDomainWarpFractalType>(noise->get_domain_warp_fractal_type());
  settings.domain_warp_fractal_octaves = noise->get_domain_warp_fractal_octaves();
  settings.domain_warp_fractal_lacunarity = noise->get_domain_warp_fractal_lacunarity();
  settings.domain_warp_fractal_gain = noise->get_domain_warp_fractal_gain();
  return settings;
}


}  // namespace sota
