#pragma once

#if __has_include("core/object/callable_mp.h")
#include "core/object/callable_mp.h"
#else
#include "core/object/callable_method_pointer.h"
#endif

#include "core/mesh.h"
#include "misc/climate_settings.h"
#include "polyhedron/prism_polyhedron.h"
#include "ridge_impl/ridge_hex_grid.h"
#include "scene/main/scene_tree.h"
#include "scene/main/window.h"
#include "terrain/terrain_validation.h"
#include "tests/test_macros.h"

namespace sota::tests {
namespace {

class SnapshotSignalProbe : public Object {
  GDCLASS(SnapshotSignalProbe, Object)

 public:
  explicit SnapshotSignalProbe(RidgeHexGrid* grid) : _grid(grid) {}

  void on_climate_changed() {
    ++intermediate_reads;
    CHECK_FALSE(_grid->get_terrain_state_snapshot().topology);
  }

  void on_terrain_changed() {
    ++completed_reads;
    CHECK(_grid->get_terrain_state_snapshot().topology == TerrainTopology::Bounded);
  }

  int intermediate_reads = 0;
  int completed_reads = 0;

 private:
  RidgeHexGrid* _grid;
};

}  // namespace

TEST_CASE("[Sota][SceneTree] Ridge snapshots become available at completed generation boundaries") {
  auto* grid = memnew(HexagonalRidgeHexGrid);
  CHECK_FALSE(grid->get_terrain_state_snapshot().topology);
  SceneTree::get_singleton()->get_root()->add_child(grid);
  grid->generate_terrain(RidgeHexGrid::STAGE_BASE_TERRAIN);

  SnapshotSignalProbe probe(grid);
  const auto intermediate = callable_mp(&probe, &SnapshotSignalProbe::on_climate_changed);
  const auto completed = callable_mp(&probe, &SnapshotSignalProbe::on_terrain_changed);
  grid->connect("climate_overlay_changed", intermediate);
  grid->connect("biome_preview_changed", completed);

  grid->set_size(1);
  CHECK(probe.intermediate_reads > 0);
  CHECK(probe.completed_reads > 0);
  const auto snapshot = grid->get_terrain_state_snapshot();
  CHECK(snapshot.topology == TerrainTopology::Bounded);
  CHECK_FALSE(snapshot.temperature);

  IntArray exclusions;
  for (int id : {1, 2, 3, 4, 5, 7, 8}) {
    exclusions.push_back(id);
  }
  grid->set_excluded_tile_ids(exclusions);
  CHECK(grid->get_biome_preview_tiles().is_empty());
  const auto empty = grid->get_terrain_state_snapshot();
  CHECK(empty.topology == TerrainTopology::Bounded);
  REQUIRE(empty.base_geometry);
  REQUIRE(empty.base_biomes);
  REQUIRE(empty.base_hydrology);
  CHECK(empty.base_geometry->empty());
  CHECK(empty.base_biomes->empty());
  CHECK(empty.base_hydrology->empty());
  CHECK(snapshot.topology == TerrainTopology::Bounded);
  REQUIRE(snapshot.base_geometry);
  CHECK(snapshot.base_geometry->size() == 7);

  grid->disconnect("climate_overlay_changed", intermediate);
  grid->disconnect("biome_preview_changed", completed);
}

TEST_CASE("[Sota][SceneTree] Snapshot reads preserve native results and have independent lifetime") {
  auto* grid = memnew(HexagonalRidgeHexGrid);
  SceneTree::get_singleton()->get_root()->add_child(grid);
  grid->generate_terrain(RidgeHexGrid::STAGE_BASE_TERRAIN);
  grid->set_size(1);
  SnapshotSignalProbe probe(grid);
  const auto completed = callable_mp(&probe, &SnapshotSignalProbe::on_terrain_changed);
  grid->connect("biome_preview_changed", completed);
  const auto* tile = Object::cast_to<BiomeTile>(grid->get_child(0, false));
  REQUIRE(tile != nullptr);
  const auto mesh = tile->mesh();
  const auto vertices = mesh->inner_mesh()->get_vertices();
  const auto snapshot = grid->get_terrain_state_snapshot();
  const auto summary = grid->get_terrain_snapshot_summary();
  CHECK(probe.completed_reads == 0);
  CHECK(tile->mesh() == mesh);
  CHECK(mesh->inner_mesh()->get_vertices() == vertices);
  grid->disconnect("biome_preview_changed", completed);
  memdelete(grid);
  REQUIRE(snapshot.base_geometry);
  CHECK(snapshot.base_geometry->size() == 7);
  CHECK(static_cast<int>(summary["tile_count"]) == 7);
}

TEST_CASE("[Sota][SceneTree] Ridge base snapshots preserve sparse IDs and native geometry") {
  auto* grid = memnew(HexagonalRidgeHexGrid);
  SceneTree::get_singleton()->get_root()->add_child(grid);
  grid->generate_terrain(RidgeHexGrid::STAGE_BASE_TERRAIN);
  grid->set_size(1);
  IntArray exclusions;
  exclusions.push_back(4);
  grid->set_excluded_tile_ids(exclusions);

  const auto base = grid->get_terrain_state_snapshot();
  REQUIRE(base.base_geometry);
  REQUIRE(base.base_biomes);
  REQUIRE(base.base_hydrology);
  CHECK(base.topology == TerrainTopology::Bounded);
  CHECK(base.base_geometry->size() == 6);
  CHECK(base.base_biomes->size() == 6);
  CHECK(base.base_hydrology->size() == 6);
  CHECK_FALSE(base.authored_biomes);
  CHECK_FALSE(base.base_geometry->contains(4));
  for (const int id : {1, 2, 3, 5, 7, 8}) {
    CHECK(base.base_geometry->contains(id));
  }

  REQUIRE(grid->get_child_count(false) == 6);
  for (int child = 0; child < grid->get_child_count(false); ++child) {
    auto* tile = Object::cast_to<BiomeTile>(grid->get_child(child, false));
    REQUIRE(tile != nullptr);
    const int id = tile->id();
    const auto* mesh = tile->mesh()->inner_mesh();
    const auto& geometry = base.base_geometry->at(id);
    const auto vertices = mesh->get_vertices();
    const auto corners = mesh->base().points();
    REQUIRE(geometry.corners.size() == corners.size());
    CHECK(geometry.corners.size() == 6);
    for (std::size_t corner = 0; corner < corners.size(); ++corner) {
      CHECK(geometry.corners[corner].x == corners[corner].x);
      CHECK(geometry.corners[corner].y == corners[corner].y);
      CHECK(geometry.corners[corner].z == corners[corner].z);
    }
    REQUIRE(geometry.triangles.size() * 3 == static_cast<std::size_t>(vertices.size()));
    for (int index = 0; index < vertices.size(); ++index) {
      const auto& vertex = geometry.triangles[index / 3][index % 3];
      CHECK(vertex.x == vertices[index].x);
      CHECK(vertex.y == vertices[index].y);
      CHECK(vertex.z == vertices[index].z);
    }
    CHECK(base.base_biomes->at(id) == tile->biome());
    CHECK(base.base_hydrology->at(id).elevation == doctest::Approx(hydrology_elevation(*mesh)));
    for (const auto neighbour : base.base_hydrology->at(id).neighbours) {
      CHECK(base.base_geometry->contains(neighbour));
      CHECK(neighbour != 4);
    }
  }

  const auto original_triangle_count = base.base_geometry->at(8).triangles.size();
  grid->set_divisions(2);
  const auto regenerated = grid->get_terrain_state_snapshot();
  REQUIRE(regenerated.base_geometry);
  CHECK(regenerated.base_geometry->at(8).triangles.size() != original_triangle_count);
  CHECK(base.base_geometry->at(8).triangles.size() == original_triangle_count);
}

TEST_CASE("[Sota][SceneTree] Ridge snapshots preserve explicitly authored biome IDs") {
  auto* grid = memnew(HexagonalRidgeHexGrid);
  SceneTree::get_singleton()->get_root()->add_child(grid);
  grid->generate_terrain(RidgeHexGrid::STAGE_BASE_TERRAIN);
  grid->set_size(1);
  IntArray exclusions;
  exclusions.push_back(4);
  grid->set_excluded_tile_ids(exclusions);
  grid->set_biomes("PHMWPH", 1);

  const auto authored = grid->get_terrain_state_snapshot();
  REQUIRE(authored.authored_biomes);
  REQUIRE(authored.base_biomes);
  CHECK(authored.authored_biomes->size() == 6);
  CHECK(*authored.authored_biomes == *authored.base_biomes);
  CHECK_FALSE(authored.authored_biomes->contains(4));

  grid->set_biomes("PHXWPH", 1);
  CHECK(grid->get_terrain_state_snapshot().authored_biomes == authored.authored_biomes);
  grid->generate_terrain(RidgeHexGrid::STAGE_INITIAL_WATER_BODIES);
  CHECK(grid->get_terrain_state_snapshot().authored_biomes == authored.authored_biomes);

  auto* edited = Object::cast_to<BiomeTile>(grid->get_child(0, false));
  REQUIRE(edited != nullptr);
  const auto edited_id = edited->id();
  const auto new_biome = edited->biome() == Biome::PLAIN ? Biome::HILL : Biome::PLAIN;
  grid->update_biome(edited, new_biome);
  const auto updated = grid->get_terrain_state_snapshot();
  REQUIRE(updated.authored_biomes);
  CHECK(updated.authored_biomes->at(edited_id) == new_biome);
  CHECK(authored.authored_biomes->at(edited_id) != new_biome);

  grid->set_divisions(2);
  CHECK_FALSE(grid->get_terrain_state_snapshot().authored_biomes);
}

TEST_CASE("[Sota][SceneTree] Rectangular partial biome assignments preserve existing overrides") {
  auto* grid = memnew(RectRidgeHexGrid);
  SceneTree::get_singleton()->get_root()->add_child(grid);
  grid->generate_terrain(RidgeHexGrid::STAGE_BASE_TERRAIN);
  grid->set_width(2);
  grid->set_height(2);
  grid->set_biomes("PW", 1, 2);
  grid->set_biomes("H", 1, 1);
  const auto snapshot = grid->get_terrain_state_snapshot();
  REQUIRE(snapshot.authored_biomes);
  CHECK(snapshot.authored_biomes->size() == 2);
  CHECK(snapshot.authored_biomes->at(0) == Biome::HILL);
  CHECK(snapshot.authored_biomes->at(1) == Biome::WATER);

  grid->set_biomes("PPP", 1, 3);
  CHECK(grid->get_terrain_state_snapshot().authored_biomes == snapshot.authored_biomes);
  grid->set_height(3);
  CHECK_FALSE(grid->get_terrain_state_snapshot().authored_biomes);
}

TEST_CASE("[Sota][SceneTree] Ridge snapshots retain authored river paths and optional widths") {
  auto* grid = memnew(HexagonalRidgeHexGrid);
  SceneTree::get_singleton()->get_root()->add_child(grid);
  grid->generate_terrain(RidgeHexGrid::STAGE_BASE_TERRAIN);
  grid->set_size(1);
  CHECK_FALSE(grid->get_terrain_state_snapshot().authored_rivers);

  Vector3Array path;
  path.push_back(Vector3(0, 1, 0));
  path.push_back(Vector3(1, 2, 1));
  Array paths;
  paths.push_back(path);
  FloatArray path_widths;
  path_widths.push_back(2.0f);
  path_widths.push_back(3.0f);
  Array widths;
  widths.push_back(path_widths);
  grid->set_river_moisture_paths(paths, widths);
  const auto authored = grid->get_terrain_state_snapshot();
  REQUIRE(authored.authored_rivers);
  REQUIRE(authored.authored_rivers->size() == 1);
  const auto& river = authored.authored_rivers->front();
  REQUIRE(river.points.size() == 2);
  CHECK(river.points[0].y == 1.0);
  CHECK(river.points[1].y == 2.0);
  CHECK(river.widths == std::vector<float>{2.0f, 3.0f});

  // Changing only Y leaves native XZ moisture segments unchanged.
  path.set(0, Vector3(0, 9, 0));
  paths[0] = path;
  grid->set_river_moisture_paths(paths, widths);
  const auto updated = grid->get_terrain_state_snapshot();
  REQUIRE(updated.authored_rivers);
  CHECK(updated.authored_rivers->front().points.front().y == 9.0);
  CHECK(river.points.front().y == 1.0);

  FloatArray invalid_widths;
  invalid_widths.push_back(1.0f);
  widths[0] = invalid_widths;
  ERR_PRINT_OFF;
  grid->set_river_moisture_paths(paths, widths);
  ERR_PRINT_ON;
  const auto after_invalid = grid->get_terrain_state_snapshot();
  REQUIRE(after_invalid.authored_rivers);
  CHECK(after_invalid.authored_rivers->front().widths == river.widths);

  grid->set_divisions(2);
  const auto regenerated = grid->get_terrain_state_snapshot();
  REQUIRE(regenerated.authored_rivers);
  CHECK(regenerated.authored_rivers->front().points.front().y == 9.0);

  grid->set_river_moisture_paths(paths);
  const auto default_widths = grid->get_terrain_state_snapshot();
  REQUIRE(default_widths.authored_rivers);
  CHECK(default_widths.authored_rivers->front().widths.empty());
  grid->set_river_moisture_paths(Array());
  const auto empty = grid->get_terrain_state_snapshot();
  REQUIRE(empty.authored_rivers);
  CHECK(empty.authored_rivers->empty());
  grid->clear_river_moisture_paths();
  CHECK_FALSE(grid->get_terrain_state_snapshot().authored_rivers);
}

TEST_CASE("[Sota][SceneTree] Ridge snapshots align drainage, basins and channels by stable tile ID") {
  auto* grid = memnew(HexagonalRidgeHexGrid);
  SceneTree::get_singleton()->get_root()->add_child(grid);
  grid->generate_terrain(RidgeHexGrid::STAGE_BASE_TERRAIN);
  grid->set_size(1);
  IntArray exclusions;
  exclusions.push_back(4);
  grid->set_excluded_tile_ids(exclusions);
  grid->set_biomes("PPWPPP", 1);

  grid->generate_terrain(RidgeHexGrid::STAGE_INITIAL_WATER_BODIES);
  const auto stage2 = grid->get_terrain_state_snapshot();
  REQUIRE(stage2.initial_water_classification);
  CHECK_FALSE(stage2.initial_routing);
  REQUIRE(stage2.base_hydrology);
  const auto& initial_water = *stage2.initial_water_classification;
  const auto& initial_hydrology = *stage2.base_hydrology;
  const auto check_initial = [&](const TerrainState& state) {
    REQUIRE(state.base_hydrology);
    REQUIRE(state.initial_water_classification);
    REQUIRE(state.base_hydrology->size() == initial_hydrology.size());
    for (const auto& [id, input] : initial_hydrology) {
      REQUIRE(state.base_hydrology->contains(id));
      const auto& actual = state.base_hydrology->at(id);
      CHECK(actual.elevation == input.elevation);
      CHECK(actual.water == input.water);
      CHECK(actual.boundary == input.boundary);
      CHECK(actual.neighbours == input.neighbours);
    }
    const auto& water = *state.initial_water_classification;
    REQUIRE(water.bodies.size() == initial_water.bodies.size());
    for (std::size_t i = 0; i < water.bodies.size(); ++i) {
      CHECK(water.bodies[i].type == initial_water.bodies[i].type);
      CHECK(water.bodies[i].tiles == initial_water.bodies[i].tiles);
      CHECK(water.bodies[i].name == initial_water.bodies[i].name);
    }
    REQUIRE(water.shorelines.size() == initial_water.shorelines.size());
    for (std::size_t i = 0; i < water.shorelines.size(); ++i) {
      CHECK(water.shorelines[i].land_tile == initial_water.shorelines[i].land_tile);
      CHECK(water.shorelines[i].water_tile == initial_water.shorelines[i].water_tile);
    }
  };
  auto* first_tile = Object::cast_to<BiomeTile>(grid->get_child(0, false));
  REQUIRE(first_tile != nullptr);
  const auto first_mesh_id = first_tile->mesh()->get_instance_id();
  grid->generate_terrain(RidgeHexGrid::STAGE_DRAINAGE_AND_RUNOFF);
  const auto stage5 = grid->get_terrain_state_snapshot();
  REQUIRE(stage5.base_geometry);
  REQUIRE(stage5.initial_routing);
  REQUIRE(stage5.local_runoff);
  REQUIRE(stage5.initial_accumulated_runoff);
  CHECK_FALSE(stage5.terminal_basins);
  CHECK_FALSE(stage5.accumulated_runoff);
  CHECK(stage5.local_runoff->size() == stage5.initial_routing->size());
  for (const auto& [id, flow] : *stage5.initial_routing) {
    CHECK(stage5.local_runoff->at(id) == 1.0f);
    CHECK(stage5.initial_accumulated_runoff->at(id) == doctest::Approx(static_cast<float>(flow.runoff)));
    CHECK(id != 4);
  }

  grid->generate_terrain(RidgeHexGrid::STAGE_BASINS);
  const auto stage6 = grid->get_terrain_state_snapshot();
  check_initial(stage6);
  CHECK(first_tile->mesh()->get_instance_id() == first_mesh_id);
  REQUIRE(stage6.accumulated_runoff);
  REQUIRE(stage6.wet_tiles);
  REQUIRE(stage6.water_levels);
  REQUIRE(stage6.terminal_basins);
  REQUIRE(stage6.final_hydrology);
  REQUIRE(stage6.final_water_classification);
  REQUIRE(stage6.basin_routing);
  CHECK_FALSE(stage6.selected_channels);
  CHECK(stage6.accumulated_runoff->size() == stage5.base_geometry->size());
  const Dictionary fields = grid->get_native_basin_fields();
  const Dictionary drainage = fields["drainage"];
  const FloatArray runoff = drainage["runoff"];
  const Dictionary levels = fields["water_levels"];
  // Child order matches the native preview's ordered tile list at this stage.
  REQUIRE(grid->get_child_count(false) == runoff.size());
  for (int index = 0; index < runoff.size(); ++index) {
    const auto* tile = Object::cast_to<BiomeTile>(grid->get_child(index, false));
    REQUIRE(tile != nullptr);
    CHECK(stage6.accumulated_runoff->at(tile->id()) == runoff[index]);
    if (levels.has(index)) {
      CHECK(stage6.water_levels->at(tile->id()) == static_cast<float>(levels[index]));
      CHECK(stage6.wet_tiles->contains(tile->id()));
    }
  }
  for (const auto& body : stage6.final_water_classification->bodies) {
    for (const int id : body.tiles) {
      CHECK(stage6.wet_tiles->contains(id));
    }
  }
  for (const auto& basin : *stage6.terminal_basins) {
    if (basin.type == TerminalBasinType::Marsh) {
      for (const int id : basin.tiles) {
        CHECK(stage6.wet_tiles->contains(id));
      }
    }
  }

  grid->generate_terrain(RidgeHexGrid::STAGE_CHANNELS);
  const auto stage7 = grid->get_terrain_state_snapshot();
  check_initial(stage7);
  CHECK(first_tile->mesh()->get_instance_id() == first_mesh_id);
  REQUIRE(stage7.selected_channels);
  REQUIRE(stage7.river_proximity);
  REQUIRE(stage7.shore_proximity);
  CHECK(stage7.river_proximity->size() == stage5.base_geometry->size());
  CHECK(stage7.shore_proximity->size() == stage5.base_geometry->size());
  for (const auto& [id, flow] : grid->river_routing()) {
    CHECK(stage7.selected_channels->at(id).downstream == flow.downstream);
    CHECK(stage7.selected_channels->at(id).river == flow.river);
  }

  grid->generate_terrain(RidgeHexGrid::STAGE_INITIAL_WATER_BODIES);
  const auto downgraded = grid->get_terrain_state_snapshot();
  CHECK(downgraded.initial_water_classification);
  check_initial(downgraded);
  CHECK(first_tile->mesh()->get_instance_id() == first_mesh_id);
  CHECK_FALSE(downgraded.initial_routing);
  CHECK_FALSE(downgraded.accumulated_runoff);
  CHECK_FALSE(downgraded.wet_tiles);
  CHECK_FALSE(downgraded.water_levels);
  CHECK_FALSE(downgraded.selected_channels);
  CHECK_FALSE(downgraded.river_proximity);
  CHECK_FALSE(downgraded.shore_proximity);
  CHECK(stage6.accumulated_runoff->size() == stage5.base_geometry->size());
}

TEST_CASE("[Sota][SceneTree] Ridge climate snapshots match native fields on sparse terrain") {
  auto* grid = memnew(HexagonalRidgeHexGrid);
  SceneTree::get_singleton()->get_root()->add_child(grid);
  grid->generate_terrain(RidgeHexGrid::STAGE_BASE_TERRAIN);
  grid->set_size(1);
  IntArray exclusions;
  exclusions.push_back(4);
  grid->set_excluded_tile_ids(exclusions);
  grid->set_biomes("PPWPPP", 1);
  Ref<ClimateSettings> settings;
  settings.instantiate();
  settings->set_seed(137);
  grid->set_climate_settings(settings);
  grid->generate_terrain(RidgeHexGrid::STAGE_TEMPERATURE);
  const auto stage3 = grid->get_terrain_state_snapshot();
  REQUIRE(stage3.temperature);
  CHECK_FALSE(stage3.atmospheric_moisture);
  grid->generate_terrain(RidgeHexGrid::STAGE_ATMOSPHERE);
  const auto stage4 = grid->get_terrain_state_snapshot();
  REQUIRE(stage4.atmospheric_moisture);
  REQUIRE(stage4.precipitation);
  CHECK_FALSE(stage4.local_moisture);
  grid->generate_terrain(RidgeHexGrid::STAGE_LOCAL_MOISTURE);
  const auto stage8 = grid->get_terrain_state_snapshot();
  REQUIRE(stage8.local_moisture);
  CHECK_FALSE(stage8.land_cover);
  grid->generate_terrain(RidgeHexGrid::STAGE_LAND_COVER);

  const auto snapshot = grid->get_terrain_state_snapshot();
  REQUIRE(snapshot.temperature);
  REQUIRE(snapshot.atmospheric_moisture);
  REQUIRE(snapshot.precipitation);
  REQUIRE(snapshot.local_moisture);
  REQUIRE(snapshot.land_cover);
  REQUIRE(snapshot.snow_potential);
  const auto native_climate = grid->get_native_land_cover_fields();
  const FloatArray temperature = grid->get_temperature_field();
  const FloatArray moisture = native_climate["local_moisture"];
  const IntArray cover = native_climate["land_cover"];
  const ByteArray snow = native_climate["snow"];
  const Dictionary atmosphere = grid->get_atmospheric_fields();
  const FloatArray atmospheric = atmosphere["moisture"];
  const FloatArray precipitation = atmosphere["precipitation"];
  CHECK(snapshot.temperature->size() == temperature.size());
  CHECK(snapshot.local_moisture->size() == moisture.size());
  CHECK(snapshot.land_cover->size() == cover.size());
  CHECK(snapshot.snow_potential->size() == snow.size());
  REQUIRE(grid->get_child_count(false) == temperature.size());
  for (int index = 0; index < temperature.size(); ++index) {
    const auto* tile = Object::cast_to<BiomeTile>(grid->get_child(index, false));
    REQUIRE(tile != nullptr);
    const int id = tile->id();
    CHECK(snapshot.atmospheric_moisture->at(id) == atmospheric[index]);
    CHECK(snapshot.precipitation->at(id) == precipitation[index]);
    CHECK(snapshot.temperature->at(id) == temperature[index]);
    CHECK(snapshot.local_moisture->at(id) == moisture[index]);
    CHECK(snapshot.land_cover->at(id) == static_cast<LandCover>(cover[index]));
    CHECK(snapshot.snow_potential->at(id) == (snow[index] != 0));
  }
  CHECK_FALSE(snapshot.base_geometry->contains(4));
  CHECK_FALSE(snapshot.temperature->contains(4));

  grid->set_climate_settings({});
  const auto disabled = grid->get_terrain_state_snapshot();
  CHECK_FALSE(disabled.temperature);
  CHECK_FALSE(disabled.atmospheric_moisture);
  CHECK_FALSE(disabled.precipitation);
  CHECK_FALSE(disabled.local_moisture);
  CHECK_FALSE(disabled.land_cover);
  CHECK_FALSE(disabled.snow_potential);
  CHECK(snapshot.temperature);
  CHECK(snapshot.land_cover);
}

TEST_CASE("[Sota][SceneTree] Terrain validation detects defects in a copy of generated terrain") {
  auto* grid = memnew(HexagonalRidgeHexGrid);
  SceneTree::get_singleton()->get_root()->add_child(grid);
  grid->set_size(1);
  grid->set_biomes("PPPWPPP", 1);
  grid->generate_terrain(RidgeHexGrid::STAGE_COMPLETE);
  auto snapshot = grid->get_terrain_state_snapshot();
  REQUIRE(snapshot.topology);
  REQUIRE(snapshot.final_geometry);
  REQUIRE(snapshot.base_hydrology);
  TerrainValidation validation(*snapshot.topology);
  TerrainSettings settings;
  settings.tile_diameter = grid->get_diameter();
  settings.render_rivers = grid->get_render_rivers();
  const auto& results = validation.validate(snapshot, settings);
  for (const auto& result : results) {
    if (result.rule.severity == TerrainSeverity::Error) {
      INFO(result.rule.identifier);
      CHECK(result.status == TerrainRuleStatus::Checked);
      CHECK(result.findings.empty());
    }
  }
  const auto id = snapshot.base_hydrology->begin()->first;
  snapshot.base_hydrology->at(id).neighbours.push_back(id);
  auto& triangle = snapshot.final_geometry->at(id).front();
  triangle[1] = triangle[0];
  validation.validate(snapshot, settings);
  for (const auto& result : results) {
    if (result.rule.identifier == "terrain_topology" || result.rule.identifier == "terrain_triangles") {
      REQUIRE_FALSE(result.findings.empty());
      CHECK(result.findings.front().tiles.front() == id);
    }
  }
  const auto fresh = grid->get_terrain_state_snapshot();
  CHECK(fresh.base_hydrology->at(id).neighbours != snapshot.base_hydrology->at(id).neighbours);
  CHECK(fresh.final_geometry->at(id).front() != triangle);
}

TEST_CASE("[Sota][SceneTree] River diagnostics preserve the submerged tiles used by each ribbon builder") {
  auto* grid = memnew(HexagonalRidgeHexGrid);
  SceneTree::get_singleton()->get_root()->add_child(grid);
  grid->set_size(1);
  grid->set_biomes("PPPWPPP", 1);
  grid->set_render_rivers(true);
  grid->generate_terrain(RidgeHexGrid::STAGE_COMPLETE);
  for (const bool hex_edges : {false, true}) {
    grid->set_hex_edge_rivers(hex_edges);
    const auto direct = grid->get_terrain_state_snapshot();
    REQUIRE(direct.river_geometry_diagnostics);
    REQUIRE(direct.final_hydrology);
    TileIdSet water;
    for (const auto& [id, tile] : *direct.final_hydrology) {
      if (tile.water) {
        water.insert(id);
      }
    }
    REQUIRE_FALSE(water.empty());
    CHECK(direct.river_geometry_diagnostics->submerged_tiles == water);
    Ref<ClimateSettings> climate;
    climate.instantiate();
    grid->set_climate_settings(climate);
    const auto relief = grid->get_terrain_state_snapshot();
    REQUIRE(relief.river_geometry_diagnostics);
    REQUIRE(relief.wet_tiles);
    CHECK(relief.river_geometry_diagnostics->submerged_tiles == *relief.wet_tiles);
    grid->set_climate_settings({});
  }
}

TEST_CASE("[Sota][SceneTree] Final ridge geometry and summary follow completed stages") {
  auto* grid = memnew(HexagonalRidgeHexGrid);
  SceneTree::get_singleton()->get_root()->add_child(grid);
  grid->generate_terrain(RidgeHexGrid::STAGE_BASE_TERRAIN);
  grid->set_size(1);
  grid->set_biomes("PPPWPPP", 1);
  const auto base = grid->get_terrain_state_snapshot();
  REQUIRE(base.base_geometry);
  CHECK_FALSE(base.final_geometry);
  grid->generate_terrain(RidgeHexGrid::STAGE_CLIMATE_RELIEF);
  const auto relief = grid->get_terrain_state_snapshot();
  REQUIRE(relief.final_geometry);
  CHECK_FALSE(relief.river_surface_geometry);
  CHECK_FALSE(relief.river_geometry_diagnostics);
  CHECK_FALSE(relief.water_surface_geometry);
  grid->generate_terrain(RidgeHexGrid::STAGE_COMPLETE);
  const auto final = grid->get_terrain_state_snapshot();
  REQUIRE(final.final_geometry);
  REQUIRE(final.river_surface_geometry);
  REQUIRE(final.river_geometry_diagnostics);
  REQUIRE(final.water_surface_geometry);
  for (int index = 0; index < grid->get_child_count(false); ++index) {
    const auto* tile = Object::cast_to<BiomeTile>(grid->get_child(index, false));
    REQUIRE(tile != nullptr);
    const auto vertices = tile->mesh()->inner_mesh()->get_vertices();
    const auto& triangles = final.final_geometry->at(tile->id());
    REQUIRE(triangles.size() * 3 == vertices.size());
    for (int vertex = 0; vertex < vertices.size(); ++vertex) {
      const auto& point = triangles[vertex / 3][vertex % 3];
      CHECK(point.x == vertices[vertex].x);
      CHECK(point.y == vertices[vertex].y);
      CHECK(point.z == vertices[vertex].z);
    }
  }
  const Dictionary summary = grid->get_terrain_snapshot_summary();
  CHECK(static_cast<int>(summary["tile_count"]) == final.base_geometry->size());
  const Array available = summary["available"];
  CHECK(available.has("final_geometry"));
  CHECK(available.has("water_surface_geometry"));
  CHECK(available.has("river_surface_geometry"));
  CHECK_FALSE(available.has("vegetation_instances"));
  grid->generate_terrain(RidgeHexGrid::STAGE_BASE_TERRAIN);
  const Array downgraded = grid->get_terrain_snapshot_summary()["available"];
  CHECK_FALSE(downgraded.has("final_geometry"));
  CHECK_FALSE(downgraded.has("river_surface_geometry"));
  CHECK(final.final_geometry->size() == base.base_geometry->size());
}

TEST_CASE("[Sota][SceneTree] Polyhedron snapshots expose closed topology after generation") {
  auto* polyhedron = memnew(PrismPolyhedron);
  CHECK_FALSE(polyhedron->get_terrain_state_snapshot().topology);
  SceneTree::get_singleton()->get_root()->add_child(polyhedron);
  Ref<FastNoiseLite> noise;
  noise.instantiate();
  noise->set_seed(137);
  noise->set_frequency(0.97f);
  polyhedron->set_biomes_noise(noise);
  polyhedron->set_patch_resolution(1);
  const auto snapshot = polyhedron->get_terrain_state_snapshot();
  CHECK(snapshot.topology == TerrainTopology::Closed);
  REQUIRE(snapshot.base_geometry);
  REQUIRE(snapshot.base_biomes);
  REQUIRE(snapshot.base_hydrology);
  REQUIRE(snapshot.initial_routing);
  REQUIRE(snapshot.final_hydrology);
  REQUIRE(snapshot.selected_channels);
  REQUIRE(snapshot.terminal_basins);
  REQUIRE(snapshot.final_water_classification);
  REQUIRE(snapshot.basin_routing);
  REQUIRE(snapshot.wet_tiles);
  REQUIRE(snapshot.river_proximity);
  int expected_id = 0;
  int pentagons = 0;
  for (const auto& [id, tile] : *snapshot.base_geometry) {
    CHECK(id == expected_id++);
    CHECK((tile.corners.size() == 5 || tile.corners.size() == 6));
    pentagons += tile.corners.size() == 5;
    CHECK(snapshot.base_hydrology->contains(id));
    CHECK(snapshot.final_hydrology->contains(id));
    for (int neighbour : snapshot.base_hydrology->at(id).neighbours) {
      CHECK(snapshot.base_geometry->contains(neighbour));
    }
  }
  CHECK(pentagons == 12);
  for (const auto& [id, flow] : polyhedron->river_routing()) {
    CHECK(snapshot.selected_channels->at(id).downstream == flow.downstream);
    CHECK(snapshot.selected_channels->at(id).river == flow.river);
  }
  const auto initial = route_rivers(*snapshot.base_hydrology);
  REQUIRE(snapshot.initial_routing->size() == initial.size());
  for (const auto& [id, flow] : initial) {
    const auto& actual = snapshot.initial_routing->at(id);
    CHECK(actual.downstream == flow.downstream);
    CHECK(actual.runoff == flow.runoff);
    CHECK(actual.river == flow.river);
  }
  auto expected_terrain = *snapshot.base_hydrology;
  auto expected_routing = initial;
  const auto expected_basins = build_terminal_basins(expected_terrain, expected_routing);
  const auto expected_water = classify_water_features(expected_terrain, TerrainTopology::Closed);
  REQUIRE(snapshot.terminal_basins->size() == expected_basins.size());
  REQUIRE(snapshot.selected_channels->size() == expected_routing.size());
  for (const auto& [id, flow] : expected_routing) {
    const auto& basin = snapshot.basin_routing->at(id);
    const auto& selected = snapshot.selected_channels->at(id);
    CHECK(basin.downstream == flow.downstream);
    CHECK(basin.runoff == flow.runoff);
    CHECK(basin.river == flow.river);
    CHECK(selected.downstream == flow.downstream);
    CHECK(selected.runoff == flow.runoff);
    CHECK(selected.river == flow.river);
  }
  for (const auto& [id, expected] : expected_terrain) {
    const auto& actual = snapshot.final_hydrology->at(id);
    CHECK(actual.water == expected.water);
    CHECK(actual.elevation == expected.elevation);
    CHECK(actual.neighbours == expected.neighbours);
  }
  CHECK(snapshot.final_water_classification->bodies.size() == expected_water.bodies.size());
  CHECK(snapshot.final_water_classification->shorelines.size() == expected_water.shorelines.size());
  CHECK(*snapshot.river_proximity == river_proximity(expected_terrain, expected_routing));
  CHECK_FALSE(snapshot.initial_water_classification);
  CHECK_FALSE(snapshot.atmospheric_moisture);
  CHECK_FALSE(snapshot.snow_potential);
  CHECK_FALSE(snapshot.land_cover);
  Ref<ClimateSettings> settings;
  settings.instantiate();
  polyhedron->set_climate_settings(settings);
  const auto climate = polyhedron->get_terrain_state_snapshot();
  REQUIRE(climate.land_cover);
  const Array overlay = polyhedron->get_climate_overlay();
  REQUIRE(overlay.size() == climate.land_cover->size());
  bool complete_samples = true;
  for (int index = 0; index < overlay.size(); ++index) {
    const Dictionary entry = overlay[index];
    CHECK(climate.land_cover->at(index) == static_cast<LandCover>(static_cast<int>(entry["land_cover"])));
    complete_samples = complete_samples && entry.has("temperature") && entry.has("moisture");
  }
  CHECK(climate.temperature.has_value() == complete_samples);
  CHECK(climate.local_moisture.has_value() == complete_samples);
  CHECK_FALSE(snapshot.precipitation);

  polyhedron->set_divisions(2);
  CHECK(polyhedron->get_terrain_state_snapshot().topology == TerrainTopology::Closed);
  CHECK(snapshot.topology == TerrainTopology::Closed);
  const auto regenerated = polyhedron->get_terrain_state_snapshot();
  REQUIRE(regenerated.base_hydrology);
  REQUIRE(regenerated.base_hydrology->size() == snapshot.base_hydrology->size());
  for (const auto& [id, input] : *snapshot.base_hydrology) {
    CHECK(regenerated.base_hydrology->at(id).neighbours == input.neighbours);
  }
}

}  // namespace sota::tests
