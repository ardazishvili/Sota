"""Deterministic edge cases and constrained terrain settings for batch runs."""

from itertools import islice
import random

from terrain.cases import make_case


def edge_cases():
    grid = {"grid_size": 1}
    rectangle = {"layout": "rectangular_grid", "grid_height": 1, "grid_width": 1}
    yield "empty", {**grid, "excluded_tile_ids": [1, 2, 3, 4, 5, 7, 8]}, {}
    yield "single", rectangle, {"authored_biomes": "P"}
    yield "sparse", {**grid, "excluded_tile_ids": [1, 3, 8]}, {}
    yield "all-water", grid, {"authored_biomes": "WWWWWWW"}
    yield "flat", {**grid, "plain_hill_gain": 0.0, "climate_enabled": False}, {"authored_biomes": "PPPPPPP"}
    yield "basin", {**grid, "climate_enabled": True, "marsh_runoff_threshold": 0.1,
                    "lake_runoff_threshold": 0.5, "render_rivers": True}, {"authored_biomes": "MMMPMMM"}
    for hex_edges in (False, True):
        yield ("hex-edges" if hex_edges else "crossings"), {
            "grid_size": 3, "hex_edge_rivers": hex_edges, "climate_enabled": True, "render_rivers": True,
            "river_density": 4.0, "river_length": 4.0, "channel_runoff_threshold": 0.25,
            "biome_noise": {"seed": 155, "frequency": 0.21}, "plain_hill_noise": {"seed": 155, "frequency": 0.48},
        }, {}
    yield "authored", {**grid, "climate_enabled": True, "river_moisture_boost": 0.5}, {
        "authored_rivers": [{"points": [[-1, 0, 0], [0, 0, 0], [1, 0, 1]], "widths": [0.1, 0.2, 0.1]}]}
    yield "empty-paths", {**grid, "climate_enabled": True}, {"authored_rivers": []}
    yield "minimum", {**grid, "divisions": 1, "tile_diameter": 0.5, "river_density": 0.25,
                      "river_length": 0.25, "river_width_scale": 0.5, "temperature_frequency": 0.01,
                      "moisture_frequency": 0.01, "climate_enabled": True}, {}
    yield "maximum", {"grid_size": 8, "divisions": 6, "tile_diameter": 2.0, "river_density": 4.0,
                      "river_length": 4.0, "river_width_scale": 2.0, "temperature_frequency": 0.5,
                      "moisture_frequency": 0.5, "climate_enabled": True}, {}
    yield "rectangle", {**rectangle, "grid_height": 10, "grid_width": 10, "clipped": True}, {}
    for style in ("prism", "noise", "ridge"):
        yield style, {"layout": "polyhedron", "polyhedron_mesh_style": style, "patch_resolution": 1,
                      "biome_noise": {"seed": 137}, "plain_hill_noise": {"seed": 137},
                      "ridge_noise": {"seed": 137}, "render_rivers": True}, {}


def random_settings(rng, index):
    def noise():
        return {"seed": rng.randrange(2**31), "algorithm": "perlin", "frequency": rng.uniform(0.01, 0.5)}

    settings = {
        "climate_enabled": rng.choice([True, True, False]), "climate_seed": rng.randrange(2**31),
        "temperature_frequency": rng.uniform(0.01, 0.5), "moisture_frequency": rng.uniform(0.01, 0.5),
        "temperature_cutoffs": sorted(rng.sample(range(101), 2)),
        "moisture_cutoffs": sorted(rng.sample(range(101), 2)),
        "render_rivers": rng.choice([True, False]), "biome_noise": noise(),
        "plain_hill_noise": noise(), "ridge_noise": noise(),
    }
    for key in ("temperature_cutoffs", "moisture_cutoffs"):
        settings[key] = [value / 100 for value in settings[key]]
    if index % 5 >= 2:
        settings.update(layout="polyhedron", polyhedron_mesh_style=("prism", "noise", "ridge")[index % 5 - 2],
                        patch_resolution=rng.randint(1, 3), divisions=rng.randint(1, 3))
    else:
        settings.update(tile_diameter=rng.uniform(0.5, 2.0), divisions=rng.randint(1, 6),
                        river_density=rng.uniform(0.25, 4.0), river_length=rng.uniform(0.25, 4.0),
                        river_width_scale=rng.uniform(0.5, 2.0), hex_edge_rivers=rng.choice([True, False]),
                        dune_height=rng.uniform(0, 0.3), tundra_height=rng.uniform(0, 0.3),
                        river_moisture_boost=rng.random(), shore_moisture_boost=rng.random())
        if index % 5 == 0:
            settings["grid_size"] = rng.randint(1, 8)
        else:
            settings.update(layout="rectangular_grid", grid_height=rng.randint(1, 10),
                            grid_width=rng.randint(1, 10), clipped=rng.choice([True, False]))
    return settings


def generate_cases(count, seed, origin, grids_only=False):
    rng = random.Random(seed)
    candidates = edge_cases()
    if grids_only:
        candidates = (edge for edge in candidates if edge[1].get("layout") != "polyhedron")
    edges = list(islice(candidates, count))
    for index, (name, settings, authored) in enumerate(edges):
        yield make_case(f"{seed}-{index:04d}-{name}", settings, origin, **authored)
    for index in range(len(edges), count):
        profile_index = index // 2 * 5 + index % 2 if grids_only else index
        yield make_case(f"{seed}-{index:04d}", random_settings(rng, profile_index), origin)
