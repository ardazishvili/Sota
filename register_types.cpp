#include "register_types.h"

#include "core/hex_grid.h"
#include "core/hex_mesh.h"
#include "core/mesh.h"
#include "core/pent_mesh.h"
#include "honeycomb/honeycomb.h"
#include "honeycomb/honeycomb_cell.h"
#include "honeycomb/honeycomb_honey.h"
#include "misc/biome_settings.h"
#include "misc/climate_settings.h"
#include "misc/polyhedron_tile.h"
#include "polyhedron/hex_polyhedron.h"
#include "polyhedron/noise_polyhedron.h"
#include "polyhedron/prism_polyhedron.h"
#include "polyhedron/ridge_polyhedron.h"
#include "prism_impl/prism_hex_mesh.h"
#include "prism_pent_mesh.h"
#include "ridge_based_polyhedron.h"
#include "ridge_impl/coastal_placement.h"
#include "ridge_impl/coastal_surface.h"
#include "ridge_impl/coastal_segments.h"
#include "ridge_impl/coastal_profile.h"
#include "ridge_impl/coastal_water.h"
#include "ridge_impl/coastal_instances.h"
#include "ridge_impl/hill_mesh.h"
#include "ridge_impl/mountain_mesh.h"
#include "ridge_impl/mountain_chain_grid.h"
#include "ridge_impl/mountain_surface.h"
#include "ridge_impl/plain_mesh.h"
#include "ridge_impl/ridge_hex_grid.h"
#include "ridge_impl/ridge_mesh.h"
#include "ridge_impl/river_mesh.h"
#include "ridge_impl/river.h"
#include "ridge_impl/sota_shoreline.h"
#include "ridge_impl/terraformer.h"
#include "ridge_impl/terrain_scatter.h"
#include "ridge_impl/terrain_sites.h"
#include "ridge_impl/water_mesh.h"
#include "src/tal/godot_core.h"
#include "terrain/terrain_validation_bridge.h"
#include "tile.h"

/**
 * @brief register classes used in editor
 *
 * @param p_level
 *
 * Some classes registered as abstract while they are not abstract in terms of C++. The reason to do it is to prohibit
 * their instantiation outside of designed scope. For example, RidgeHexMesh class has meaning only if being used in
 * RidgeHexGrid (and it's subclasses). If RidgeHexMesh is registered via GDREGISTER_CLASS it's open to instantiation
 * e.g. in MeshInstance3D which makes no sence by design of RidgeHexGrid
 */
void initialize_Sota_module(ModuleInitializationLevel p_level) {
  if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
    return;
  }

  // meshes - contains vertices, normals, etc
  GDREGISTER_ABSTRACT_CLASS(sota::SotaMesh);
  GDREGISTER_ABSTRACT_CLASS(sota::HexMeshBase);
  GDREGISTER_CLASS(sota::RegularHexMesh);
  GDREGISTER_ABSTRACT_CLASS(sota::IrregularHexMesh);
  GDREGISTER_CLASS(sota::PentMesh);
  GDREGISTER_CLASS(sota::PrismHexMesh);
  GDREGISTER_ABSTRACT_CLASS(sota::IrregularPrismHexMesh);
  GDREGISTER_CLASS(sota::PrismPentMesh);

  // Grids made of hexes
  GDREGISTER_ABSTRACT_CLASS(sota::HexGrid);
  GDREGISTER_CLASS(sota::RectHexGrid);
  GDREGISTER_CLASS(sota::HexagonalHexGrid);
  GDREGISTER_CLASS(sota::MountainSurface);
  GDREGISTER_CLASS(sota::MountainChainGrid);
  GDREGISTER_CLASS(sota::TerrainScatter);
  GDREGISTER_CLASS(sota::TerrainSites);
  GDREGISTER_CLASS(sota::SotaShoreline);
  GDREGISTER_CLASS(sota::CoastalPlacement);
  GDREGISTER_CLASS(sota::CoastalSurface);
  GDREGISTER_CLASS(sota::CoastalSegments);
  GDREGISTER_CLASS(sota::CoastalProfile);
  GDREGISTER_CLASS(sota::CoastalWater);
  GDREGISTER_CLASS(sota::CoastalInstances);

  // Wrappers for "real" meshes - ones which contains vertices, normals, etc.
  GDREGISTER_ABSTRACT_CLASS(sota::TileMesh);
  GDREGISTER_ABSTRACT_CLASS(sota::SimpleMesh);      // NOT ABSTRACT, see comment to `initialize_Sota_module`
  GDREGISTER_ABSTRACT_CLASS(sota::PrismPentTile);   // NOT ABSTRACT, see comment to `initialize_Sota_module`
  GDREGISTER_ABSTRACT_CLASS(sota::PrismHexTile);    // NOT ABSTRACT, see comment to `initialize_Sota_module`
  GDREGISTER_ABSTRACT_CLASS(sota::RidgeMesh);       // NOT ABSTRACT, see comment to `initialize_Sota_module`
  GDREGISTER_ABSTRACT_CLASS(sota::HoneycombCell);   // NOT ABSTRACT, see comment to `initialize_Sota_module`
  GDREGISTER_ABSTRACT_CLASS(sota::HoneycombHoney);  // NOT ABSTRACT, see comment to `initialize_Sota_module`

  // Ridge meshes
  GDREGISTER_ABSTRACT_CLASS(sota::PlainMesh);     // NOT ABSTRACT, see comment to `initialize_Sota_module`
  GDREGISTER_ABSTRACT_CLASS(sota::HillMesh);      // NOT ABSTRACT, see comment to `initialize_Sota_module`
  GDREGISTER_ABSTRACT_CLASS(sota::MountainMesh);  // NOT ABSTRACT, see comment to `initialize_Sota_module`
  GDREGISTER_ABSTRACT_CLASS(sota::WaterMesh);     // NOT ABSTRACT, see comment to `initialize_Sota_module`

  GDREGISTER_CLASS(sota::BiomeSettings);
  GDREGISTER_CLASS(sota::ClimateSettings);
  GDREGISTER_CLASS(sota::RiverMesh);
  GDREGISTER_CLASS(sota::River);

  // Grids made of ridge hexes - hexes based on global graph of ridges
  GDREGISTER_ABSTRACT_CLASS(sota::RidgeHexGrid);
  GDREGISTER_CLASS(sota::RectRidgeHexGrid);
  GDREGISTER_CLASS(sota::HexagonalRidgeHexGrid);

  // Grids made of pairs of hexes
  GDREGISTER_ABSTRACT_CLASS(sota::Honeycomb);
  GDREGISTER_CLASS(sota::RectHoneycomb);
  GDREGISTER_CLASS(sota::HexagonalHoneycomb);

  // Volumetric grids of hexes
  GDREGISTER_ABSTRACT_CLASS(sota::Polyhedron);
  GDREGISTER_ABSTRACT_CLASS(sota::RidgeBasedPolyhedron);
  GDREGISTER_CLASS(sota::PrismPolyhedron);
  GDREGISTER_CLASS(sota::NoisePolyhedron);
  GDREGISTER_CLASS(sota::RidgePolyhedron);

  // other
  GDREGISTER_ABSTRACT_CLASS(sota::Tile);
  GDREGISTER_CLASS(sota::PolyhedronTile);
  GDREGISTER_CLASS(sota::OffsetTile);
  GDREGISTER_CLASS(sota::BiomeTile);

  GDREGISTER_ABSTRACT_CLASS(sota::MatrixProcessor);
  GDREGISTER_CLASS(sota::Terraformer);
  GDREGISTER_CLASS(sota::TerrainValidationBridge);
}

void uninitialize_Sota_module(ModuleInitializationLevel p_level) {
  if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
    return;
  }
}

#ifdef SOTA_GDEXTENSION
extern "C" {
// Initialization.
GDExtensionBool GDE_EXPORT sota_init(GDExtensionInterfaceGetProcAddress p_get_proc_address,
                                     const GDExtensionClassLibraryPtr p_library,
                                     GDExtensionInitialization *r_initialization) {
  GDExtensionBinding::InitObject init_obj(p_get_proc_address, p_library, r_initialization);

  init_obj.register_initializer(initialize_Sota_module);
  init_obj.register_terminator(uninitialize_Sota_module);
  init_obj.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);

  return init_obj.init();
}
}
#endif
