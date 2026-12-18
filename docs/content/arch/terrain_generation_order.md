# Terrain generation order

Proposed architecture for ridge grids and polyhedra, tracked in [#214](https://github.com/ardazishvili/Sota/issues/214).

The generation sequence separates base terrain, hydrology, climate, and final surface geometry. Each stage consumes the results of earlier stages. A property change should regenerate the stages that depend on that property, using the same inputs as a fresh generation.

![Proposed terrain generation order](/pics/terrain_generation_order.png)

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

### Temperature, moisture and runoff

Temperature and atmospheric moisture can initially use the existing deterministic climate sampler. The model can later incorporate prevailing winds and elevation-driven precipitation (#190). Existing uniform runoff can remain until a precipitation-based runoff model is introduced.

Stage 3 of the generation demo prototypes a normalized temperature field in GDScript on top of stage 2. Temperature increases from the north edge to the south edge of this bounded northern-hemisphere grid, with seeded noise and cooling proportional to the highest base-terrain vertex on each tile. Land tiles display the temperature gradient, and water tiles retain their stage 2 water-body colors. The prototype calculates one temperature per tile, including water, and uses `ClimateSettings` for the seed, frequency and elevation cooling. Select `TemperatureTerrain` in the scene tree and open Climate Preview to inspect the temperature map before land cover and moisture are generated.

Stage 4 prototypes atmospheric moisture and precipitation in GDScript. Seeded moisture noise provides background humidity. Initial ocean tiles supply additional atmospheric moisture that attenuates with distance inland, using four tile diameters as the decay length. Normalized precipitation is estimated from humidity and the stage 3 temperature field, with cooler air permitting a greater fraction of available humidity to precipitate. These are preliminary estimates pending wind transport and rain-shadow modeling in #190. Local river and lake moisture contributions belong to stage 8. `AtmosphereTerrain` displays atmospheric moisture on land and preserves water-body colors. Climate Preview shows the temperature, atmospheric moisture, and precipitation maps independently.

Stage 5 reuses Sota's C++ routing algorithm to find downstream links on base terrain. The GDScript prototype uses stage 4 precipitation as the local runoff contribution of each land tile and accumulates it along those links. Native contributing-tile counts determine the order of accumulation. Water outlets and sinks terminate the current routing. The runoff visualization uses a square-root scale relative to the maximum accumulated runoff, with arrows for downstream directions and diamonds for sinks. Select `DrainageTerrain` in Water Preview to inspect the drainage map.

Stage 6 uses accumulated runoff from stage 5 to classify interior sinks as infiltration, marshes or lakes. The demo exposes adjustable marsh and lake runoff thresholds (0.35 and 5 normalized precipitation units by default, chosen for its small 61-tile grid). The native basin-filling algorithm finds the surface elevation, flooded tiles and an overflow path for lakes when available. It operates on copies of the stage 5 data, reclassifies water bodies and updates drainage after overflow; the GDScript prototype accumulates precipitation again along the updated links. Existing base geometry remains the source for temperature and atmospheric moisture. The demo displays the generated basin footprints and clipped water surfaces, with orange overflow arrows. Select `BasinTerrain` in Water Preview for generated lake, marsh and overflow counts. River channel selection follows in stage 7.

Stage 7 selects river channels from the completed stage 6 drainage and precipitation-derived runoff, reusing the native outlet-to-headwater selection algorithm. The prototype uses a runoff threshold of 1 precipitation unit, divided by the river density setting, and a target length of eight segments multiplied by the river length setting. It excludes routes inside water bodies and allows explicit lake overflow links to become downstream channels. Stages 6 and 7 share a basin settings resource so changes to the basin thresholds propagate to channel selection. `ChannelTerrain` highlights selected channels in blue, retains the remaining drainage arrows and provides river proximity for stage 8. Water Preview exposes the selected segments and existing river controls. The river overlay is schematic, with the final river mesh reserved for rendering.

Stage 8 adds local moisture to the atmospheric humidity established in stage 4. The prototype uses the existing native proximity calculation for selected river channels and final water bodies, including generated lakes and marshes. Each influence falls linearly to zero at three tile steps from its source. Local moisture is the atmospheric humidity plus the river and shoreline influences multiplied by their respective `ClimateSettings` boosts, clamped to 0–1. The demo uses a river boost of 0.20 and a shoreline boost of 0.16. Stages 7 and 8 share channel settings, so regulating river density or length updates local moisture while precipitation and drainage remain stable. `LocalMoistureTerrain` displays the local moisture gradient on land, preserving water-body colors and the selected river overlay. Climate Preview shows the atmospheric and local moisture maps separately, alongside temperature and precipitation.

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

Large landforms that influence drainage, such as large dunes (#204), belong in base terrain generation. If they require climate information, use a preliminary climate estimate to construct them, then calculate final temperature, atmospheric moisture and hydrology from the completed base terrain. Define the preliminary pass explicitly when implementing those landforms.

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

Each edit invalidates its dependent stages. Independent results remain reusable. For example, changing river length reselects channels from completed drainage, updates local moisture and land cover if affected, rebuilds climate relief, and renders the network on the final terrain. Downstream links, accumulated runoff and terminal basins remain stable. This sequence provides the basis for resolving #206 and #207.

## Verification

- Generate the same terrain with identical final settings using different property-edit sequences and compare stage outputs.
- Verify that terrain edits recompute hydrology, while channel selection preserves drainage and basin data.
- Verify that temperature and moisture changes propagate to their dependent stages.
- Check rendered river continuity and shoreline alignment after relief changes.
- Use standalone tests for deterministic calculations, Godot tests for regeneration paths, and terrain phase logging for stage timings.
