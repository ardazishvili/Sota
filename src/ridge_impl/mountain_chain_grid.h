#pragma once

#include "core/hex_grid.h"
#include "tal/image.h"
#include "tal/material.h"
#include "tal/path3d.h"
#include "tal/resource.h"

namespace sota {

class River;

/// Authored mountain ranges on a hex grid. Layout and model data live in scene resources.
class MountainChainGrid : public HexagonalHexGrid {
  GDCLASS(MountainChainGrid, HexagonalHexGrid)

 public:
  void reshape();
  Ref<Resource> get_layout() const { return _layout; }
  void set_layout(const Ref<Resource>& value) { update(_layout, value); }
  Ref<Resource> get_models() const { return _models; }
  void set_models(const Ref<Resource>& value);
  Ref<ShaderMaterial> get_terrain_material() const { return _terrain_material; }
  void set_terrain_material(const Ref<ShaderMaterial>& value);
  NodePath get_river() const { return _river; }
  void set_river(const NodePath& value);
  NodePath get_settlement() const { return _settlement; }
  void set_settlement(const NodePath& value) { update(_settlement, value); }
  int get_shape() const { return _shape; }
  void set_shape(int value) { update(_shape, value); }
  double get_height() const { return _height; }
  void set_height(double value) { update(_height, value); }
  double get_width() const { return _width; }
  void set_width(double value) { update(_width, value); }
  int get_connection() const { return _connection; }
  void set_connection(int value) { update(_connection, value); }
  double get_crest_rounding() const { return _crest_rounding; }
  void set_crest_rounding(double value) { update(_crest_rounding, value); }
  double get_erosion() const { return _erosion; }
  void set_erosion(double value) { update(_erosion, value); }
  double get_gully_density() const { return _gully_density; }
  void set_gully_density(double value) { update(_gully_density, value); }
  int get_gully_width() const { return _gully_width; }
  void set_gully_width(int value) { update(_gully_width, value); }
  float get_snow_coverage() const { return _snow_coverage; }
  void set_snow_coverage(float value);

 protected:
  static void _bind_methods();
  void _notification(int what);
  void init() override;

 private:
  template <typename T>
  void update(T& field, const T& value) {
    if (field == value) return;
    field = value;
    request_reshape();
  }

  void request_reshape();
  void queue_reshape();
  std::vector<River*> channels() const;
  void watch_channels(bool enable);

  Ref<Resource> _layout;
  Ref<Resource> _models;
  Ref<ShaderMaterial> _terrain_material;
  NodePath _river;
  NodePath _settlement;
  int _shape = 0;
  double _height = 0.48;
  double _width = 1.0;
  int _connection = 0;
  double _crest_rounding = 0.20;
  double _erosion = 0.5;
  double _gully_density = 0.8;
  int _gully_width = 6;
  float _snow_coverage = 0.0f;
  bool _ready_for_updates = false;
  bool _pending = false;
  Ref<ShaderMaterial> _ground;
  Ref<ImageTexture> _cover;
};

}  // namespace sota
