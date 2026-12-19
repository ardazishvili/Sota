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

Stage 11 consumes the stage 10 vertex arrays directly. `RenderingTerrain` uses the existing climate surface profiles and vegetation assets, with blended land-cover textures, snow patches, and deterministic vegetation placement on the final terrain triangles. Plants avoid water tiles, steep slopes and the selected river and overflow corridors. Initial and generated water tiles render as complete flat hexagons, with a common elevation for each connected water body. Shore banks join the unchanged land edges to the water surface. Generated marshes retain their stage 6 clipped surfaces. River and overflow ribbons reuse the native procedural river renderer from the editable-rivers work (#211), including hex-edge routing by default, smoothed meanders, curved joins, tapering headwaters and runoff-dependent channel widths. The ribbons are clipped to the final terrain triangles and end at the shared edges of water hexagons. The rendering node exposes surface profiles and vegetation density independently of upstream generation settings.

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
