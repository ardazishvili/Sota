#include "hex_mesh.h"

#include <cmath>   // for sqrt
#include <memory>  // for make_unique
#include <vector>  // for vector

#include "core/mesh.h"           // for SotaMesh, Tess...
#include "core/utils.h"          // for radius, small_...
#include "misc/types.h"          // for ClipOptions
#include "primitives/edge.h"     // for Edge
#include "primitives/hexagon.h"  // for Hexagon, make_...
#include "primitives/polygon.h"  // for RegularPolygon
#include "tal/arrays.h"          // for Vector3Array
#include "tal/godot_core.h"      // for D_METHOD, ClassDB
#include "tal/reference.h"       // for Ref
#include "tal/vector2.h"         // for Vector2
#include "tal/vector3.h"         // for Vector3

namespace sota {

SimpleMesh::SimpleMesh(Hexagon hex, HexMeshParams params)
    : _hex_mesh(Ref<RegularHexMesh>(memnew(RegularHexMesh(hex, params)))) {
  _hex_mesh->init();
}

int SimpleMesh::get_id() { return _hex_mesh->get_id(); }

HexMeshBase::HexMeshBase() : SotaMesh(std::make_unique<Hexagon>(make_unit_hexagon())) {}

RegularHexMesh::RegularHexMesh() {
  init();  // for init in godot
}

RegularHexMesh::RegularHexMesh(Hexagon hex, HexMeshParams params) : HexMeshBase(hex, params) {
  const auto corners = hex.points();
  _diameter = corners[0].distance_to(corners[3]);
}

HexMeshBase::HexMeshBase(Hexagon hex, HexMeshParams params)
    : SotaMesh(std::make_unique<Hexagon>(hex)),
      _frame_state(params._frame_state),
      _frame_offset(params._frame_offset),
      _clip_options(params._clip_options) {
  _id = params._id;
  set_material(params._material);
  _divisions = params._divisions;
  _tesselation_mode = params._tesselation_mode;
  _orientation = params._orientation;
}

void HexMeshBase::init_impl() {
  if (_tesselation_mode == TesselationMode::Iterative) {
    calculate_vertices_iteration();
    if (_frame_state) {
      add_frame();
    }
  } else if (_tesselation_mode == TesselationMode::Recursive) {
    calculate_vertices_recursion();
  }
  recalculate_all_except_vertices();
}

void HexMeshBase::_bind_methods() {
  ClassDB::bind_method(D_METHOD("get_id"), &HexMeshBase::get_id);
}

void RegularHexMesh::_bind_methods() {
  ClassDB::bind_method(D_METHOD("get_diameter"), &RegularHexMesh::get_diameter);
  ClassDB::bind_method(D_METHOD("set_diameter", "p_diameter"), &RegularHexMesh::set_diameter);
  ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "diameter"), "set_diameter", "get_diameter");
}

void HexMeshBase::add_frame() {
  for (int i = 0; i < 6; ++i) {
    auto corner_points = _base_ngon->points();
    add_face_to_base_edge(Edge{.a = corner_points[i], .b = corner_points[(i + 1) % 6]}, -_frame_offset);
  }
}

void RegularHexMesh::set_diameter(const float p_diameter) {
  _diameter = p_diameter > 0 ? p_diameter : 0;
  _base_ngon = std::make_unique<Hexagon>(make_hexagon_at_position(_base_ngon->center(), _diameter));
  init();
}

float RegularHexMesh::get_diameter() const { return _diameter; }

void HexMeshBase::z_clip(float boundary, float half_z_step) {
  const float center_z = _base_ngon->center().z;
  Vector3Array filtered;
  int n = vertices_.size();
  for (int i = 0; i < n; i += 3) {
    Vector3 p0 = vertices_[i];
    Vector3 p1 = vertices_[i + 1];
    Vector3 p2 = vertices_[i + 2];
    int vertices_to_fix = 0;
    Vector3* to_fix;
    if (boundary > 0) {
      if (p0.z - center_z > (boundary + EPSILON)) {
        ++vertices_to_fix;
        to_fix = &p0;
      }
      if (p1.z - center_z > (boundary + EPSILON)) {
        ++vertices_to_fix;
        to_fix = &p1;
      }
      if (p2.z - center_z > (boundary + EPSILON)) {
        ++vertices_to_fix;
        to_fix = &p2;
      }
    } else {
      if (p0.z - center_z < (boundary - EPSILON)) {
        ++vertices_to_fix;
        to_fix = &p0;
      }
      if (p1.z - center_z < (boundary - EPSILON)) {
        ++vertices_to_fix;
        to_fix = &p1;
      }
      if (p2.z - center_z < (boundary - EPSILON)) {
        ++vertices_to_fix;
        to_fix = &p2;
      }
    }

    if (vertices_to_fix > 1) {
      // don't add vertices of triangle to filtered
      continue;
    } else if (vertices_to_fix == 1) {
      // just 1 vertex, fix it
      if (boundary > 0) {
        to_fix->z -= half_z_step;
      } else {
        to_fix->z += half_z_step;
      }
    }
    filtered.append_array({p0, p1, p2});
  }
  vertices_ = filtered;
}

void HexMeshBase::calculate_vertices_recursion() {
  vertices_.clear();
  auto corner_points = _base_ngon->points();
  Vector3 c = (corner_points[0] + corner_points[3]) / 2;
  for (int i = 0; i < 6; ++i) {
    tesselate_into_triangles(corner_points[i], corner_points[(i + 1) % 6], c, _divisions);
  }
  return;
}

void HexMeshBase::calculate_vertices_iteration() {
  vertices_.clear();

  auto corner_points = _base_ngon->points();
  auto center = _base_ngon->center();
  auto normal = _base_ngon->normal();

  Vector3 pivot = corner_points[2];
  unsigned int triangles_count = _divisions * 2 + (_divisions * 2 - 1);
  float d0_step = (pivot - center).length() / _divisions;
  float d1_step = d0_step * std::sqrt(3) / 2;

  Vector3 direction0 = (center - pivot).normalized();
  Vector3 direction1 = direction0.cross(normal).normalized();

  Vector3 d0_inc = d0_step * direction0;
  Vector3 d1_inc = d1_step * direction1;
  Vector3 half_d0_inc = d0_inc / 2;

  Vector3 start_point_even = pivot;
  Vector3 start_point_odd = pivot + half_d0_inc + d1_inc;

  for (int layer = 0; layer < _divisions; ++layer, triangles_count -= 2) {
    Vector3 point_even = start_point_even + (layer * half_d0_inc) + (layer * d1_inc);
    Vector3 point_odd = start_point_odd + (layer * half_d0_inc) + (layer * d1_inc);
    for (unsigned int i = 0; i < triangles_count; ++i) {
      if (is_odd(i)) {
        vertices_.push_back(point_odd);
        vertices_.push_back(point_odd + half_d0_inc - d1_inc);
        vertices_.push_back(point_odd + d0_inc);

        point_odd += d0_inc;

      } else {
        vertices_.push_back(point_even);
        vertices_.push_back(point_even + d0_inc);
        vertices_.push_back(point_even + half_d0_inc + d1_inc);

        point_even += d0_inc;
      }
    }
  }

  if (_clip_options.down || _clip_options.up) {
    const float half_radius = radius(corner_points[0].distance_to(corner_points[3])) / 2;
    z_clip(_clip_options.down ? -half_radius : half_radius, half_radius / _divisions);
  }

  if (_clip_options.left) {
    return;
  }

  Vector3Array copy = vertices_;
  int n = vertices_.size();

  auto reflected = [center, direction0](Vector3 v) -> Vector3 { return (v - center).reflect(direction0) + center; };

  if (_clip_options.right) {
    vertices_.clear();
  }
  for (int i = 0; i < n; i += 3) {
    Vector3 p0 = reflected(copy[i]);
    Vector3 p1 = reflected(copy[i + 1]);
    Vector3 p2 = reflected(copy[i + 2]);
    vertices_.append_array({p0, p2, p1});
  }
}

void HexMeshBase::calculate_tex_uv1() {
  tex_uv1_.clear();

  auto corner_points = _base_ngon->points();

  Vector3 c = (corner_points[0] + corner_points[3]) / 2;
  float diameter = corner_points[0].distance_to(corner_points[3]);
  float R = radius(diameter);
  float r = small_radius(diameter);
  Vector3 direction0 = (corner_points[3] - corner_points[0]).normalized();
  Vector3 direction1 = direction0.cross(get_base_normal_direction(c));

  Vector3 p0 = c - direction1 * r - direction0 * R;
  Vector3 p1 = c - direction1 * r + direction0 * R;
  Vector3 p2 = c + direction1 * r - direction0 * R;

  Vector3 r_line = (p2 - p0).normalized();
  Vector3 R_line = (p1 - p0).normalized();

  auto tex_coord_mapper = [R, r, r_line, R_line, p0](Vector3 v) -> Vector2 {
    Vector3 v_rel_p0 = v - p0;
    return {r_line.dot(v_rel_p0) / (2 * r), R_line.dot(v_rel_p0) / (2 * R)};
  };
  for (const auto& v : vertices_) {
    tex_uv1_.push_back(tex_coord_mapper(v));
  }
}

}  // namespace sota
