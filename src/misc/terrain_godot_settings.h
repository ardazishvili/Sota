#pragma once

#include "tal/noise.h"
#include "tal/reference.h"
#include "terrain/terrain_settings.h"

namespace sota {

std::optional<TerrainNoiseSettings> read_terrain_noise_settings(const Ref<FastNoiseLite>& noise);

template <typename Resource>
AssetReference terrain_asset_reference(const Ref<Resource>& resource) {
  if (resource.is_null() || resource->get_path().is_empty()) {
    return std::nullopt;
  }
  return std::string(resource->get_path().utf8().get_data());
}

}  // namespace sota
