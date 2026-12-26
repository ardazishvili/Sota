# Alpine valley

Open `res://demo_terrain/valley/alpine.tscn` in the Godot 3D editor after building the Sota extension and importing the project. Press **F6** to view the valley through the fixed orthographic camera. Chimney smoke starts only at runtime.

## Shape the valley

Select **Terrain**. Shape changes the peak mix, while Connection reroutes the northern ridge. Height, Width and Crest Rounding adjust the skyline. For the broad runoff channels shown here, use Erosion 0.5, Gully Density 0.8 and Gully Width 6. Snow Coverage changes the material without rebuilding the mesh.

Keep the size-5 grid and its 91 tiles. The two ranges use tile indices in the Layout metadata of `alpine_layout.tres`. Edit the curves on **ValleyRiver** and **FoothillCreek** to move the channels. Keep the terrain, settlement and main river origins aligned. The terrain and river share a vertical scale of 1.65.

## Edit the scenery

- Edit buildings in `alpine_settlement.tscn`. The bridge follows the river near the **crossing** point in the Settlement metadata. Adjust the **paths** metadata on Settlement when moving buildings, then reload the scene to regenerate the pads and paths.
- Edit the [Blender library](../../../art/alpine/README.md) to change a model. Godot imports the GLBs from `res://assets/alpine/`. The native grid reads `alpine_models.tres` and assigns one MultiMesh per model variant.
- Tune the palette in `alpine_terrain.tres` and `alpine_river.tres`. Adjust the sun in `alpine_lighting.tscn` and ambient light in `alpine_environment.tres`.

## Native generation

The native `MountainChainGrid` passes the authored ranges and Inspector values to `MountainSurface`, which shapes the mesh, simulates runoff and carves the native River channels. `TerrainSites` aligns the bridge, grades the pads and trails, paints the cover map and clears space around structures. `TerrainScatter` computes vegetation and rock transforms and filters obstacles. The scene reuses the cover texture and MultiMesh buffers across edits.
