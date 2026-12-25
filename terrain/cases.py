"""Versioned, portable inputs for native terrain generation and validation."""

from copy import deepcopy
from functools import lru_cache
import json
from pathlib import Path

from terrain.generate import (ValidationError, fields, finite_number, load_catalog,
                              mapping, require, text, validate_value)


SCHEMA_VERSION = 1
CATALOG = Path(__file__).resolve().parent


@lru_cache(maxsize=1)
def catalog():
    return load_catalog(CATALOG)


def resolved_settings(overrides):
    """Expand profile and nested noise defaults before persisting a case."""
    definitions = catalog().parameter_catalog
    parameters = definitions["parameters"]
    mapping(overrides, "settings")
    unknown = overrides.keys() - parameters.keys()
    require(not unknown, "settings", f"unknown parameters: {sorted(unknown)}")
    polyhedron = overrides.get("layout") == "polyhedron"
    settings = {}
    for name, spec in parameters.items():
        default = spec.get("polyhedron_default", spec["default"]) if polyhedron else spec["default"]
        value = deepcopy(overrides.get(name, default))
        validate_value(value, spec, definitions["types"], f"settings.{name}")
        if spec["type"] == "noise" and value is not None:
            noise = definitions["types"]["noise"]["fields"]
            value = {key: value.get(key, field["default"]) for key, field in noise.items()}
        settings[name] = value
    for constraint in definitions["constraints"]:
        low, high = constraint["less_equal"]
        require(settings[low] <= settings[high], "settings", f"{low} must be <= {high}")
    require(settings["tile_diameter"] > 0, "settings.tile_diameter", "expected positive diameter")
    require(settings["patch_resolution"] >= 1, "settings.patch_resolution", "expected positive resolution")
    return settings


def validation_limits(overrides):
    defaults = {}
    for name, rule in catalog().rules.items():
        for key in ("minimum", "maximum", "relative_tolerance"):
            if key in rule:
                defaults[name] = rule[key]
    mapping(overrides, "limits")
    require(overrides.keys() <= defaults.keys(), "limits", "unknown or unbounded rule")
    defaults.update(overrides)
    for name, value in defaults.items():
        require(finite_number(value) and value >= 0, f"limits.{name}", "expected a finite nonnegative limit")
        if catalog().rules[name]["severity"] == "warning":
            maximum = 1 if name == "temperature_difference" else 180
            require(value <= maximum, f"limits.{name}", f"limit exceeds {maximum}")
    return defaults


def validate_authored(biomes, rivers, settings):
    if biomes is not None:
        text(biomes, "authored_biomes")
        require(set(biomes) <= set("PHMW"), "authored_biomes", "expected P, H, M or W")
        require(settings["layout"] != "polyhedron", "authored_biomes", "requires a grid")
    if rivers is None:
        return
    require(isinstance(rivers, list) and settings["layout"] != "polyhedron",
            "authored_rivers", "expected a list of grid paths")
    for path in rivers:
        fields(path, "authored_rivers", ("points", "widths"))
        points, widths = path["points"], path["widths"]
        require(isinstance(points, list) and len(points) >= 2, "authored_rivers", "expected two or more points")
        for point in points:
            validate_value(point, {"type": "float3"}, {}, "authored_rivers.points")
        require(isinstance(widths, list) and len(widths) in (0, len(points)) and
                all(finite_number(width) and width >= 0 for width in widths),
                "authored_rivers.widths", "expected no widths or one nonnegative width per point")
    require(not rivers or all(bool(path["widths"]) == bool(rivers[0]["widths"]) for path in rivers),
            "authored_rivers.widths", "supply widths for every path or none")


def validate_stage(stage):
    require(type(stage) is int and 1 <= stage <= len(catalog().passes), "maximum_stage", "invalid stage")


def make_case(case_id, settings, origin, *, maximum_stage=11, authored_biomes=None, authored_rivers=None,
              limits=None, edits=()):
    """Store complete input values and ordered, concrete edits, independent of the sampler."""
    text(case_id, "case_id")
    fields(origin, "origin", ("sota_revision", "godot_version", "build_mode"))
    for name, value in origin.items():
        text(value, f"origin.{name}")
    validate_stage(maximum_stage)
    initial = resolved_settings(settings)
    validate_authored(authored_biomes, authored_rivers, initial)
    changes = []
    current = initial
    stage = maximum_stage
    for edit in edits:
        fields(edit, "edit", (), ("settings", "maximum_stage"))
        patch = mapping(edit.get("settings", {}), "edit.settings")
        updated = resolved_settings({**current, **patch})
        require(updated["layout"] == initial["layout"] and
                updated["polyhedron_mesh_style"] == initial["polyhedron_mesh_style"],
                "edit", "cannot change the native node type")
        stage = edit.get("maximum_stage", stage)
        validate_stage(stage)
        changes.append({"settings": {key: updated[key] for key in patch}, "maximum_stage": stage})
        current = updated
    return {"schema_version": SCHEMA_VERSION, "case_id": case_id, "origin": dict(origin),
            "settings": initial, "maximum_stage": maximum_stage, "authored_biomes": authored_biomes,
            "authored_rivers": deepcopy(authored_rivers), "limits": validation_limits({} if limits is None else limits),
            "edits": changes}


def encode_case(case):
    return json.dumps(case, sort_keys=True, indent=2, allow_nan=False) + "\n"


def load_case(path):
    case = json.loads(Path(path).read_text(encoding="utf-8"))
    fields(case, "case", ("schema_version", "case_id", "origin", "settings", "maximum_stage",
                          "authored_biomes", "authored_rivers", "limits", "edits"))
    require(type(case["schema_version"]) is int and case["schema_version"] == SCHEMA_VERSION,
            "schema_version", "unsupported terrain case version")
    require(isinstance(case["edits"], list), "edits", "expected a list")
    resolved = make_case(case["case_id"], case["settings"], case["origin"], maximum_stage=case["maximum_stage"],
                         authored_biomes=case["authored_biomes"], authored_rivers=case["authored_rivers"],
                         limits=case["limits"], edits=case["edits"])
    require(resolved == case, "case", "expected fully resolved inputs")
    return resolved
