# Sota

**Build editable 3D hex maps and tile-based planets in Godot 4.** Generate terrain for a strategy game, shape a mountain range in the Inspector, or change individual tiles from GDScript.

[Try the valley](#try-the-alpine-valley) · [Explore the Caribbean coast](#explore-the-caribbean-coast) · [All demos](#explore-the-demos) · [Documentation](https://sota.readthedocs.io/en/latest/) · [Releases](https://github.com/ardazishvili/Sota/releases)

![Sota in the Godot editor. A river winds between two snowcapped mountain ranges, past forest clearings and a small village with a wooden bridge.](docs/pics/final.png)

*The [alpine valley](project/demo_terrain/valley/README.md) spans 91 hexes. The ridge routes, river curves and village are hand-placed. Sota shapes the slopes, carves the riverbeds and scatters trees and rocks across the terrain.*

## Try the alpine valley

Use the standard **Godot 4.7** editor and build the extension from the same checkout as the demo. The alpine scene is newer than the v0.12 release.

### 1. Build the extension

You’ll need Git, a C++20 compiler and Python 3 with pip. Clone the repository with its Godot C++ bindings.

```sh
git clone --recurse-submodules https://github.com/ardazishvili/Sota.git
cd Sota
```

If you’re trying a pull request, check out its branch now. Run `git submodule update --init --recursive` after switching branches or if you cloned without submodules.

**Linux x86-64**

```sh
python3 -m venv .cache/venv
.cache/venv/bin/python -m pip install scons -r terrain/requirements.txt
.cache/venv/bin/scons platform=linux target=editor arch=x86_64 -j4
```

**Windows x86-64** (PowerShell)

```powershell
py -m venv .cache\venv
.\.cache\venv\Scripts\python.exe -m pip install scons -r terrain\requirements.txt
.\.cache\venv\Scripts\scons.exe platform=windows target=editor arch=x86_64 -j4
```

### 2. Open the scene

1. In Godot’s Project Manager, import [`project/project.godot`](project/project.godot) and wait for the assets to finish importing.
2. Open [`res://demo_terrain/valley/alpine.tscn`](project/demo_terrain/valley/alpine.tscn).
3. Press **F6** to run the current scene and see the valley through its fixed camera.

### 3. Reshape the skyline

Stop the scene and select **Terrain** in the Scene dock. Change **Connection** from **Original** to **Fork** and watch the northern ridge split. Then drag **Snow Coverage** down to expose the rock beneath the snow. You can do both in the editor without writing code.

## Explore the Caribbean coast

![Two fishing boats off a tropical coastline with palm groves, pale beaches and turquoise shallows.](docs/pics/caribbean.png)

*A limestone headland separates two sandy beaches. Sota smooths the edges of the water hexes into a continuous shoreline while preserving the map’s drainage.*

After [building the extension](#1-build-the-extension) and importing the project, open [`res://demo_terrain/caribbean/caribbean.tscn`](project/demo_terrain/caribbean/caribbean.tscn). Press **F6** to watch waves break against the cliffs and the moored skiff rock with the swell.

Stop the scene and select **Caribbean** in the Scene dock. Switch **Layout** from **Authored** to **Procedural** and set **Shoreline Seed** to **230**. Watch where the beaches, cliffs and boats move. Try the [coastline controls](docs/content/getting_started/climate.md#caribbean-coastline) to adjust beach widths, cliff heights and waves.

## Explore the demos

All scenes below are in the same Godot project. Open one in the editor to explore a different part of Sota.

| I want to… | Open this scene |
| --- | --- |
| Shape beaches and cliffs along a tropical shoreline | [Caribbean coast](project/demo_terrain/caribbean/caribbean.tscn) |
| See how elevation, drainage and climate shape a map | [Terrain generation stages](project/demo_terrain/generation_stages_demo.tscn) |
| Explore a river network around a lake | [River network](project/demo_terrain/river_network_demo.tscn) |
| Compare vegetation and ground cover across climates | [Climate zones](project/demo_terrain/climate_zones_demo.tscn) |
| Wrap a grid of hexagons and pentagons around a planet | [Ridge planet](project/demo_polyhedron/polyhedron_ridge_scene.tscn) |
| Work with individual cells in a honeycomb | [Honeycomb](project/demo_honey/honey_scene.tscn) |
| Change mesh heights with noise from GDScript | [Terrain API](project/demo_api/terrain_api.tscn) · [Example script](project/demo_api/scripts/rect_hex_grid_api_test.gd) |

## Use Sota in your own project

Sota runs as a **GDExtension** in the standard Godot editor. After building, copy [`project/addons/sota`](project/addons/sota) into your project’s `addons` folder, including the compiled library in `bin`. Add a `RectHexGrid` node to a 3D scene and set its width and height in the Inspector.

The [build guide](docs/content/getting_started/build.md) also covers export builds and compiling Sota directly into Godot as a C++ module.

## Join the project

- [Report a bug or suggest a feature](https://github.com/ardazishvili/Sota/issues/new). A screenshot and the scene settings help us reproduce terrain issues.
- [Read the contribution guide](CONTRIBUTING.md) or [follow the terrain visuals roadmap](https://github.com/ardazishvili/Sota/issues/228).
- Share what you’re building on [Discord](https://discord.gg/rAxTbS9Tfn) or [send feedback by email](mailto:ardazishvili.roma@gmail.com).
- Support development on [Boosty](https://boosty.to/ardazishvili/donate) or [Patreon](https://patreon.com/RomanArdazishvili).

Sota is available under the [MIT License](LICENSE). Thanks to Red Blob Games for the [Hexagonal Grids guide](https://www.redblobgames.com/grids/hexagons/).
