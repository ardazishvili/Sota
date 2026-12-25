# Terrain generation order

Architecture for the native ridge-grid terrain generation pipeline.

The generation sequence separates base terrain, hydrology, climate, and final surface geometry. Each stage consumes the results of earlier stages. A property change should regenerate the stages that depend on that property, using the same inputs as a fresh generation.

![Terrain generation order](/pics/terrain_generation_order.png)

## Generation stages

| Stage | Inputs | Outputs |
| --- | --- | --- |
| 1. Base terrain | Layout, seed, terrain noise, biome settings, sea level | Tile adjacency, elevation biomes (plain, hill, mountain, water), aligned base geometry and elevations. |
| 2. Initial water bodies | Base elevations, water tiles, connectivity, terrain topology | Initial seas, oceans and inland water bodies, shoreline locations. |
| 3. Temperature field | Latitude, climate seed, temperature settings, base elevation | Temperature for each tile, including elevation cooling. |
| 4. Atmospheric moisture and precipitation | Climate seed, temperature, base elevation, initial water bodies, prevailing winds when available | Atmospheric humidity and precipitation supplied to stage 5 as rainfall input. |
| 5. Drainage and runoff | Base elevations, adjacency, water outlets, stage 4 precipitation | Downstream links and accumulated precipitation-derived runoff for each land tile. |
| 6. Lakes and basins | Drainage, accumulated runoff, base elevations | Terminal basins, lake surfaces, overflow routes, updated water classification and runoff where overflow changes drainage. |
| 7. River channel selection | Completed drainage and runoff, river density and length | Selected river segments and proximity to channels. |
| 8. Local moisture | Atmospheric moisture, final lakes and coastlines, selected or authored rivers | Moisture field used for land-cover classification. |
| 9. Climate and land cover | Temperature, local moisture, elevation biomes | Land cover, snow and other climate classifications. |
| 10. Climate relief | Base geometry, land cover, river corridors and shorelines | Final terrain geometry with protected water corridors and continuous tile boundaries. |
| 11. Rendering and vegetation | Final terrain geometry, water bodies, selected river paths, climate and land cover | Terrain and water meshes, surface materials and vegetation. |

### Base terrain and water

Sota currently selects elevation biomes from biome noise or explicit biome assignments before constructing ridge geometry. Stage 1 includes both operations. Its output provides the elevations used in climate and drainage calculations. Elevation biomes and land-cover classifications represent distinct properties of a tile.

Initial water classification supplies moisture sources for the atmospheric model. It should respect terrain topology, including bounded grids and closed polyhedra. Terminal basin processing later identifies additional lakes and can modify downstream links through overflow. The hydrology stage completes these changes before river channel selection and local moisture calculations.

In the generation-stage demo (`res://demo_terrain/generation_stages_demo.tscn`), stage 1 displays water-classified tiles as neutral-colored low terrain. Stage 2 uses identical base terrain, distinguishes oceans from inland lakes by color, and marks shoreline edges. The arrow shows the progression from base terrain to initial water classification.

Select the `GenerationStagesDemo` scene root in the Godot Inspector to find eleven numbered settings groups matching the diagram. Expand **1. Base Terrain** for shared grid size, tile diameter, subdivisions and excluded tile IDs, elevation-biome settings, the three noise resources, plain and hill relief gain, and ridge heights and variation. Changes apply to the base grids of all eleven stages, and the demo adjusts its layout and camera when grid dimensions change. The remaining groups expose the existing climate, basin, river, relief and rendering settings. Stages 2 and 5 display their upstream inputs. Shared controls appear at their earliest affected stage. The Inspector properties edit the underlying grid and resource settings and support undo and redo.

### Temperature, moisture and runoff

Temperature, atmospheric moisture and precipitation use the deterministic climate sampler and provide the climate and runoff inputs for subsequent stages.

Stage 3 calculates a normalized temperature field from latitude, seeded noise and cooling proportional to each tile's highest base-terrain vertex. It calculates one value per tile, including water, using `ClimateSettings` for the seed, frequency and elevation cooling. In the generation-stage demo, select `TemperatureTerrain` and open Climate Preview to inspect the field before land cover and local moisture are generated.

Stage 4 calculates atmospheric moisture and precipitation. Seeded moisture noise provides background humidity. Initial ocean tiles supply additional atmospheric moisture that attenuates with distance inland, using four tile diameters as the decay length. Precipitation is estimated from humidity and stage 3 temperature, with cooler air permitting a greater fraction of available humidity to precipitate. Local river and lake moisture contributions belong to stage 8. In the demo, `AtmosphereTerrain` displays atmospheric moisture on land and preserves water-body colors. Climate Preview shows temperature, atmospheric moisture and precipitation independently.

Stage 5 uses Sota's native routing algorithm to find downstream links on base terrain. Stage 4 precipitation provides the local runoff contribution of each land tile and is accumulated along those links. Contributing-tile counts determine the order of accumulation. Water outlets and sinks terminate routing. The demo runoff visualization uses a square-root scale relative to the maximum accumulated runoff, with arrows for downstream directions and diamonds for sinks. Select `DrainageTerrain` in Water Preview to inspect the drainage map.

Stage 6 uses accumulated runoff from stage 5 to classify interior sinks as infiltration, marshes or lakes. The demo exposes adjustable marsh and lake runoff thresholds (0.35 and 5 normalized precipitation units by default, chosen for its small 61-tile grid). The native basin-filling algorithm selects whole hexagonal lake tiles, finds their water level and resolves overflow at tile edges. It reclassifies water bodies and updates drainage on copies of the stage 5 data, then recalculates runoff along the revised links. Initial and generated water bodies use complete hexagonal footprints, with shoreline markers along shared land–water tile edges. The preview also produces flat water hexagons for stage 11. Base geometry remains the source for temperature and atmospheric moisture. Select `BasinTerrain` in Water Preview for generated lake, marsh and overflow counts. River channel selection follows in stage 7.

Stage 7 selects river channels from the completed stage 6 drainage and precipitation-derived runoff using the native outlet-to-headwater algorithm. The demo uses a runoff threshold of 1 precipitation unit, divided by river density, and a target length of eight segments multiplied by river length. It excludes routes inside water bodies and allows explicit lake overflow links to become downstream channels. Basin thresholds, density and length are exposed as Inspector settings. `ChannelTerrain` highlights selected channels in blue, retains the remaining drainage arrows and provides river proximity for stage 8. Water Preview exposes the selected segments and river controls. This stage view is schematic; the native renderer constructs the final river mesh in stage 11.

Stage 8 adds local moisture to the atmospheric humidity established in stage 4. Native proximity calculations use selected river channels and final water bodies, including generated lakes and marshes. Each influence falls linearly to zero at three tile steps from its source. Local moisture is atmospheric humidity plus river and shoreline influences multiplied by their respective `ClimateSettings` boosts, clamped to 0–1. The demo uses a river boost of 0.20 and a shoreline boost of 0.16. Changing river density or length updates local moisture while precipitation and drainage remain stable. `LocalMoistureTerrain` displays the local moisture gradient on land, preserving water-body colors and the selected river overlay. Climate Preview shows atmospheric and local moisture separately, alongside temperature and precipitation.

Stage 9 classifies dry, moderate and wet land within cold, temperate and hot temperature bands using `ClimateSettings` cutoffs and the land-cover palette. Initial water tiles and final lakes and marshes retain their water classification. It also marks snow potential on cold land with moisture at or above the dry cutoff. `LandCoverTerrain` displays the classified land cover with the stage 8 river and water overlays. Climate Preview includes land cover and snow potential alongside the preceding climate maps.

Stage 10 applies asymmetric dune and noise-based tundra relief to plains and hills classified in stage 9. `ClimateReliefTerrain` exposes adjustable dune and tundra heights and wind direction. Relief fades to zero at tile boundaries and around the actual native river and overflow ribbon footprints. Water-classified tiles and mountains retain their base elevations. Final vertex arrays are derived from base meshes, so climate sampling and basin calculations continue to use base geometry. The stage 9 and 10 demo grids share moisture cutoffs of 0.68 and 0.85.

The hidden `ClimateReliefTerrain` grid executes through stage 11 once and supplies both the separate stage 10 preview and the final rendering panel. The rendering pass publishes water, marsh, river, shore-bank and river-mouth triangles through typed state. It also records channel crossings and junction directions alongside the river triangles. `RenderingTerrain` uses the existing climate surface profiles and vegetation assets, with blended land-cover textures, snow patches, and deterministic vegetation placement on the final terrain triangles. Plants avoid water tiles, steep slopes and the selected river and overflow corridors. Initial and generated water tiles render as complete flat hexagons, with a common elevation for each connected water body. Shore banks join the unchanged land edges to the water surface. Generated marshes retain their stage 6 clipped surfaces. River and overflow ribbons reuse the native procedural river renderer from the editable-rivers work (#211), including hex-edge routing by default, smoothed meanders, curved joins, tapering headwaters and runoff-dependent channel widths. The ribbons are clipped to the final terrain triangles and end at the shared edges of water hexagons. The demo root exposes surface profiles, vegetation enablement and vegetation density independently of upstream generation settings.

The demo grid layout follows a zigzag through the eleven stages, with stage 5 directly beneath stage 4.

```text
 1 →  2 →  3 →  4
                 ↓
 8 ←  7 ←  6 ←  5
 ↓
 9 → 10 → 11
```

Atmospheric precipitation influences river discharge. Rivers and lakes then increase local moisture, which influences climate classification and vegetation. Keeping atmospheric and local moisture as separate inputs prevents a river from increasing its own discharge through its local moisture contribution.

### Climate relief and rendering

Large landforms that influence drainage belong in base terrain generation. Climate-dependent landforms use a preliminary climate estimate for construction, followed by final temperature, atmospheric moisture and hydrology calculated from the completed base terrain.

Small dunes, tundra details and other surface relief are applied after land-cover classification. Recreate relief from base geometry whenever its inputs change so that repeated edits do not accumulate displacement. Protect selected river corridors and shorelines during this stage. River and lake rendering should use the final terrain geometry and the hydrological paths and water levels established earlier.

## Regeneration dependencies

| Changed input | Earliest affected stage |
| --- | --- |
| Terrain seed, tile layout, elevation biome settings, sea level, large relief features | Base terrain |
| Temperature seed or settings | Temperature field |
| Atmospheric moisture seed, prevailing wind | Atmospheric moisture and precipitation |
| River density or length | River channel selection |
| Authored river paths | Local moisture, climate relief and water rendering |
| River width | Water rendering; local moisture and climate relief when width influences them |
| Local river or shoreline moisture boost | Local moisture |
| Land-cover classification thresholds | Climate and land cover |
| Small-scale dune or tundra relief settings | Climate relief |
| Surface materials or vegetation density | Rendering and vegetation |

## Declarative terrain pass contracts

The eleven stages also have a machine-readable contract shared by ridge grids
and polyhedra. The YAML catalogs, native state types and generated C++
descriptors are implemented and compiled by the standalone, GDExtension and
Godot module builds. Existing terrain nodes still execute their native
generation methods. The next runtime integration will populate the shared
state from those nodes.

### Catalogs and native types

| Source | Responsibility |
| --- | --- |
| `terrain/passes.yaml` | Stable pass IDs, stage numbers, required data, owned outputs, consumed parameters and execution names |
| `terrain/data.yaml` | Data IDs, native C++ value types and declarations of external inputs |
| `terrain/parameters.yaml` | Portable parameter types, defaults, profile overrides, validation and Inspector hints |
| `terrain/profiles.yaml` | Engine-independent execution profiles, selected passes and native operation overrides |
| `terrain/adapters/godot.yaml` | Godot-specific asset mappings for adapter-owned parameters |
| `src/terrain/terrain_state.h` | Typed intermediate and final terrain results |
| `src/terrain/terrain_settings.h` | Portable terrain and noise settings, with separate adapter settings |
| `src/terrain/terrain_descriptors.h` | Types used by the generated pass, data and parameter registry |

YAML is the authoritative description of the pass contracts. For example, the
channel selection pass is declared as follows.

```yaml
- pass: river_channel_selection
  stage: 7
  name: River Channel Selection
  kind: analysis
  requires:
    - final_hydrology
    - final_water_classification
    - terminal_basins
    - wet_tiles
    - basin_routing
    - accumulated_runoff
  parameters:
    - channel_runoff_threshold
    - river_density
    - river_length
  produces:
    - selected_channels
    - river_proximity
    - shore_proximity
  execute: select_river_channels
```

The `requires` and `produces` lists reference data IDs. Each generated data ID
has exactly one producer. The caller supplies data marked `external: true`,
including authored biome assignments and river paths. A pass of kind
`analysis` derives semantic fields, while a pass of kind `transform` produces
geometry or rendering data. An `execute` name identifies the intended native
operation for future executor binding.

`parameters.yaml` contains a `parameters` mapping keyed by parameter ID, a
`types` mapping for reusable structured values such as noise, and a
`constraints` list for cross-parameter relationships. A shared parameter is
declared once and referenced by each consuming pass.

```yaml
parameters:
  river_density:
    type: float
    default: 1.0
    range: [0.25, 4.0]
```

The actual catalog contains all parameters and reusable types. Numeric ranges
are inclusive, with null endpoints indicating an unbounded side.
`exclusive_min` specifies a strict lower bound, and `order` describes vector
cutoff ordering. `inspector_range` is a presentation hint. `polyhedron_default`
and `demo_default` override the native ridge-grid `default` for their
respective profiles. Structured noise overrides inherit unspecified fields
from the declared noise type.

Adapter-owned parameter declarations contain portable empty asset defaults.
An engine adapter resolves asset identifiers from its own configuration. For
example, `surface_profiles` in the Godot adapter maps land-cover IDs to
Godot resources. The generated core catalog contains no Godot resource paths.

### State ownership and availability

`TerrainSettings` stores native value configurations. The generated
`make_terrain_settings` factory applies the YAML defaults for the native,
polyhedron or demo profile. `TerrainAdapterSettings` holds asset references
separately. The generated adapter defaults are portable, and a future adapter
loader will apply the selected engine's asset mapping.

`TerrainState` owns its data by value, using stable terrain-local integer tile
IDs as map keys. A grid can exclude tiles without renumbering the remaining
IDs. The same representation supports closed polyhedra with pentagonal and
hexagonal polygons. Base geometry records centers, corners, triangles and
summits. Final geometry owns separate triangles derived from the base.

Every result is represented by an optional typed value. A disengaged optional
indicates that the result is unavailable, including before the pass has run
or after its result is invalidated. An engaged empty container represents a
completed pass with an empty result, for example terrain without lakes or
selected river channels. Authored river overrides also distinguish an absent
override from an explicitly empty path collection.

The native types preserve initial water classification, initial routing and
initial accumulated runoff alongside basin-adjusted water, routing and runoff.
Selected channels own a separate routing result. This lets the executor
recompute a later pass using earlier data without mutating earlier results.
The trade-off is storage for intermediate results and copies of transformed
data. Retaining those results allows partial generation, incremental
regeneration and independent inspection of each stage.

### Dependency model

Pass dependencies are derived from data ownership, including references to
results produced several stages earlier. The simplified diagram below shows
the main dependency paths. Initial water classification and temperature can
both run after base terrain, and atmospheric moisture consumes both.

```text
                  Base terrain
                 /            \
       Initial water        Temperature
                 \            /
                  Atmosphere
                       |
               Drainage and runoff
                       |
                    Basins
                       |
                 River channels
                       |
    Authored rivers -> Local moisture
                       |
                   Land cover
                       |
                 Climate relief
                       |
             Rendering and vegetation
```

The direct pass dependencies in the current catalog are listed below. Stage
numbers refer to the generation stage table.

| Stage | Direct producer stages |
| --- | --- |
| 1 | — |
| 2 | 1 |
| 3 | 1 |
| 4 | 1, 2, 3 |
| 5 | 1, 2, 4 |
| 6 | 1, 2, 4, 5 |
| 7 | 4, 5, 6 |
| 8 | 1, 4, 7 |
| 9 | 1, 3, 6, 8 |
| 10 | 1, 6, 7, 9 |
| 11 | 1, 3, 4, 5, 6, 7, 8, 9, 10 |

External authored river inputs also feed climate relief and rendering
directly. The executor computes invalidation by finding passes that consume an edited
parameter or external result, walking the transitive dependencies and resetting
those passes' owned results. The remaining
available results can be reused.

Examples derived from the current declarations illustrate the expected
invalidation behavior.

| Changed input | Direct consumers | Affected stages |
| --- | --- | --- |
| Biome noise | 1 | 1–11 |
| Temperature frequency | 3 | 3–11 |
| Moisture frequency | 4 | 4–11 |
| River density | 7 | 7–11 |
| Authored river paths | 8, 10, 11 | 8–11 |
| River width | 10, 11 | 10–11 |
| Temperature cutoffs | 9, 11 | 9–11 |
| Vegetation density | 11 | 11 |
| Surface profiles | 11 | 11 |

The executor uses these dependencies to invalidate affected outputs and reuse
the remaining results. Its trace records the status and execution time of each pass.

[Terrain validation](terrain_validation.md) describes the optional checks that
consume published outputs from these passes.

### Catalog checks and C++ generation

The standalone Python validator checks declaration shapes, duplicate keys and
IDs, declared input and parameter references, unique data producers, missing
producers, dependency cycles, parameter defaults and constraints, and adapter
ownership. The generator produces typed C++ descriptors ahead of compilation.
Native member mappings check compatibility during C++ compilation, including
the optional state types and settings fields.

Generated `TerrainPassId` values use the existing stage numbers. Data and
parameter IDs have stable symbolic names, while their numeric enum ordinals
are internal. The generated `terrain_passes`, `terrain_data`,
`terrain_parameters`, `terrain_noise_fields` and
`terrain_parameter_constraints` arrays provide the catalog metadata.
`TerrainDataTraits` binds each data ID to a typed optional state member.
`TerrainParameterTraits` supplies typed profile defaults and applies values
to their native settings fields.

Build-time generation provides validation and typed integration without
requiring a YAML interpreter in the terrain runtime. It also provides a
foundation for Inspector groups derived from direct parameter consumers,
dependency diagrams and timing diagnostics using stable pass IDs and names.

From the repository root, validate the catalogs and run the standalone tests.

```sh
python3 terrain/generate.py
python3 -m unittest discover -s terrain -p 'test_*.py'
scons test
```

SCons automatically generates
`.cache/terrain/generated/terrain_catalog.generated.h` before compiling its
consumers. Changes to the catalogs, adapter declarations or generator scripts
trigger regeneration. Identical generated content preserves the file
timestamp. For manual inspection, run the generator with
`--output-dir .cache/terrain/generated`.

### Runtime migration and engine adapters

The current ridge grid stores base geometry and stage results in a mixture of
native containers, Godot arrays and dictionaries. It also prepares water
surface previews in basin processing and river ribbon previews during climate
relief. The target contract assigns final surface geometry to the rendering
and vegetation pass while retaining the existing native river routing and
ribbon algorithms. Polyhedra currently use a shorter generation sequence with
terrain-local IDs, unweighted runoff, basin processing and a separate climate
overlay. Their migration needs to preserve existing behavior until the shared
passes support the corresponding topology and runoff mode.

The portable native types reuse the existing biome classification, climate
classification, geometry, routing, water and basin structures. Noise sampling,
Godot arrays and dictionaries, mesh construction, materials and scene nodes
still require extraction or conversion at the engine boundary. Portable noise
configurations describe sampling algorithms and parameters without retaining
Godot resource handles. Shared native noise sampling will ultimately ensure
that identical settings produce identical terrain across engine adapters.

The next migration steps are:

1. The existing ridge grid and polyhedron generation now expose value-owned
   `TerrainState` snapshots. These snapshots can be inspected independently
   of the live nodes.
2. Gradually move ownership and native operations into the state contract in
   generation order. Bind execution names to native functions and implement a
   dependency-aware executor with explicit result availability, full generation
   and incremental regeneration. Preserve authored inputs, unweighted runoff
   fallbacks, and base/final geometry separation.
3. Have the Godot adapter consume the generated results to update grid and tile
   objects, terrain surfaces, water and river meshes, materials and vegetation.
   Other engines can consume the same geometry and semantic results through
   their own adapters.
4. Verify deterministic edit sequences, equivalence of full and incremental
   generation at identical settings, reuse of unaffected intermediate
   results, and existing Godot rendering and diagnostics. Use metadata to
   report pass timings and organize Inspector controls.


### Reviewing existing terrain state snapshots

Both native terrain nodes expose `get_terrain_state_snapshot()` in C++ and
`get_terrain_snapshot_summary()` in GDScript. The summary uses the generated
DSL catalog to list available field IDs and their counts. Read it after a
completed generation or from a stage grid in the generation demo, for example:

```gdscript
var terrain = get_node("ClimateReliefTerrain")
print(terrain.get_terrain_snapshot_summary())
```

The `available` array distinguishes an absent field from a produced empty field.
`counts` contains the number of entries in each available field (tiles, paths,
triangles or basins depending on the field). Water classification counts bodies,
water surface geometry counts tile surface entries, and topology counts one.
`tile_count`, `basin_count`, `river_segments` and `land_cover_counts` provide
aggregate diagnostics. Land-cover counts use native enum values as keys.
The summary traverses the completed state directly. A C++ snapshot is an
independent value copy and can outlive subsequent regeneration.

| Stage | Ridge grid | Polyhedron |
| --- | --- | --- |
| 1 | Base geometry, biomes, hydrology and topology | Same, with closed topology and local hexagon-then-pentagon IDs |
| 2 | Initial water classification | Unavailable separately |
| 3 | Temperature with climate settings | Combined climate overlay, only complete per-tile samples |
| 4 | Atmospheric moisture and precipitation with climate settings | Unavailable |
| 5 | Initial routing, local and initial accumulated runoff | Initial unweighted routing with native runoff counts |
| 6 | Basins, final hydrology and water, wet tiles, revised routing, accumulated runoff and water levels | Native combined basin and water results, without separate runoff or water-level fields |
| 7 | Selected channels, river and shore proximity | Native combined routing and sparse river proximity |
| 8 | Local moisture with climate settings | Combined overlay, only complete per-tile samples |
| 9 | Land cover and snow potential with climate settings | Native land cover with climate settings |
| 10 | Actual final tile triangles | Actual tile triangles, unchanged by climate |
| 11 | Native rendered river and water/marsh triangles | Native rendered river and basin triangles |

Authored ridge biome and river overrides are captured independently. Missing
climate settings leave climate-specific results unavailable. A completed empty
layout exposes empty base fields. Both terrain layouts preserve independent
base and final geometry; rendering results describe native river and water
meshes, including empty river geometry when display is disabled. Ridge grids
can also publish separate shore banks and river mouths. Ridge grids can also publish typed substrate, blend-neighbor and snow attributes.
Ridge grids also publish typed vegetation instances when enabled. The snapshot getter reads existing
results and does not trigger generation; reads during an unfinished update
return unavailable results. The generated execution profiles now govern generation order and result
ownership. Native Godot mesh operations remain within their profile bindings.


### Execution profiles and conditional availability

The pass DSL distinguishes mandatory inputs from inputs with a declared fallback.
For example, drainage uses unit runoff when precipitation is unavailable:

```yaml
optional_requires:
  precipitation:
    fallback: unit_runoff
```

Optional inputs still create dependencies on their producers and participate in
invalidation. A pass can declare `when: climate_enabled`. The condition refers
to a consumed portable boolean parameter. A skipped pass leaves outputs absent.
`optional_produces` identifies results which may remain unavailable following a
successful operation, such as a polyhedron climate field with incomplete samples.

The ridge-grid profile uses every declared pass. The polyhedron profile selects
its native supported sequence and overrides operation bindings, inputs and outputs
where the existing closed-terrain behavior differs. Its drainage is unweighted,
and climate sampling uses the combined native overlay. Generated execution IDs
and profile descriptors give the executor typed bindings while keeping the YAML
catalog authoritative. The generator validates each effective profile's output
ownership, mandatory inputs, conditional availability and dependency order.


### Live ridge-grid execution

Ridge grids now use a persistent `TerrainExecutor` with the generated
`ridge_grid` profile. The Godot adapter reads resolved settings and resource
values, supplies authored inputs, and binds each execution ID to its existing
native operation. A parameter or authored-input edit invalidates its consuming
passes and their dependency closure. Stage limits discard later results and
increasing the limit runs the missing passes. Conditional climate passes are
skipped when climate is disabled; drainage retains the native unit-runoff
fallback. Snapshot reads return a copy of the executor's completed typed state.

The native tile-layout and mesh creation entry points still prepare their Godot
objects before invoking the base terrain binding. Existing shader/texture
setters retain their native rebuild behavior. The native operation bindings
publish the corresponding typed outputs while their legacy arrays, dictionaries
and mesh storage continue to support the existing previews and renderer. These
containers will be retired as their consumers migrate in subsequent checkpoints.
Polyhedra now use their generated closed-terrain execution profile as described
below.

Inspect an actual generation trace from any native ridge grid, including a
stage grid in the generation demo:

```gdscript
var terrain = get_node("ClimateReliefTerrain")
for entry in terrain.get_terrain_execution_trace():
    print(entry.name, " ", entry.status, " ", entry.milliseconds, " ms")
```

The trace uses generated pass names, stable stage numbers and status values
`executed`, `reused`, `skipped`, `failed`, and `blocked`. Timing measures the
actual operation and typed output capture. An unchanged request reuses completed
results; river-width edits affect relief and rendering, river-density edits
start at channel selection, and climate seed edits start at temperature.


### Base terrain and climate ownership

The ridge base pass now constructs its typed geometry, biome, topology and
hydrology fields directly from the native base meshes. Initial water classification
reads the typed hydrology and topology. Legacy previews and subsequent native
operations read these fields from the executor; Godot triangle arrays are
reconstructed at the preview and relief boundaries as needed.

The temperature and atmosphere passes also directly produce typed tile-ID maps.
Their portable climate functions consume base geometry, initial water classification,
temperature and resolved settings as appropriate. A sampling callback supplies
normalized climate samples from the existing Godot `ClimateSampler`. This allows
other adapters to supply noise sampling while retaining the same climate formulas.
The portable grid latitude and distance math uses single precision, matching the
existing single-precision Godot build. The public packed-array previews are
independent conversions in native tile traversal order, including sparse IDs.
Drainage reads typed precipitation directly and retains the native unit runoff
fallback when the climate passes are disabled.


### Typed runoff, basin and channel ownership

The ridge drainage, basin and channel passes now produce their typed fields
using portable functions that call the existing native river routing, terminal
basin and channel selection algorithms. Initial routing and runoff remain
independent of basin-adjusted routing, promoted water tiles and selected channels.
Unit runoff uses the original native basin thresholds (24 and 80) and native
channel threshold scaling; precipitation-derived runoff uses the configured
thresholds. The optional precipitation dependency declares this mode in YAML
for basin processing, channel selection and rendering. The final accumulated
runoff retains all original local contributions, including promoted lake tiles.

Godot drainage, water and channel preview dictionaries are converted from the
executor state in the original tile traversal order. The basin surface geometry
is still prepared at the existing native mesh operation boundary, because the
renderer and previews use those actual triangle arrays. The existing C++
`hydrology_terrain()`, `water_features()` and `river_routing()` accessors preserve
live-reference behavior through lazily populated compatibility views, refreshed
at generation completion. They are not used by the pass executor.


### Typed local climate and final terrain relief

Local moisture and land cover now use portable typed algorithms. Authored river
paths are projected from the typed external input when needed; an explicitly
empty override suppresses procedural river influence, while a missing override
uses the generated river proximity. Land cover consumes the independent base
biome and adjacency fields, typed climate values and wet tiles, including the
existing tundra-neighbor and snow rules. Godot compatibility previews and the
climate overlay convert these typed results in native traversal order.

Relief consumes typed cover, routing, wet tile, overflow and runoff fields. The
existing mesh/river footprint and continuous dune algorithms remain native
adapter operations, including authored river protection. The final triangle
map is published independently of base geometry. The adapter tracks changed
tile IDs and restores original triangles from the typed base state before
reapplying relief or lowering the stage limit. The native river ribbon preview remains cached for stage 10 compatibility;
the legacy relief preview dictionary is reconstructed from typed state. Stage 11
consumes explicit final geometry and the native ribbon, and renders published
typed triangles. Basin preview geometry is reconstructed using base triangles. Disabled climate clears
relief and leaves final geometry equal to the base geometry.


### Live closed-terrain execution

Prism, noise and ridge polyhedra use the generated `polyhedron` profile:

| Stage | Native operation |
| --- | --- |
| 1 | Construct the native tile meshes and typed base geometry, biomes and closed hydrology |
| 5 | Run native unweighted drainage, retaining contributing-tile counts |
| 6 | Process terminal basins and classify final water |
| 7 | Publish the basin-adjusted native channel flags and sparse river proximity |
| 9 | Sample the combined climate overlay when climate is enabled |
| 10 | Copy the actual base triangles into independently owned final geometry |
| 11 | Prepare actual native river, lake and marsh meshes |

The profile's mesh style and prism radial heights are portable parameters in
`parameters.yaml`, alongside the existing native noise and ridge settings.
The Godot settings adapter reads the actual node subclass and resource values.
The native algorithms retain their original unweighted routing thresholds and
combined climate semantics. Temperature and local moisture are present only
when every tile has an actual climate sample. Atmospheric precipitation,
separately accumulated runoff, shore proximity and snow remain unavailable.

Climate edits invalidate the combined climate pass only. Render toggles and
normal settings refresh the rendering pass. Full native shape rebuilds preserve
the established local hexagon-then-pentagon ID order. Both terrain layouts expose
`get_terrain_execution_trace()` through the same generated metadata adapter.


### Reviewing pass execution

Open the generation stages demo and select its root node. The Inspector's
**Print Pass Traces** button prints each native grid's most recent pass trace
in the Output panel, including reused, executed or skipped passes and execution
duration in milliseconds. The relief grid reports all eleven passes. The root
Inspector's Render Rivers, Shore Banks Enabled, Climate Surface Enabled and
Surface Blend Width, Vegetation Enabled and Vegetation Density settings invalidate only stage 11. The final panel consumes `get_render_geometry()`, with final
triangles and shore banks addressed by stable local tile IDs. The stage 10
preview remains available. Material profile edits update the Godot material adapter without native
terrain regeneration. The final panel instantiates plants from the published asset IDs and transforms.

The integration reference fixture compares native previews and actual tile and
river mesh vertices with a tolerance of 0.0001. It also checks full versus
incremental generation, including stage 11 surface attributes and vegetation,
through the normal GDExtension smoke suite. An empty ridge layout completes
only the base pass. Restoring tiles makes downstream outputs available again.


### Stage 11 rendering contract

The rendering pass owns terrain-local river ribbons, water and marsh triangles,
land-tile-keyed shore banks and river-mouth transition triangles. Final terrain
triangles remain owned by the relief pass. The surface attribute contract
records substrate cover, one optional neighbor ID per edge in base corner
order, blend radii and snow state. Vegetation instances carry local tile IDs,
portable plant identifiers, positions, rotations in radians and scales.

The YAML demo defaults enable shore transitions, climate surface attributes,
vegetation and rivers. The native defaults retain existing behavior. Surface
attributes are produced when enabled and absent when disabled or unsupported.
The producer preserves shared edge slots, exposed-water substrate cover, blend
radii and snow heights derived from final triangles, including a snow-free
grassland fallback when climate is unavailable. Vegetation is absent when disabled and an enabled vegetation producer with no qualifying plants returns an empty collection. Closed polyhedra retain their geometry-only rendering profile.
The Godot adapter catalog maps plant IDs to existing scene and model resources;
these paths are excluded from generated core descriptors. Material texture
creation and resource resolution belong to the renderer. River display, shore transitions, climate surface enablement and blend width
are connected to the native rendering pass. Material resource edits and
proximity texture rasterization remain adapter operations. The native vegetation
producer retains the Godot random sequence seeded from each tile's snapped
XZ center. Species selection, placement attempts, wet clearance, slope and
peak checks, and transform variation operate on typed terrain triangles.
The Godot renderer resolves plant assets and instantiates the published transforms.
The final panel retains the material inputs needed for resource-only edits and
the resulting scene nodes. It consumes the projected geometry and vegetation
data during each rendering update. The persistent native executor owns the
completed pass outputs, including separate base and final triangles. Legacy
C++ live-reference views are populated lazily when callers request them, and
the stage 10 river ribbon retains its independent preview lifetime.
