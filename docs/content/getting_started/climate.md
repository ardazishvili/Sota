# Climate settings

Assign a `ClimateSettings` resource to **Climate Settings** on a ridge hex grid or polyhedron. In the Godot editor with the Sota plugin enabled, select the terrain node and open **Climate Preview** in the bottom panel. The Climate Zones demo (`res://demo_terrain/climate_zones_demo.tscn`) provides cold, temperate, and hot examples.

## Climate Preview

- **Land cover** shows the assigned climate category and the number of tiles in each category.
- **Temperature** shows the value used for classification, from cold (0, blue) to hot (1, red). Temperature comes from spatial noise and optional elevation cooling.
- **Moisture** shows the value used for classification, from dry (0, brown) to wet (1, teal). It includes any applicable river and shoreline boosts.

Temperature and moisture are normalized values. Water tiles are gray on both maps because they have no land climate sample. Use the scalar maps to see changes to the underlying fields and the land-cover map to see which tiles cross a cutoff.

## ClimateSettings resource

| Parameter | Default | Effect |
| --- | --- | --- |
| Seed (`seed`) | 0 | Controls both noise patterns. The same seed and settings reproduce the patterns on the same terrain. **Randomize Seed** chooses a new seed. |
| Moisture frequency (`moisture_frequency`) | 0.10 | Lower values give broader moisture regions. Higher values vary moisture over shorter distances. Use a positive value. On a ridge grid with latitude moisture enabled, this controls the variation in the gradient when moisture irregularity is above zero. |
| Temperature frequency (`temperature_frequency`) | 0.07 | Lower values give broader temperature regions. Higher values vary temperature over shorter distances. Use a positive value. |
| Moisture cutoffs (`moisture_cutoffs`) | (0.30, 0.60) | Values below the first cutoff are dry. Values from the first up to the second are moderate. Values at or above the second are wet. |
| Temperature cutoffs (`temperature_cutoffs`) | (0.25, 0.75) | Values below the first cutoff are cold. Values from the first up to the second are temperate. Values at or above the second are hot. |
| Elevation cooling (`elevation_cooling`) | 0 | Reduces normalized temperature per unit of tile summit elevation above the terrain datum. The datum is sea level on grids and the base sphere on polyhedra. Use a nonnegative value. Zero disables cooling. |
| River moisture boost (`river_moisture_boost`) | 0 | Adds up to this much normalized moisture based on proximity to rivers. Range 0–1. Zero disables the boost. |
| Shore moisture boost (`shore_moisture_boost`) | 0 | On ridge grids, adds moisture near water tiles, including lakes. Range 0–1. Zero disables the boost. |

Each cutoff pair must be strictly increasing within 0–1. Cutoffs change the land-cover categories while leaving the values on the temperature and moisture maps unchanged.

Climate Preview exposes the seed, frequencies, cutoffs, and ridge-grid shore moisture boost. Edit elevation cooling and river moisture boost on the resource in the Inspector.

## Ridge grid options

| Parameter | Effect |
| --- | --- |
| Latitude moisture (`latitude_moisture`) | Uses a north-to-south moisture gradient in place of the base moisture noise. With zero irregularity, the base gradient runs from 0 at the north edge to 0.8 at the south edge, before water-related boosts. |
| Moisture irregularity (`moisture_gradient_irregularity`) | Varies the shape and width of the moisture bands when latitude moisture is enabled. Range 0–1. Zero gives straight bands. Climate Preview exposes this control when latitude moisture is on. |
| Restrict tundra neighbors (`restrict_tundra_neighbors`) | Changes a tundra tile to boreal forest if it borders land outside tundra, boreal forest, and cold desert. The scalar map values stay the same. |

## Land-cover categories

| Temperature | Dry | Moderate | Wet |
| --- | --- | --- | --- |
| Cold | Cold desert | Tundra | Boreal forest |
| Temperate | Desert | Grassland | Temperate forest |
| Hot | Hot desert | Savanna | Tropical forest |

## Caribbean coastline

Open `res://demo_terrain/caribbean/caribbean.tscn` and select **Caribbean**. Run the scene to see surf, spray and the moored skiff move together. The editor shows a still frame. Use the root Inspector to change the coast. The demo expects its six-ring grid and six subdivisions per edge.

| Control | What to try |
| --- | --- |
| Layout | **Authored** keeps two beaches and a limestone headland. **Procedural** places alternating stretches of sand and cliff along the same waterline. Try Shoreline Seed 230. |
| Displacement | Set it to zero to inspect the smoothed outline. Increase it to vary the waterline while keeping open endpoints fixed. |
| Profile and Cliff Height | In Authored mode, switch between sand, rock and mixed banks. The beached skiff disappears when no sandy landing fits. |
| Procedural shoreline | Set minimum and maximum lengths in tile diameters, then adjust playa width, cliff height and transition length. A coast too short for the ranges uses a single profile. |
| Tropical water | Clear **Use Shoreline Seed** to change the water seed independently. **Seabed** shows the underwater relief. **Water Effects** controls surface motion and foam. A wave speed of zero pauses the simulation. |
| Vegetation | Toggle palms and other plants independently. **Palm Scale** changes their size at the existing planting sites. |

### How the demo builds the coast

`RidgeHexGrid.get_shoreline_paths()` returns ordered paths in the grid's local XZ plane. Closed paths repeat their first point. `SotaShoreline` rounds the paths twice and maps shared land and water vertices to the same samples.

- `CoastalSegments` scores seeded beach and cliff arrangements. `CoastalProfile` combines these runs with the coast curves, wet sides and bank elevations. It also evaluates authored beach widths and cliff weights from the scene settings.
- `CoastalSurface` builds the land, submerged strip, water data, seabed and spray. `CoastalWater` caches distances to shore and assembles the ocean and seabed meshes. A water seed edit reuses the outline. A profile edit with the same outline and water seed keeps the seabed.
- `CoastalPlacement` calculates plant transforms and boat sites. `CoastalInstances` replaces land meshes, reuses palm nodes and fills the vegetation MultiMeshes.

The scene supplies Inspector settings, materials and models. Native geometry and placement query the same profile directly. These changes leave the grid's water classification, drainage and original render snapshot intact. Other scenes keep their own shoreline rendering.

The editable models live in `art/caribbean/caribbean.blend`. See `art/caribbean/README.md` for export settings. After changing assets, let the editor finish importing them before running the checks.

### Checks

From the repository root, use a Godot 4.7 editor executable with the Sota extension built. Omit `--headless` from the first command to also verify the rendered MultiMesh transforms. The second command needs a graphics display. It freezes the waves and saves overhead, oblique and detail views in `.cache/caribbean-current-*.png`.

```sh
godot --headless --path project --script ../tests/caribbean.gd
godot --path project --resolution 1200x800 --script ../tests/caribbean_views.gd
```
