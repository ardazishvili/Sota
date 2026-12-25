#pragma once

#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "misc/biome.h"
#include "misc/climate_classification.h"
#include "misc/hydrology_terrain.h"
#include "misc/river_routing.h"
#include "misc/terminal_basins.h"
#include "misc/water_features.h"
#include "primitives/polygon_geometry.h"

namespace sota {

// IDs are local to a terrain layout and need not be consecutive.
using TileId = int;
using TileIdSet = std::set<TileId>;
using TileScalarField = std::map<TileId, float>;
using TileTemperatureField = TileScalarField;
using TileMoistureField = TileScalarField;
using TileBiomeField = std::map<TileId, Biome>;
using LandCoverField = std::map<TileId, LandCover>;
using TileFlagField = std::map<TileId, bool>;

// Explicit triangles preserve vertex order and require no engine mesh type.
using TerrainTriangle = std::array<geometry::Point, 3>;
using TerrainTriangleMesh = std::vector<TerrainTriangle>;
using TerrainGeometry = std::map<TileId, TerrainTriangleMesh>;

struct TerrainRiverSegment {
  TileId upstream;
  TileId downstream;
  bool operator==(const TerrainRiverSegment&) const = default;
};

struct RiverJunctionArm {
  geometry::Point outward;
  bool outgoing;
  std::optional<TerrainRiverSegment> segment;
};

struct RiverJunction {
  geometry::Point position;
  std::vector<TileId> tiles;
  std::vector<RiverJunctionArm> arms;
};

// Captured while building the ribbon. Directions point away from the node,
// including the arms that carry water into it.
struct RiverGeometryDiagnostics {
  std::vector<TerrainRiverSegment> crossings;
  std::vector<RiverJunction> junctions;
  // Relief ribbons include marshes here. Direct grid ribbons use water tiles.
  TileIdSet submerged_tiles;
};

struct BaseTerrainTile {
  geometry::Point center{};
  std::vector<geometry::Point> corners;
  TerrainTriangleMesh triangles;
  float summit = 0.0f;
};

using BaseTerrainGeometry = std::map<TileId, BaseTerrainTile>;

struct AuthoredRiverPath {
  bool operator==(const AuthoredRiverPath&) const = default;

  std::vector<geometry::Point> points;
  // Empty selects native influence widths; otherwise one full width per point.
  std::vector<float> widths;
};

using AuthoredRiverPaths = std::vector<AuthoredRiverPath>;

struct WaterSurfaceGeometry {
  TerrainGeometry water;
  TerrainGeometry marshes;
  // Banks are keyed by the adjacent land tile for surface material selection.
  TerrainGeometry shore_banks;
  // River-to-water transition triangles in terrain-local coordinates.
  TerrainTriangleMesh river_mouths;
};

struct TileSurfaceAttributes {
  LandCover surface_cover = LandCover::NONE;
  // One slot per polygon edge in base corner order; absent for unmatched edges.
  std::vector<std::optional<TileId>> blend_neighbours;
  float blend_inner_radius = 0.0f;
  float blend_outer_radius = 0.0f;
  bool snow_coverage = false;
  std::optional<std::array<float, 2>> mountain_snowline;
};

using TerrainSurfaceAttributes = std::map<TileId, TileSurfaceAttributes>;

struct VegetationInstance {
  TileId tile_id = 0;
  std::string asset_id;
  geometry::Point position{};
  geometry::Point rotation_radians{};
  geometry::Point scale{1.0, 1.0, 1.0};
};

using VegetationInstances = std::vector<VegetationInstance>;

// Each generated field corresponds to a data.yaml identifier. An absent value
// has not been produced or has been invalidated; an engaged empty container
// represents a valid empty result. Passes own independent copies of their
// outputs, including geometry and hydrology that later passes transform.
struct TerrainState {
  // Authored inputs. An absent river override uses procedural influence;
  // an explicitly supplied empty path collection is a distinct input.
  std::optional<TileBiomeField> authored_biomes;
  std::optional<AuthoredRiverPaths> authored_rivers;

  // 1. Base terrain
  std::optional<BaseTerrainGeometry> base_geometry;
  std::optional<TileBiomeField> base_biomes;
  std::optional<HydrologyTerrain> base_hydrology;
  std::optional<TerrainTopology> topology;

  // 2. Initial water bodies
  std::optional<WaterFeatures> initial_water_classification;

  // 3. Temperature
  std::optional<TileTemperatureField> temperature;

  // 4. Atmospheric moisture and precipitation
  std::optional<TileMoistureField> atmospheric_moisture;
  std::optional<TileScalarField> precipitation;

  // 5. Drainage and runoff
  std::optional<RiverRouting> initial_routing;
  std::optional<TileScalarField> local_runoff;
  std::optional<TileScalarField> initial_accumulated_runoff;

  // 6. Lakes and basins
  std::optional<std::vector<TerminalBasin>> terminal_basins;
  std::optional<HydrologyTerrain> final_hydrology;
  std::optional<WaterFeatures> final_water_classification;
  std::optional<TileIdSet> wet_tiles;
  std::optional<RiverRouting> basin_routing;
  std::optional<TileScalarField> accumulated_runoff;
  std::optional<TileScalarField> water_levels;

  // 7. River channel selection
  std::optional<RiverRouting> selected_channels;
  std::optional<TileScalarField> river_proximity;
  std::optional<TileScalarField> shore_proximity;

  // 8. Local moisture
  std::optional<TileMoistureField> local_moisture;

  // 9. Climate and land cover
  std::optional<LandCoverField> land_cover;
  std::optional<TileFlagField> snow_potential;

  // 10. Climate relief
  std::optional<TerrainGeometry> final_geometry;

  // 11. Rendering and vegetation
  std::optional<WaterSurfaceGeometry> water_surface_geometry;
  std::optional<TerrainTriangleMesh> river_surface_geometry;
  std::optional<RiverGeometryDiagnostics> river_geometry_diagnostics;
  std::optional<TerrainSurfaceAttributes> terrain_surface_attributes;
  std::optional<VegetationInstances> vegetation_instances;
};

}  // namespace sota
