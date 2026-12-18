#include "ridge_impl/river_mesh.h"

#include <algorithm>
#include <cmath>

#include "tal/color.h"
#include "tal/godot_core.h"
#include "tal/material.h"
#include "tal/vector3.h"

#ifdef SOTA_GDEXTENSION
#include "godot_cpp/classes/array_mesh.hpp"
#include "godot_cpp/classes/standard_material3d.hpp"
#include "godot_cpp/classes/texture2d.hpp"
using godot::ArrayMesh;
using godot::BaseMaterial3D;
using godot::Mesh;
using godot::StandardMaterial3D;
using godot::Texture2D;
#else
#include "scene/resources/mesh.h"
#endif

namespace sota {
namespace {

const Vector3 plane_up(0, 1, 0);
const Color river_color(0.08f, 0.38f, 0.78f);

void append_surface(ArrayMesh& mesh, Mesh::PrimitiveType primitive, const Vector3Array& points,
                    const Color& color, const Ref<Texture2D>& texture = {}, bool radial = false,
                    bool channel = false) {
  if (points.is_empty()) {
    return;
  }

  Ref<StandardMaterial3D> material;
  material.instantiate();
  if (texture.is_valid()) {
    material->set_flag(BaseMaterial3D::FLAG_UV1_USE_TRIPLANAR, radial);
    material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, texture);
    material->set_roughness(1.0f);
  } else {
    material->set_albedo(color);
    material->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
  }
  material->set_cull_mode(BaseMaterial3D::CULL_DISABLED);

  Array arrays;
  arrays.resize(Mesh::ARRAY_MAX);
  arrays[Mesh::ARRAY_VERTEX] = points;
  if (texture.is_valid() || primitive == Mesh::PRIMITIVE_TRIANGLE_STRIP || channel) {
    Vector3Array normals;
    Vector2Array uv;
    normals.resize(points.size());
    if (!radial) {
      uv.resize(points.size());
    }
    for (int i = 0; i < points.size(); ++i) {
      const auto point = points[i];
      normals.set(i, radial && point.is_finite() ? point.normalized() : plane_up);
      if (!radial) {
        uv.set(i, {point.x, point.z});
      }
    }
    arrays[Mesh::ARRAY_NORMAL] = normals;
    if (!radial) {
      arrays[Mesh::ARRAY_TEX_UV] = uv;
    }
  }
  mesh.add_surface_from_arrays(primitive, arrays);
  mesh.surface_set_material(mesh.get_surface_count() - 1, material);
}

}  // namespace

RiverMesh::RiverMesh() {
  set_cast_shadows_setting(SHADOW_CASTING_SETTING_OFF);
}

void RiverMesh::_bind_methods() {
  ClassDB::bind_method(D_METHOD("set_channel", "centerline", "widths"), &RiverMesh::set_channel);
}

void RiverMesh::set_channel(const Vector3Array& centerline, const FloatArray& widths) {
  set_braided_channel(centerline, widths, {}, {});
}

void RiverMesh::set_braided_channel(const Vector3Array& centerline, const FloatArray& widths, const FloatArray& gaps,
                                    const FloatArray& gap_offsets) {
  const int count = centerline.size();
  ERR_FAIL_COND_MSG(widths.size() != count, "Specify one river width per centerline point.");
  ERR_FAIL_COND_MSG(!gaps.is_empty() && gaps.size() != count, "Specify one island width per centerline point.");
  ERR_FAIL_COND_MSG(gap_offsets.size() != gaps.size(), "Specify one lateral offset per island width.");
  if (count < 2) {
    set_mesh({});
    return;
  }

  Vector3Array directions;
  directions.resize(count - 1);
  for (int i = 0; i < count; ++i) {
    ERR_FAIL_COND_MSG(!centerline[i].is_finite() || !std::isfinite(widths[i]) || widths[i] <= 0.0f,
                      "River positions and widths must be finite, and widths must be positive.");
    if (i > 0) {
      const auto step = (centerline[i] - centerline[i - 1]).slide(plane_up);
      ERR_FAIL_COND_MSG(step.is_zero_approx(), "Consecutive river points must differ in XZ.");
      directions.set(i - 1, step.normalized());
    }
  }

  Vector3Array vertices;
  Vector3Array second_bank;
  for (int i = 0; i < count; ++i) {
    const auto incoming = directions[std::max(0, i - 1)];
    const auto outgoing = directions[std::min(count - 2, i)];
    auto tangent = incoming + outgoing;
    if (tangent.is_zero_approx()) {
      tangent = outgoing;
    }
    const auto offset = tangent.normalized().cross(plane_up) * (widths[i] * 0.5f);
    vertices.push_back(centerline[i] - offset);
    if (gaps.is_empty()) {
      vertices.push_back(centerline[i] + offset);
    } else {
      // The dry island tapers to zero at the split and rejoin. Move it off
      // center to give the two branches different widths.
      const auto gap = std::clamp(gaps[i], 0.0f, 0.6f);
      const auto shift = offset * std::clamp(gap_offsets[i], gap - 0.9f, 0.9f - gap);
      vertices.push_back(centerline[i] + shift - offset * gap);
      second_bank.push_back(centerline[i] + shift + offset * gap);
      second_bank.push_back(centerline[i] + offset);
    }
  }
  if (!second_bank.is_empty()) {
    // Degenerate triangles connect the two strips without covering the islands.
    vertices.push_back(vertices[vertices.size() - 1]);
    vertices.push_back(second_bank[0]);
    for (int i = 0; i < second_bank.size(); ++i) vertices.push_back(second_bank[i]);
  }

  Ref<ArrayMesh> channel_mesh;
  channel_mesh.instantiate();
  append_surface(*channel_mesh.ptr(), Mesh::PRIMITIVE_TRIANGLE_STRIP, vertices, river_color);
  set_mesh(channel_mesh);
}

void RiverMesh::set_channel_triangles(const Vector3Array& vertices) {
  Ref<Mesh> source = get_mesh();
  Ref<ArrayMesh> channel_mesh;
  channel_mesh.instantiate();
  append_surface(*channel_mesh.ptr(), Mesh::PRIMITIVE_TRIANGLES, vertices, river_color, {}, false, true);
  if (source.is_valid() && source->get_surface_count() > 0 && channel_mesh->get_surface_count() > 0) {
    channel_mesh->surface_set_material(0, source->surface_get_material(0));
  }
  set_mesh(channel_mesh);
}

void RiverMesh::set_network(const Vector3Array& channels, const Vector3Array& lakes, const Vector3Array& marshes,
                            const Ref<Texture>& water_texture, bool radial) {
  if (channels.is_empty() && lakes.is_empty() && marshes.is_empty()) {
    set_mesh({});
    return;
  }

  Ref<ArrayMesh> network_mesh;
  network_mesh.instantiate();
  const Ref<Texture2D> texture(water_texture);
  append_surface(*network_mesh.ptr(), Mesh::PRIMITIVE_TRIANGLES, channels, river_color, texture, radial);
  append_surface(*network_mesh.ptr(), Mesh::PRIMITIVE_TRIANGLES, lakes, Color(0.067f, 0.337f, 0.812f), texture, radial);
  append_surface(*network_mesh.ptr(), Mesh::PRIMITIVE_TRIANGLES, marshes, Color(0.20f, 0.44f, 0.34f), {}, radial);
  set_mesh(network_mesh);
}

}  // namespace sota
