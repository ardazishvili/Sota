#pragma once

#include "ridge_impl/river_mesh.h"
#include "tal/node.h"
#include "tal/path3d.h"
#include "tal/reference.h"
#include "tal/vector3.h"
#include "tal/wrapped.h"

namespace sota {


class River : public Path3D {
  GDCLASS(River, Path3D);

 public:
  River();

  void set_terrain_path(const NodePath& path);
  NodePath get_terrain_path() const;
  Node3D* get_terrain() const;
  Ref<Curve3D> get_channel() const;
  Array get_channel_samples() const;
  void set_downstream_join(float position);
  float get_downstream_join() const;
  void set_inlet_width(float width);
  float get_inlet_width() const;
  void set_outlet_width(float width);
  float get_outlet_width() const;
  void set_width_profile(const Ref<Curve>& profile);
  Ref<Curve> get_width_profile() const;
  void set_open_outlet(bool enabled);
  bool get_open_outlet() const;
  void set_follow_hex_edges(bool enabled);
  bool get_follow_hex_edges() const;
  void set_conform_to_terrain(bool enabled);
  bool get_conform_to_terrain() const;
  void refresh_channel();

 protected:
  static void _bind_methods();
  void _notification(int what);

 private:
  NodePath _terrain_path;
  Ref<Curve> _width_profile;
  Ref<Curve3D> _channel;
  Vector3Array _channel_points;
  FloatArray _channel_widths;
  float _join_position = 0.5f;
  float _inlet_width = 0.22f;
  float _outlet_width = 0.38f;
  bool _open_outlet = false;
  bool _align_to_hex_edges = true;
  bool _conform_to_terrain = false;
  bool _refresh_pending = false;
  RiverMesh* _water = nullptr;

  River* downstream_river() const;
  bool conforms_to_terrain() const;
  void _queue_refresh();
  void _refresh_terrain_projection();
  Ref<Curve3D> _snap_channel_to_hex_edges(const Ref<Curve3D>& guide) const;
  Ref<Curve3D> _route_around_mountains(const Ref<Curve3D>& guide, float clearance) const;
  void _clip_open_outlet(const Vector3& outlet);
  void _project_channel_to_terrain();
};

}  // namespace sota
