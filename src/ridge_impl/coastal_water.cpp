#include "ridge_impl/coastal_water.h"

#include <numbers>

#include "ridge_impl/coastal_surface.h"
#include "ridge_impl/sota_shoreline.h"
#include "tal/mesh_arrays.h"
#include "tal/random_number_generator.h"
#include "tal/vector2.h"

namespace sota {
namespace {

Ref<ArrayMesh> triangle_mesh(const Array& arrays) {
  Ref<ArrayMesh> mesh;
  mesh.instantiate();
  mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
  return mesh;
}

Array build_seabed(const Ref<CoastalSurface>& surface, const Array& arrays, const IntArray& sources, int64_t seed,
                   Vector3& phase) {
  phase = Vector3();
  Vector2 shift;
  double width = 1.0;
  double ridge_shift = 0.0;
  if (seed != 202) {
    Ref<RandomNumberGenerator> rng;
    rng.instantiate();
    rng->set_seed(seed);
    // Keep the draw order stable across compilers and both Godot builds.
    phase.x = rng->randf();
    phase.y = rng->randf();
    phase.z = rng->randf();
    phase *= 2 * std::numbers::pi;
    shift.x = rng->randf_range(-0.74, 0.74);
    shift.y = rng->randf_range(-0.59, 0.59);
    width = rng->randf_range(0.75, 1.27);
    ridge_shift = rng->randf_range(-0.43, 0.43);
  }
  return surface->seabed(arrays, sources, seed, phase, shift, width, ridge_shift);
}

}  // namespace

void CoastalWater::_bind_methods() {
  ClassDB::bind_method(D_METHOD("setup", "vertices", "divisions"), &CoastalWater::setup);
  ClassDB::bind_method(D_METHOD("update", "profile", "seed"), &CoastalWater::update);
}

Vector3Array CoastalWater::setup(const Vector3Array& vertices, int divisions) {
  this->divisions = divisions;
  fan = SotaShoreline::water_fan(vertices, divisions);
  arrays.clear();
  sources.clear();
  nearshore.clear();
  ocean.unref();
  seafloor.unref();
  return fan;
}

Dictionary CoastalWater::update(const Ref<CoastalProfile>& profile, int64_t seed) {
  ERR_FAIL_COND_V(fan.is_empty() || profile.is_null(), Dictionary());
  const bool moved = seafloor.is_null() || profile != cached_profile || outline_revision != profile->outline_version();
  const bool rebuild = moved || seed != this->seed;
  if (rebuild) {
    Ref<CoastalSurface> surface;
    surface.instantiate();
    if (moved) {
      const auto deformed = SotaShoreline::deform(fan, profile->targets());
      const auto vertices = SotaShoreline::water_rings(deformed, divisions);
      const auto outline = surface->water(vertices, profile->curves());
      ERR_FAIL_COND_V(outline.is_empty(), Dictionary());
      arrays = outline["arrays"];
      sources = outline["sources"];
      nearshore = outline["nearshore"];
    }
    const auto bottom = build_seabed(surface, arrays, sources, seed, phase);
    ERR_FAIL_COND_V(bottom.is_empty(), Dictionary());
    arrays[Mesh::ARRAY_TEX_UV2] = bottom[Mesh::ARRAY_TEX_UV2];
    arrays[Mesh::ARRAY_COLOR] = bottom[Mesh::ARRAY_COLOR];
    seafloor = triangle_mesh(bottom);
    cached_profile = profile;
    outline_revision = profile->outline_version();
    this->seed = seed;
  }

  // A new cliff profile only changes the ocean's rock weights. The seabed
  // retains its depth and the nearshore lookup survives independent seed edits.
  Vector2Array weights = arrays[Mesh::ARRAY_TEX_UV2];
  bool changed = rebuild;
  const Array shores = (rebuild || revision != profile->version()) ? nearshore.keys() : Array();
  revision = profile->version();
  for (int i = 0; i < shores.size(); ++i) {
    const Vector2 point = shores[i];
    const auto rock = profile->shore(point).y;
    const Array indices = nearshore[point];
    for (int j = 0; j < indices.size(); ++j) {
      const int index = indices[j];
      if (weights[index].x == rock) continue;
      weights.set(index, Vector2(rock, weights[index].y));
      changed = true;
    }
  }
  if (changed) {
    arrays[Mesh::ARRAY_TEX_UV2] = weights;
    ocean = triangle_mesh(arrays);
  }

  Dictionary result;
  result["arrays"] = arrays.duplicate();
  result["sources"] = sources;
  result["ocean"] = ocean;
  result["seafloor"] = seafloor;
  result["phase"] = phase;
  return result;
}

}  // namespace sota
