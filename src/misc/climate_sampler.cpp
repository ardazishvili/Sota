#include "misc/climate_sampler.h"

#include <algorithm>
#include <cmath>

namespace sota {
namespace {

// Keep the two noise fields distinct while deriving both from the same user seed.
constexpr std::int32_t temperature_seed_mask = 0x5EED137;

bool valid_frequency(float frequency) {
  return std::isfinite(frequency) && frequency > 0.0f;
}

std::optional<ClimateSample> normalize_samples(float moisture, float temperature) {
  if (!std::isfinite(moisture) || !std::isfinite(temperature)) {
    return std::nullopt;
  }
  return ClimateSample{std::clamp((moisture + 1.0f) * 0.5f, 0.0f, 1.0f),
                       std::clamp((temperature + 1.0f) * 0.5f, 0.0f, 1.0f)};
}

}  // namespace

bool ClimateSamplingSettings::is_valid() const {
  return valid_frequency(moisture_frequency) && valid_frequency(temperature_frequency);
}

ClimateSampler::ClimateSampler(const ClimateSamplingSettings& settings) {
  if (!settings.is_valid()) {
    return;
  }
  _moisture.instantiate();
  _moisture->set_seed(settings.seed);
  _moisture->set_frequency(settings.moisture_frequency);
  _temperature.instantiate();
  _temperature->set_seed(settings.seed ^ temperature_seed_mask);
  _temperature->set_frequency(settings.temperature_frequency);
}

std::optional<ClimateSample> ClimateSampler::sample_grid(Vector3 center) const {
  if (_moisture.is_null() || !std::isfinite(center.x) || !std::isfinite(center.z)) {
    return std::nullopt;
  }
  return normalize_samples(_moisture->get_noise_2d(center.x, center.z),
                           _temperature->get_noise_2d(center.x, center.z));
}

std::optional<ClimateSample> ClimateSampler::sample_polyhedron(Vector3 center) const {
  if (_moisture.is_null() || !center.is_finite()) {
    return std::nullopt;
  }
  return normalize_samples(_moisture->get_noise_3dv(center), _temperature->get_noise_3dv(center));
}

}  // namespace sota
