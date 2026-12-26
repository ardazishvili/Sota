#include "ridge_impl/terrain_scatter.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

#include "tal/basis.h"
#include "tal/color.h"
#include "tal/image.h"
#include "tal/random_number_generator.h"
#include "tal/tmath.h"
#include "tal/transform3d.h"
#include "tal/vector2.h"
#include "tal/vector2i.h"
#include "tal/vector3.h"
#include "tal/vector4.h"

namespace sota {
namespace {

enum Kind { SPRUCE, PINE, BIRCH, BROADLEAF, SHRUB, GRASS, IVORY, LAVENDER, BOULDER, OUTCROP, SCREE, LOG, STUMP, COUNT };
constexpr std::array<const char*, COUNT> names = {"SPRUCE", "PINE",  "BIRCH",    "BROADLEAF", "SHRUB",
                                                  "GRASS",  "IVORY", "LAVENDER", "BOULDER",   "OUTCROP",
                                                  "SCREE",  "LOG",   "STUMP"};
constexpr double tau = 2.0 * std::numbers::pi;
const Vector3 up(0, 1, 0);

Vector2 planar(const Vector3& point) { return Vector2(point.x, point.z); }

Ref<FastNoiseLite> patch_noise(int seed, double frequency) {
  Ref<FastNoiseLite> noise;
  noise.instantiate();
  noise->set_seed(seed);
  noise->set_frequency(frequency);
  noise->set_fractal_octaves(3);
  return noise;
}

struct Placement {
  Ref<RandomNumberGenerator> plants;
  Ref<RandomNumberGenerator> details;
  Ref<FastNoiseLite> plant_patches = patch_noise(904, 1.7);
  Ref<FastNoiseLite> detail_patches = patch_noise(467, 1.65);
  Vector2 log_center;
  double log_radius;
  std::array<Array, COUNT> groups;

  explicit Placement(const Dictionary& settings)
      : log_center(settings.get("log_center", Vector2())), log_radius(settings.get("log_radius", -1.0)) {
    const uint64_t seed = settings.get("seed", 225);
    plants.instantiate();
    details.instantiate();
    plants->set_seed(seed);
    details->set_seed(seed + 1);
  }

  Kind tree_kind(Vector2 p, double patch, double elevation) const {
    if (elevation < 0.115 && patch > 0.11) {
      return plant_patches->get_noise_2dv(p * 0.58 + Vector2(15, 2)) > 0.08 ? BIRCH : BROADLEAF;
    }
    return patch < -0.15 ? PINE : SPRUCE;
  }

  void add_plant(Kind kind, Vector3 ground, double size) {
    const double yaw = plants->randf_range(0.0, tau);
    const Vector3 scale(1.0, plants->randf_range(0.88, 1.15), 1.0);
    groups[kind].append(Transform3D(Basis(up, yaw).scaled(scale * size), ground - up * 0.004));
  }

  void place_plant(Vector2 p, Vector3 ground, double density, double bank) {
    const double elevation = ground.y;
    if (bank < 0.075 || elevation > 0.26) {
      return;
    }
    const double patch = plant_patches->get_noise_2dv(p);
    if (plants->randf() < 0.08 * density) {
      const Kind kind = tree_kind(p, patch, elevation);
      double size = plants->randf_range(0.13, 0.26) * Math::lerp(0.72, 1.0, density);
      if (kind == BIRCH || kind == BROADLEAF) {
        size *= 0.8;
      }
      add_plant(kind, ground, size);
      return;
    }

    const double edge = 4.0 * density * (1.0 - density);
    if (plants->randf() < 0.055 * edge) {
      add_plant(SHRUB, ground, plants->randf_range(0.05, 0.11));
    } else if (elevation < 0.115 && density < 0.35) {
      const double bloom = plant_patches->get_noise_2dv(p * 0.62 + Vector2(8, 24));
      if (std::abs(bloom) > 0.50 && plants->randf() < 0.085) {
        add_plant(bloom > 0.0 ? IVORY : LAVENDER, ground, plants->randf_range(0.7, 1.1));
      } else if (patch > 0.04 && plants->randf() < 0.09) {
        add_plant(GRASS, ground, plants->randf_range(0.055, 0.11));
      }
    }
  }

  void add_detail(Kind kind, Vector3 ground, double low, double high) {
    // Rejected stones and logs still consume both draws.
    double size = details->randf_range(low, high);
    const double yaw = details->randf_range(0.0, tau);
    const bool large = kind == OUTCROP || kind == BOULDER;
    if (large) {
      size *= 1.0 - Math::smoothstep(0.14, 0.235, double(ground.y));
      if (size < 0.05) {
        return;
      }
    }
    Basis basis = Basis(up, yaw).scaled(Vector3(1, 1, 1) * size);
    double depth = 0.003;
    if (large) {
      basis = basis.scaled(Vector3(1.0, 0.84, 1.0));
      depth = size * (kind == OUTCROP ? 0.15 : 0.08);
    }
    if (kind == LOG && log_radius >= 0.0 && planar(ground).distance_to(log_center) > log_radius) {
      return;
    }
    groups[kind].append(Transform3D(basis, ground - up * depth));
  }

  double place_detail(Vector3 ground, double density, double bank, double cut) {
    const double elevation = ground.y;
    if (bank < 0.035 || elevation > 0.52) {
      return 0.0;
    }
    const double patch = detail_patches->get_noise_2dv(planar(ground));
    const double roll = details->randf();
    if (elevation > 0.081) {
      const double toe = Math::smoothstep(0.081, 0.155, elevation);
      const double debris = Math::smoothstep(0.095, 0.62, patch + 0.32 * Math::smoothstep(0.0, 0.029, cut));
      const double fan = debris * toe * (1.0 - Math::smoothstep(0.23, 0.41, elevation));
      if (bank > 0.15 && roll < 0.022 * toe * Math::smoothstep(0.24, 0.56, patch)) {
        add_detail(OUTCROP, ground, 0.15, 0.26);
      } else if (roll < 0.042 * fan && bank > 0.07) {
        add_detail(BOULDER, ground, 0.065, 0.13);
      } else if (roll < 0.41 * fan) {
        add_detail(SCREE, ground, 0.026, 0.069);
      }
      return fan;
    }

    if (density > 0.12 && density < 0.55 && bank > 0.14) {
      if (roll < 0.008) {
        add_detail(LOG, ground, 0.13, 0.21);
      } else if (roll < 0.013) {
        add_detail(STUMP, ground, 0.10, 0.155);
      }
      return 0.0;
    }

    const double shore = 1.0 - Math::smoothstep(0.05, 0.15, bank);
    const double gravel = Math::smoothstep(0.49, 0.72, patch + 0.27 * shore) * (1.0 - density);
    if (roll < 0.048 * gravel && bank > 0.066) {
      add_detail(BOULDER, ground, 0.06, 0.125);
    } else if (roll < 0.20 * gravel) {
      add_detail(SCREE, ground, 0.022, 0.052);
    }
    return 0.82 * gravel;
  }
};

}  // namespace

void TerrainScatter::_bind_methods() {
  ClassDB::bind_method(D_METHOD("generate", "samples", "cuts", "noise", "diameter", "vertical_scale", "settings"),
                       &TerrainScatter::generate);
  ClassDB::bind_method(D_METHOD("filter_obstacles", "groups"), &TerrainScatter::filter_obstacles);
}

Dictionary TerrainScatter::generate(const Vector4Array& samples, const FloatArray& cuts,
                                    const Ref<FastNoiseLite>& noise, double diameter, double vertical_scale,
                                    const Dictionary& settings) const {
  const Vector2 origin = settings.get("origin", Vector2(0, -1));
  const double extent = settings.get("extent", 10.0);
  const int resolution = settings.get("resolution", 160);
  if (samples.size() != cuts.size() || noise.is_null() || diameter <= 0.0 || extent <= 0.0 || resolution <= 0) {
    return {};
  }
  const Ref<Image> field = Image::create_empty(resolution, resolution, false, Image::FORMAT_RGBA8);
  if (field.is_null()) {
    return {};
  }

  Placement placement(settings);
  const double pixels_per_unit = resolution / extent;
  for (int64_t i = 0; i < samples.size(); ++i) {
    const Vector4& sample = samples[i];
    const Vector2 p(sample.x, sample.y);
    const double elevation = sample.z;
    const double distance = sample.w;
    const double bank = 1.0 - Math::smoothstep(0.0, 0.13, std::abs(distance));
    const double grove = noise->get_noise_2dv(p * 0.58 + Vector2(17, 8));
    const double density = Math::smoothstep(0.02, 0.42, grove) * (1.0 - Math::smoothstep(0.08, 0.21, elevation));
    const Vector3 ground(p.x, elevation * vertical_scale / diameter, p.y);
    placement.place_plant(p, ground, density, distance / diameter);
    const double gravel = placement.place_detail(ground, density, distance / diameter, cuts[i]);

    // Several vertices can share a texel. The last sample in grid order wins.
    const Vector2i pixel = (p - origin) * pixels_per_unit;
    if (pixel.x >= 0 && pixel.y >= 0 && pixel.x < resolution && pixel.y < resolution) {
      field->set_pixelv(pixel, Color(bank, density, gravel, 0.0));
    }
  }

  Dictionary groups;
  for (int i = 0; i < COUNT; ++i) {
    groups[names[i]] = placement.groups[i];
  }
  Dictionary result;
  result["field"] = field;
  result["groups"] = groups;
  return result;
}

Dictionary TerrainScatter::filter_obstacles(const Dictionary& groups) const {
  std::vector<Vector2> trees;
  for (Kind kind : {SPRUCE, PINE, BIRCH, BROADLEAF}) {
    const Array transforms = groups.get(names[kind], Array());
    for (int64_t i = 0; i < transforms.size(); ++i) {
      const Transform3D tree = transforms[i];
      trees.push_back(planar(tree.origin));
    }
  }

  Dictionary result = groups.duplicate();
  for (Kind kind : {BOULDER, OUTCROP, LOG, STUMP}) {
    const Array transforms = groups.get(names[kind], Array());
    Array clear;
    for (int64_t i = 0; i < transforms.size(); ++i) {
      const Transform3D item = transforms[i];
      const Vector2 center = planar(item.origin);
      const double radius = item.basis.get_column(0).length() * 0.53;
      bool blocked = false;
      for (const Vector2 tree : trees) {
        if (center.distance_squared_to(tree) < radius * radius) {
          blocked = true;
          break;
        }
      }
      if (!blocked) {
        clear.append(item);
      }
    }
    result[names[kind]] = clear;
  }
  return result;
}

}  // namespace sota
