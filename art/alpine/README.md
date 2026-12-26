# Alpine models

Open `alpine.blend` in Blender 5 to edit the 21 mesh assets. Each object is marked as an asset and arranged for browsing. Its name matches a file in `project/assets/alpine`. The library was created from the approved valley meshes.

To replace a model, export the selected mesh at the world origin as glTF Binary with Y up, normals, materials and linear vertex colors (COLOR_0). Preserve the mesh origin and scale. The lodge chimney smoke and mine light are attached separately by the demo. Godot applies the color attribute through the shared import hook. Inspect changes in `project/demo_terrain/valley/alpine.tscn`.
