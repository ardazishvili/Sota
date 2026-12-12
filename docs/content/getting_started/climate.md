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
