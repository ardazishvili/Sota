#!/usr/bin/env python
from glob import glob
from pathlib import Path

if COMMAND_LINE_TARGETS == ["test"]:
    SConscript("tests/standalone/SConscript", variant_dir=".cache/standalone", duplicate=0)
    Return()

# Enable instance tracking for GDExtension hot reload, including CI builds.
ARGUMENTS.setdefault("use_hot_reload", "yes")

# TODO: Do not copy environment after godot-cpp/test is updated <https://github.com/godotengine/godot-cpp/blob/master/test/SConstruct>.
env = SConscript("godot-cpp/SConstruct", exports={"api_version": "4.7"})

if env.get("is_msvc", False):
    env["CXXFLAGS"].remove("/std:c++17")
    env.Append(CXXFLAGS=["/std:c++20"])
else:
    env.Append(CXXFLAGS=["-std=c++20", "-g"])
env.Append(CPPDEFINES=["SOTA_GDEXTENSION"])

# Add source files.
env.Append(CPPPATH=["."])
env.Append(CPPPATH=["src"])
env.Append(CPPPATH=["src/tal"])
env.Append(CPPPATH=["src/polyhedron"])
env.Append(CPPPATH=["src/primitives"])
env.Append(CPPPATH=["src/core"])
env.Append(CPPPATH=["src/prism_impl"])
env.Append(CPPPATH=["src/ridge_impl"])
env.Append(CPPPATH=["src/honeycomb"])
env.Append(CPPPATH=["src/algo"])
env.Append(CPPPATH=["src/misc"])

sources = Glob("register_types.cpp")
sources += Glob("src/*.cpp")
sources += [source for source in Glob("src/polyhedron/*.cpp") if source.name != "hex_polyhedron.cpp"]
sources += Glob("src/primitives/*.cpp")
sources += Glob("src/core/*.cpp")
sources += Glob("src/prism_impl/*.cpp")
sources += [source for source in Glob("src/ridge_impl/*.cpp") if source.name != "ridge_hex_grid.cpp"]
sources += Glob("src/honeycomb/*.cpp")
sources += Glob("src/algo/*.cpp")
sources += Glob("src/misc/*.cpp")

terrain_header = SConscript("terrain/SConscript", exports={"terrain_env": env})
terrain_catalog = env.SharedObject("src/terrain/terrain_catalog.cpp")
env.Depends(terrain_catalog, terrain_header)
sources += terrain_catalog
terrain_summary = env.SharedObject("src/terrain/terrain_snapshot_summary.cpp")
env.Depends(terrain_summary, terrain_header)
sources += terrain_summary
terrain_executor = env.SharedObject("src/terrain/terrain_executor.cpp")
env.Depends(terrain_executor, terrain_header)
sources += terrain_executor
terrain_validation = env.SharedObject("src/terrain/terrain_validation.cpp")
env.Depends(terrain_validation, terrain_header)
sources += terrain_validation
terrain_bridge = env.SharedObject("src/terrain/terrain_validation_bridge.cpp")
env.Depends(terrain_bridge, terrain_header)
sources += terrain_bridge
terrain_snapshot_data = env.SharedObject("src/terrain/terrain_snapshot_data.cpp")
env.Depends(terrain_snapshot_data, terrain_header)
sources += terrain_snapshot_data
sources += env.SharedObject("src/terrain/terrain_climate.cpp")
sources += env.SharedObject("src/terrain/terrain_surface.cpp")
sources += env.SharedObject("src/terrain/terrain_hydrology.cpp")
terrain_grid = env.SharedObject("src/ridge_impl/ridge_hex_grid.cpp")
env.Depends(terrain_grid, terrain_header)
sources += terrain_grid
terrain_polyhedron = env.SharedObject("src/polyhedron/hex_polyhedron.cpp")
env.Depends(terrain_polyhedron, terrain_header)
sources += terrain_polyhedron

(extension_path,) = glob("project/addons/*/*.gdextension")

addon_path = Path(extension_path).parent

project_name = Path(extension_path).stem

debug_or_release = "release" if env["target"] == "template_release" else "debug"

if env["target"] == "editor":
    env.Append(CPPDEFINES=["SOTA_ENGINE"])

if env["platform"] == "macos":
    library = env.SharedLibrary(
        "{0}/bin/lib{1}.{2}.{3}.framework/{1}.{2}.{3}".format(
            addon_path,
            project_name,
            env["platform"],
            debug_or_release,
        ),
        source=sources,
    )
else:
    library = env.SharedLibrary(
        "{}/bin/lib{}.{}.{}.{}{}".format(
            addon_path,
            project_name,
            env["platform"],
            debug_or_release,
            env["arch"],
            env["SHLIBSUFFIX"],
        ),
        source=sources,
    )

Default(library)
