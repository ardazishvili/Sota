#pragma once

#include <map>  // for map
#include <memory>
#include <optional>
#include <unordered_map>  // for unordered_map
#include <utility>        // for pair
#include <vector>         // for vector

#include "core/tile_mesh.h"  // for TileMesh
#include "misc/biome_settings.h"
#include "misc/climate_overlay.h"
#include "misc/water_feature_preview.h"
#include "misc/discretizer.h"
#include "misc/polyhedron_tile.h"
#include "misc/types.h"  // for Biome
#include "primitives/polygon.h"
#include "polyhedron/polyhedron_mesh_processor.h"
#include "polyhedron/polyhedron_noise_processor.h"
#include "polyhedron/polyhedron_prism_processor.h"
#include "polyhedron/polyhedron_ridge_processor.h"
#include "primitives/hexagon.h"
#include "primitives/pentagon.h"
#include "tal/arrays.h"  // for Vector3Array
#include "tal/engine.h"
#include "tal/material.h"  // for ShaderMaterial
#include "tal/mesh.h"
#include "tal/node.h"       // for Node3D
#include "tal/noise.h"      // for FastNoiseLite
#include "tal/reference.h"  // for Ref
#include "tal/shader.h"     // for Shader
#include "tal/texture.h"    // for Texture
#include "tal/vector2.h"
#include "tal/vector3.h"    // for Vector3
#include "tal/vector3i.h"   // for Vector3i
#include "tal/wrapped.h"  // for GDCLASS
#include "terrain/terrain_snapshot_availability.h"
#include "terrain/terrain_state.h"
#include "terrain/terrain_executor.h"

namespace sota {

class RiverMesh;
class Hexagon;
class Pentagon;

class PolygonWrapper : public Node3D {
 public:
  explicit PolygonWrapper(std::unique_ptr<RegularPolygon> polygon) : _id(CNT++), _polygon(std::move(polygon)) {}
  ~PolygonWrapper() = default;
  PolygonWrapper(const PolygonWrapper& other) = delete;
  PolygonWrapper(PolygonWrapper&& other) = delete;
  PolygonWrapper& operator=(const PolygonWrapper& other) = delete;
  PolygonWrapper& operator=(PolygonWrapper&& other) = delete;

  // getters
  RegularPolygon* polygon() { return _polygon.get(); }
  Ref<TileMesh> mesh() { return _tile_mesh; }
  int id() const { return _id; }
  Biome biome() const { return _biome; }
  void set_biome(Biome biome) { _biome = biome; }

  // setters
  void set_mesh(Ref<TileMesh> tile_mesh, Node3D* parent) {
    parent->add_child(this);
    _tile_mesh = tile_mesh;
    _mesh_instance_wrapper = memnew(PolyhedronTile(_tile_mesh, this));
  }

  PolyhedronTile* tile() { return _mesh_instance_wrapper; }

 private:
  static int CNT;
  int _id;
  Biome _biome = Biome::PLAIN;
  std::unique_ptr<RegularPolygon> _polygon;

  Ref<TileMesh> _tile_mesh;
  PolyhedronTile* _mesh_instance_wrapper;
};

class Polyhedron : public Node3D {
  GDCLASS(Polyhedron, Node3D)

 public:
  Polyhedron();
  Polyhedron(const Polyhedron& other) = delete;
  Polyhedron(Polyhedron&& other) = delete;
  // copying operator= defined inside GDCLASS
  Polyhedron& operator=(Polyhedron&& rhs) = delete;

  void set_divisions(const int p_divisions);
  int get_divisions() const;

  void set_patch_resolution(const int p_patch_resolution);
  int get_patch_resolution() const;

  void set_shader(const Ref<Shader> p_shader);
  Ref<Shader> get_shader() const;

  void set_biomes_noise(const Ref<FastNoiseLite> p_biomes_noise);
  Ref<FastNoiseLite> get_biomes_noise() const;

  /// A zero vector selects local elevation bounds.
  void set_biome_settings(const Ref<BiomeSettings>& settings);
  Ref<BiomeSettings> get_biome_settings() const;

  // Copy the currently available generation results at a completed boundary.
  TerrainState get_terrain_state_snapshot() const;
  Dictionary get_terrain_snapshot_summary() const;
  Array get_terrain_execution_trace() const;
  Array get_biome_preview_tiles() const;
  Dictionary get_water_feature_preview() const;
  void set_render_rivers(bool enabled);
  bool get_render_rivers() const;

  void set_climate_settings(const Ref<ClimateSettings>& settings);
  Ref<ClimateSettings> get_climate_settings() const;
  Array get_climate_overlay() const;
  const HydrologyTerrain& hydrology_terrain() const;
  const WaterFeatures& water_features() const;
  const RiverRouting& river_routing() const;

  void set_biome_elevation_range(Vector2 range);
  Vector2 get_biome_elevation_range() const;

  // textures
  void set_plain_texture(const Ref<Texture> p_texture);
  Ref<Texture> get_plain_texture() const;

  void set_hill_texture(const Ref<Texture> p_texture);
  Ref<Texture> get_hill_texture() const;

  void set_water_texture(const Ref<Texture> p_texture);
  Ref<Texture> get_water_texture() const;

  void set_mountain_texture(const Ref<Texture> p_texture);
  Ref<Texture> get_mountain_texture() const;

 protected:
  Ref<Shader> _shader;
  Ref<FastNoiseLite> _biomes_noise;
  std::unordered_map<Biome, Ref<Texture>> _texture;

  std::vector<PolygonWrapper*> _hexagons;
  std::vector<PolygonWrapper*> _pentagons;

  BiomeElevationRange _biome_elevation_range;
  Ref<BiomeSettings> _biome_settings;
  ClimateOverlay _climate_overlay;
  void refresh_climate_overlay();
  void refresh_rendering();
  void set_generation_noise(Ref<FastNoiseLite>& field, const Ref<FastNoiseLite>& value);

  static void _bind_methods();

  virtual void configure_hexagon(PolygonWrapper& wrapper, Biome biome, int& id, Ref<ShaderMaterial> mat) = 0;
  virtual void configure_pentagon(PolygonWrapper& wrapper, Biome biome, int& id, Ref<ShaderMaterial> mat) = 0;
  virtual void process_cells() = 0;
  virtual void set_material_parameters(Ref<ShaderMaterial> mat) = 0;
  virtual void calculate_normals() = 0;
  void init();

  template <typename T>
  void process_ngons(std::vector<PolygonWrapper*>& ngons, float min_z, float max_z);

 private:
  friend class PolyhedronRidgeProcessor;
  friend class PolyhedronNoiseProcessor;
  friend class PolyhedronPrismProcessor;
  friend class TerrainValidationBridge;

  TerrainSnapshotAvailability _snapshot_availability;
  TerrainExecutor _executor;
  mutable std::optional<HydrologyTerrain> _hydrology_view;
  mutable std::optional<WaterFeatures> _water_view;
  mutable std::optional<RiverRouting> _routing_view;
  void bind_terrain_passes();
  bool execute_terrain(int maximum_stage = 11);
  bool generate_base_terrain(TerrainState& outputs);
  void generate_climate(const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings);
  bool generate_rendering(const TerrainState& inputs, TerrainState& outputs, const TerrainSettings& settings);
  void apply_rendering(const TerrainState& state);
  TerrainSettings resolved_terrain_settings() const;
  TerrainAdapterSettings resolved_adapter_settings() const;
  void sync_hydrology_views();
  int _divisions{1};
  int _patch_resolution{1};
  mutable std::map<int, std::set<int>> _neighbours_map;

  std::pair<std::vector<PolygonWrapper*>, std::vector<PolygonWrapper*>> calculate_shapes() const;

  template <typename TGON>
  std::optional<PolygonWrapper*> insert_to_polygons(Vector3 start_point, float diameter, float R, float r, int i, int j,
                                                    Vector3Array icosahedron_points, Vector3i triangle,
                                                    std::map<Vector3i, PolygonWrapper*>& polygons) const;

  void clear();

  bool _render_rivers = false;
  RiverMesh* _river_network = nullptr;
};

}  // namespace sota
