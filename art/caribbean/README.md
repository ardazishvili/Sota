# Caribbean models

Open `caribbean.blend` in Blender 5 to edit the 26 meshes from the approved Caribbean scene. Each object is marked as an asset and named after its GLB in `project/assets/caribbean`. The two skiffs carry different equipment. The palm and other plant variants use zero-based indices.

To replace a model, select its single object, clear its location with Alt+G and export only the selection as glTF Binary. Keep the existing origin, scale, Y-up conversion, custom normals and materials. Export the active `Palette` vertex colors as linear COLOR_0. Undo the location change to restore the library layout.

The shared import hook in `project/assets/alpine/import_colors.gd` enables vertex colors in Godot. The Caribbean scene applies its own shader to both skiffs. Inspect the result in `project/demo_terrain/caribbean/caribbean.tscn`.
