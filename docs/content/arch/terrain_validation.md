# Terrain validation

The native validator inspects ridge-grid and polyhedron results without
changing the terrain. The [generation order](terrain_generation_order.md)
describes the passes that produce its inputs.

Use the [terrain triage guide](terrain_triage.md) to replay a saved case,
inspect a finding and verify a fix.

## Rule catalog and scheduling

The rule declarations in `terrain/validation.yaml` specify stable IDs, severity,
profiles, required outputs and numerical limits. The generator checks the
declarations and emits typed descriptors. A profile can require additional
outputs through `profile_requires`. For example, grid lake checks require
`water_levels`, while polyhedron checks use the terminal basins.

The generator schedules each entry in `terrain_rules` after the last pass that
produces a required input in the active profile. For example, the ridge grid
can check neighboring temperatures after `temperature`. The polyhedron can
check them after `land_cover`, which publishes temperature when available.

## Running checks

`TerrainValidation` binds the built-in handlers by `TerrainRuleId`. Construct it
with the execution profile or the snapshot's topology. Call
`TerrainValidation::validate` with the snapshot and its resolved settings.
Each result groups findings under
the rule's stable string identifier, severity and scheduled pass. An absent
input yields `Unavailable` with the missing data IDs. An engaged empty
container is a valid input. A rule with all inputs but no handler is
`Unbound`. Only `Checked` with no findings indicates a completed clean check.

A `Pending` check has its inputs and awaits execution. Revalidating a snapshot
replaces the preceding results. This example collects rule IDs for a completed
snapshot with a known topology.

```cpp
sota::TerrainValidation validator(*snapshot.topology);
std::vector<std::string_view> rules_with_findings;
const auto& results = validator.validate(snapshot, settings);
for (const auto& result : results) {
  if (!result.findings.empty()) {
    rules_with_findings.push_back(result.rule.identifier);
  }
}
```

For incremental checks, install a profile-matched validator with
`TerrainExecutor::set_validation`. Publishing or clearing an input resets
its consumers' validation results. A reused pass keeps its completed checks
and runs pending checks for a newly installed validator. The default
`ReportOnly` mode allows generation to continue. In `StopOnError` mode,
an error finding ends the current execution after the producing pass
publishes its results. Warnings allow execution to continue.

## Checks and measurements

### Terrain state and drainage

The base checks compare tile IDs across geometry, biomes and hydrology and
check reciprocal adjacency. Drainage checks follow the native downstream
links. A positive rise above the tolerance is an error, except on directed
steps recorded in a lake's overflow path. Land uses drainage elevation.
Water uses the basin surface elevation or the terrain datum for initial water.

A drainage cycle is reported once with its directed segments. Basin checks
verify sink membership, overflow endpoints and the adjacency of consecutive
steps. A channel must follow the drainage record and continue to a water
outlet or terminal sink.

### River geometry

The rendering pass publishes `river_geometry_diagnostics` with the ribbon
triangles. Tile-crossing ribbons supply the actual port and hub directions.
Hex-edge ribbons supply the directions of the smoothed perimeter reaches.
The confluence angle is the smaller angle between two incoming arms. Parallel
arms give 0°. A bend measures the change in travel direction, so a straight
reach gives 0°. The defaults warn below 30° at a confluence and above 120°
at a bend. `TerrainValidation::set_warning_threshold` overrides these limits
for one validator. Crossings are checked against selected channels and
recorded overflow links. Grid crossings between two submerged tiles are
intentionally omitted.

### Climate

Climate checks visit each neighboring tile pair once. Hot desert next to
cold desert produces a warning. A second warning records the absolute
difference between normalized temperatures when it exceeds 0.25 by default.

### Terrain geometry

The geometric tolerance is the larger of 0.000001 terrain units and 0.0001
times the local tile diameter. The triangle check measures the shortest
altitude, using twice the area divided by the longest side. The edge check
matches neighboring base edges and compares final profiles at the sample
positions from both sides. Grids use XZ distance and height. Polyhedra project
samples onto the shared chord and compare radii. A prism's lower rim forms
the seam even when its top stands above the neighboring tile.

### Water geometry

On grids, the native water-level calculation assigns one elevation to each
connected body. Initial water uses the terrain datum. A body formed from
generated basins uses the lowest spill elevation. The lake check compares
each tile's stored level and rendered vertex heights with that common value.
It reports the absolute deviation in terrain units.

On polyhedra, the expected lake radius is one plus the basin surface elevation
plus the renderer's lift. The lift is 0.035 times the distance from the tile
center to its first corner. The validator uses the same lift factor as the
renderer. It checks generated lake surfaces when river rendering is enabled.
A tile entirely above the clipping level can have an empty water surface.

The connectivity check looks for missing or unexpected water tiles and gaps
between adjacent rendered surfaces. Clipping can leave a dry shared edge
between two partially submerged polyhedron tiles.

## Rule IDs

| Scheduled output | Errors | Warnings |
| --- | --- | --- |
| Base terrain | `terrain_state`, `terrain_topology` | |
| Temperature on grids or land cover on polyhedra | | `temperature_difference` |
| Basins | `routing_cycle`, `basin_outlet` | |
| River channel selection | `uphill_flow`, `channel_connectivity` | |
| Land cover | | `desert_adjacency` |
| Climate relief | `terrain_triangles`, `shared_terrain_edges` | |
| Rendering and vegetation | `river_geometry_connectivity`, `lake_levels`, `water_surface_connectivity` | `river_bend`, `river_confluence` |
