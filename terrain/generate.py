"""Load and validate terrain DSL catalogs before generating native descriptors."""

import argparse
from dataclasses import dataclass
from graphlib import CycleError, TopologicalSorter
import math
from pathlib import Path
import re
import sys

try:
    import yaml
except ImportError:
    raise SystemExit("Install the terrain DSL dependency: python3 -m pip install -r terrain/requirements.txt")


class ValidationError(ValueError):
    """Invalid terrain DSL declaration."""


class UniqueKeyLoader(yaml.SafeLoader):
    def construct_mapping(self, node, deep=False):
        self.flatten_mapping(node)
        result = {}
        for key_node, value_node in node.value:
            key = self.construct_object(key_node, deep=deep)
            if not isinstance(key, str):
                raise ValidationError(f"line {key_node.start_mark.line + 1}: expected a string mapping key")
            if key in result:
                raise ValidationError(f"line {key_node.start_mark.line + 1}: duplicate key '{key}'")
            result[key] = self.construct_object(value_node, deep=deep)
        return result


def read_yaml(path):
    try:
        with path.open(encoding="utf-8") as source:
            return yaml.load(source, Loader=UniqueKeyLoader)
    except (OSError, yaml.YAMLError, ValidationError) as error:
        raise ValidationError(f"{path}: {error}") from error


def require(condition, location, message):
    if not condition:
        raise ValidationError(f"{location}: {message}")


def mapping(value, location):
    require(isinstance(value, dict), location, "expected a mapping")
    return value


def fields(value, location, required, optional=()):
    mapping(value, location)
    missing = set(required) - value.keys()
    unknown = value.keys() - set(required) - set(optional)
    require(not missing, location, f"missing fields: {', '.join(sorted(missing))}")
    require(not unknown, location, f"unknown fields: {', '.join(sorted(unknown))}")


def identifier(value, location):
    require(isinstance(value, str) and re.fullmatch(r"[a-z][a-z0-9_]*", value),
            location, "expected a lowercase identifier")


def text(value, location):
    require(isinstance(value, str) and bool(value.strip()), location, "expected a nonempty string")


def identifier_list(value, location):
    require(isinstance(value, list), location, "expected a list")
    for item in value:
        identifier(item, location)
    require(len(value) == len(set(value)), location, "duplicate identifier")


NUMERIC_TYPES = {"float": 1, "int": 1, "float2": 2, "float3": 3}
BUILTIN_TYPES = set(NUMERIC_TYPES) | {"bool", "enum", "int_list", "asset_reference", "asset_map"}
DEFAULTS = ("default", "polyhedron_default", "demo_default")


def finite_number(value):
    return type(value) is int or (type(value) is float and math.isfinite(value))


def validate_range(bounds, location):
    require(isinstance(bounds, list) and len(bounds) == 2, location, "expected two range bounds")
    lower, upper = bounds
    require(all(bound is None or finite_number(bound) for bound in bounds),
            location, "range bounds must be finite numbers or null")
    require(lower is None or upper is None or lower <= upper, location, "range bounds are reversed")


def validate_value(value, declaration, types, location):
    kind = declaration["type"]
    if kind in NUMERIC_TYPES:
        count = NUMERIC_TYPES[kind]
        items = [value] if count == 1 else value
        require(isinstance(items, list) and len(items) == count and all(finite_number(item) for item in items),
                location, f"expected {kind} with finite numeric values")
        if kind == "int":
            require(type(value) is int, location, "expected an integer")
        if "range" in declaration:
            lower, upper = declaration["range"]
            require(all((lower is None or lower <= item) and (upper is None or item <= upper) for item in items),
                    location, f"value outside range {declaration['range']}")
        if "exclusive_min" in declaration:
            require(all(item > declaration["exclusive_min"] for item in items),
                    location, f"value must exceed {declaration['exclusive_min']}")
        order = declaration.get("order")
        pairs = list(zip(items, items[1:]))
        if order == "nondecreasing":
            require(all(a <= b for a, b in pairs), location, "values must be nondecreasing")
        elif order == "increasing":
            require(all(a < b for a, b in pairs), location, "values must be strictly increasing")
        elif order == "increasing_or_zero":
            require(all(item == 0 for item in items) or all(a < b for a, b in pairs),
                    location, "values must be strictly increasing or an all-zero vector")
    elif kind == "bool":
        require(type(value) is bool, location, "expected a boolean")
    elif kind == "enum":
        require(value in declaration["values"], location, f"expected one of {declaration['values']}")
    elif kind == "int_list":
        require(isinstance(value, list) and all(type(item) is int for item in value),
                location, "expected a list of integers")
    elif kind == "asset_reference":
        if value is not None:
            text(value, location)
    elif kind == "asset_map":
        for key, asset in mapping(value, location).items():
            identifier(key, location)
            if asset is not None:
                text(asset, f"{location}.{key}")
    elif value is not None:
        # Structured values override individual fields of the declared type defaults.
        for key, override in mapping(value, location).items():
            type_fields = types[kind]["fields"]
            require(key in type_fields, location, f"unknown {kind} field '{key}'")
            validate_value(override, type_fields[key], types, f"{location}.{key}")


def validate_parameter(declaration, types, location):
    fields(declaration, location, ("type", "default"),
           ("description", "polyhedron_default", "demo_default", "values", "range",
            "inspector_range", "exclusive_min", "order", "adapter_owned"))
    kind = declaration["type"]
    text(kind, f"{location}.type")
    require(kind in BUILTIN_TYPES or kind in types, location, f"unknown parameter type '{kind}'")
    if "description" in declaration:
        text(declaration["description"], f"{location}.description")
    adapter_owned = declaration.get("adapter_owned", False)
    require(type(adapter_owned) is bool, location, "adapter_owned must be a boolean")
    require(adapter_owned == (kind in {"asset_reference", "asset_map"}),
            location, "asset parameters must be adapter-owned and other parameters must be portable")
    if kind == "enum":
        require("values" in declaration, location, "enum requires values")
        identifier_list(declaration["values"], f"{location}.values")
        require(bool(declaration["values"]), location, "enum requires at least one value")
    else:
        require("values" not in declaration, location, "values applies only to enums")
    for key in ("range", "inspector_range"):
        if key in declaration:
            require(kind in NUMERIC_TYPES, location, f"{key} applies only to numeric types")
            validate_range(declaration[key], f"{location}.{key}")
    if "exclusive_min" in declaration:
        require(kind in NUMERIC_TYPES and finite_number(declaration["exclusive_min"]),
                location, "exclusive_min requires a finite numeric bound")
    if "order" in declaration:
        require(kind in {"float2", "float3"} and declaration["order"] in
                ("nondecreasing", "increasing", "increasing_or_zero"), location, "invalid vector order")
    for key in DEFAULTS:
        if key in declaration:
            value = declaration[key]
            validate_value(value, declaration, types, f"{location}.{key}")
            if adapter_owned:
                empty = value is None if kind == "asset_reference" else all(v is None for v in value.values())
                require(empty, location, "concrete asset defaults belong in adapter configuration")


def validate_parameters(catalog):
    fields(catalog, "parameters.yaml", ("types", "parameters", "constraints"))
    types = mapping(catalog["types"], "types")
    for name, declaration in types.items():
        identifier(name, "types")
        require(name not in BUILTIN_TYPES, "types", f"cannot redefine built-in type '{name}'")
        fields(declaration, f"types.{name}", ("fields",))
        for field, definition in mapping(declaration["fields"], f"types.{name}.fields").items():
            identifier(field, f"types.{name}.fields")
            validate_parameter(definition, {}, f"types.{name}.{field}")
    parameters = mapping(catalog["parameters"], "parameters")
    for name, declaration in parameters.items():
        identifier(name, "parameters")
        validate_parameter(declaration, types, f"parameters.{name}")
    constraints = catalog["constraints"]
    require(isinstance(constraints, list), "constraints", "expected a list")
    for constraint in constraints:
        fields(constraint, "constraints", ("less_equal",))
        names = constraint["less_equal"]
        identifier_list(names, "constraints.less_equal")
        require(len(names) == 2, "constraints.less_equal", "expected two parameter identifiers")
        for name in names:
            require(name in parameters and parameters[name]["type"] in {"int", "float"},
                    "constraints.less_equal", f"expected a declared scalar parameter, got '{name}'")
        left, right = (parameters[name] for name in names)
        for profile in DEFAULTS:
            require(left.get(profile, left["default"]) <= right.get(profile, right["default"]),
                    "constraints.less_equal", f"{profile}: {names[0]} must be <= {names[1]}")


def validate_data(data):
    for name, declaration in mapping(data, "data.yaml").items():
        identifier(name, "data")
        location = f"data.{name}"
        fields(declaration, location, ("type", "description"), ("external",))
        text(declaration["type"], f"{location}.type")
        text(declaration["description"], f"{location}.description")
        require(type(declaration.get("external", False)) is bool, location, "external must be a boolean")


# Fallbacks are native execution contracts. The YAML chooses which contract
# applies to an optional input; these bindings also constrain its data type.
FALLBACK_INPUTS = {
    "procedural_biomes": {"authored_biomes"},
    "procedural_rivers": {"authored_rivers"},
    "unit_runoff": {"precipitation"},
    "unchanged_geometry": {"land_cover"},
    "no_climate": {"temperature", "local_moisture", "land_cover", "snow_potential"},
}

PASS_OVERRIDES = ("requires", "optional_requires", "parameters", "produces", "optional_produces", "when", "execute")


def validate_passes(passes, data, parameters, complete=True):
    require(isinstance(passes, list) and bool(passes), "passes.yaml", "expected a nonempty list of passes")
    pass_ids = set()
    stages = set()
    producers = {}
    external = {name for name, declaration in data.items() if declaration.get("external", False)}
    for entry in passes:
        fields(entry, "pass", ("pass", "stage", "name", "kind", "requires", "parameters", "produces", "execute"),
               ("optional_requires", "optional_produces", "when"))
        name = entry["pass"]
        identifier(name, "pass")
        location = f"pass.{name}"
        require(name not in pass_ids, location, "duplicate pass identifier")
        pass_ids.add(name)
        stage = entry["stage"]
        require(type(stage) is int and stage > 0, location, "stage must be a positive integer")
        require(stage not in stages, location, f"duplicate stage {stage}")
        stages.add(stage)
        text(entry["name"], f"{location}.name")
        identifier(entry["execute"], f"{location}.execute")
        require(entry["kind"] in ("analysis", "transform"), location, "unknown pass kind")
        for key, catalog in (("requires", data), ("parameters", parameters), ("produces", data)):
            identifier_list(entry[key], f"{location}.{key}")
            for reference in entry[key]:
                require(reference in catalog, f"{location}.{key}", f"unknown identifier '{reference}'")
        optional = mapping(entry.get("optional_requires", {}), f"{location}.optional_requires")
        for reference, declaration in optional.items():
            require(reference in data, location, f"unknown identifier '{reference}'")
            require(reference not in entry["requires"], location, f"input '{reference}' is both required and optional")
            fields(declaration, f"{location}.{reference}", ("fallback",))
            fallback = declaration["fallback"]
            identifier(fallback, f"{location}.{reference}.fallback")
            require(reference in FALLBACK_INPUTS.get(fallback, ()), location,
                    f"unknown or incompatible fallback '{fallback}' for '{reference}'")
        optional_outputs = entry.get("optional_produces", [])
        identifier_list(optional_outputs, f"{location}.optional_produces")
        require(set(optional_outputs) <= set(entry["produces"]), location, "optional outputs must be declared outputs")
        if "when" in entry:
            condition = entry["when"]
            identifier(condition, f"{location}.when")
            require(condition in parameters and parameters[condition]["type"] == "bool" and
                    not parameters[condition].get("adapter_owned"), location, "condition must be a portable boolean parameter")
            require(condition in entry["parameters"], location, "condition must be a consumed parameter")
        for output in entry["produces"]:
            require(output not in external, location, f"cannot produce external data '{output}'")
            require(output not in producers, location,
                    f"duplicate producer for '{output}' (already produced by '{producers.get(output)}')")
            producers[output] = name
    missing = sorted(data.keys() - external - producers.keys())
    require(not complete or not missing, "data", f"missing producer for: {', '.join(missing)}")
    by_name = {entry["pass"]: entry for entry in passes}
    dependencies = {}
    for entry in passes:
        location = f"pass.{entry['pass']}"
        for name in entry["requires"]:
            require(name in external or name in producers, location, f"missing required input '{name}'")
        dependencies[entry["pass"]] = {producers[name] for name in
            (*entry["requires"], *entry.get("optional_requires", {})) if name in producers}

    try:
        TopologicalSorter(dependencies).prepare()
    except CycleError as error:
        raise ValidationError("pass dependency cycle: " + " -> ".join(error.args[1])) from error
    for entry in passes:
        for name in entry["requires"]:
            if name in producers:
                producer = by_name[producers[name]]
                require(name not in producer.get("optional_produces", []) and
                        ("when" not in producer or producer["when"] == entry.get("when")),
                        f"pass.{entry['pass']}", f"conditionally unavailable input '{name}' requires a fallback")
        for dependency in dependencies[entry["pass"]]:
            require(by_name[dependency]["stage"] < entry["stage"], f"pass.{entry['pass']}",
                    f"dependency '{dependency}' must precede its consumer")
    return dependencies


def validate_profiles(profiles, passes, data, parameters):
    by_name = {entry["pass"]: entry for entry in passes}
    result = {}
    for name, profile in mapping(profiles, "profiles.yaml").items():
        identifier(name, "profiles")
        location = f"profiles.{name}"
        fields(profile, location, ("passes",), ("overrides",))
        selected = profile["passes"]
        if selected == "all":
            selected = list(by_name)
        identifier_list(selected, f"{location}.passes")
        require(bool(selected) and set(selected) <= by_name.keys(), location, "unknown or empty profile pass list")
        overrides = mapping(profile.get("overrides", {}), f"{location}.overrides")
        require(overrides.keys() <= set(selected), location, "override refers to a pass outside profile")
        effective = []
        for pass_id in selected:
            override = overrides.get(pass_id, {})
            fields(override, f"{location}.{pass_id}", (), PASS_OVERRIDES)
            effective.append({**by_name[pass_id], **override})
        dependencies = validate_passes(effective, data, parameters, complete=False)
        result[name] = (effective, dependencies)
    require("ridge_grid" in result and "polyhedron" in result, "profiles.yaml", "ridge_grid and polyhedron profiles required")
    require({entry["pass"] for entry in result["ridge_grid"][0]} == by_name.keys(),
            "profiles.ridge_grid", "ridge grid must include every pass")
    return result


def validate_adapter(adapter, parameters, types, location):
    for name, value in mapping(adapter, location).items():
        require(name in parameters, location, f"unknown parameter '{name}'")
        declaration = parameters[name]
        require(declaration.get("adapter_owned", False), location, f"parameter '{name}' is not adapter-owned")
        validate_value(value, declaration, types, f"{location}.{name}")
        if declaration["type"] == "asset_map" and declaration["default"]:
            unknown = value.keys() - declaration["default"].keys()
            require(not unknown, location, f"unknown asset identifiers for '{name}': {sorted(unknown)}")


def rule_inputs(rule, profile):
    return rule["requires"] + rule.get("profile_requires", {}).get(profile, [])


def validate_rules(rules, profiles):
    """Resolve the last required producer using each profile's effective passes."""
    producers = {
        profile: {output: entry for entry in entries for output in entry["produces"]}
        for profile, (entries, _) in profiles.items()
    }
    schedule = {}
    for name, rule in mapping(rules, "validation.yaml").items():
        location = f"validation.{name}"
        identifier(name, location)
        fields(rule, location, ("profiles", "requires", "severity"),
               ("minimum", "maximum", "relative_tolerance", "profile_requires"))
        for field in ("profiles", "requires"):
            identifier_list(rule[field], f"{location}.{field}")
            require(rule[field], location, f"empty {field}")
        require(rule["severity"] in ("error", "warning"), location, "unknown severity")
        extra = mapping(rule.get("profile_requires", {}), location)
        require(extra.keys() <= set(rule["profiles"]), location, "extra inputs for an inapplicable profile")
        for profile, inputs in extra.items():
            identifier_list(inputs, f"{location}.profile_requires.{profile}")
        for field in ("minimum", "maximum", "relative_tolerance"):
            if field in rule:
                require(finite_number(rule[field]) and rule[field] >= 0, location,
                        f"{field} must be finite and nonnegative")
        validate_range([rule.get("minimum"), rule.get("maximum")], location)
        schedule[name] = {}
        for profile in rule["profiles"]:
            require(profile in producers, location, f"unknown profile '{profile}'")
            outputs = producers[profile]
            inputs = rule_inputs(rule, profile)
            identifier_list(inputs, location)
            missing = set(inputs) - outputs.keys()
            require(not missing, location, f"unproduced inputs in {profile}: {sorted(missing)}")
            last = max((outputs[item] for item in inputs), key=lambda entry: entry["stage"])
            schedule[name][profile] = last["pass"]
    return schedule


@dataclass
class TerrainCatalog:
    data: dict
    parameter_catalog: dict
    passes: list
    adapters: dict
    dependencies: dict
    profiles: dict
    rules: dict
    rule_schedule: dict


def load_catalog(directory, pass_files=None):
    """Load a core catalog and any adapter files; pass files may be split later."""
    data = read_yaml(directory / "data.yaml")
    parameter_catalog = read_yaml(directory / "parameters.yaml")
    validate_data(data)
    validate_parameters(parameter_catalog)
    passes = []
    for path in pass_files if pass_files is not None else [directory / "passes.yaml"]:
        entries = read_yaml(path)
        require(isinstance(entries, list), str(path), "expected a list of passes")
        passes.extend(entries)
    parameters = parameter_catalog["parameters"]
    dependencies = validate_passes(passes, data, parameters)
    profiles = validate_profiles(read_yaml(directory / "profiles.yaml"), passes, data, parameters)
    rules = read_yaml(directory / "validation.yaml")
    rule_schedule = validate_rules(rules, profiles)
    adapters = {}
    for path in sorted((directory / "adapters").glob("*.yaml")):
        adapter = read_yaml(path)
        validate_adapter(adapter, parameters, parameter_catalog["types"], str(path))
        adapters[path.stem] = adapter
    return TerrainCatalog(data, parameter_catalog, passes, adapters, dependencies, profiles, rules, rule_schedule)


def main():
    if __package__:
        from .cpp_descriptors import GenerationError, generate_header
    else:
        from cpp_descriptors import GenerationError, generate_header
    parser = argparse.ArgumentParser(description="Validate terrain generation DSL catalogs and optionally generate C++ descriptors.")
    parser.add_argument("--directory", type=Path, default=Path(__file__).resolve().parent,
                        help="Directory containing the YAML catalogs")
    parser.add_argument("--output-dir", type=Path, help="Generate the C++ catalog header in this directory")
    args = parser.parse_args()
    try:
        catalog = load_catalog(args.directory)
        if args.output_dir is not None:
            output = generate_header(catalog, args.output_dir)
            print(f"Generated {output}")
    except (ValidationError, GenerationError, OSError) as error:
        print(f"Terrain DSL error: {error}", file=sys.stderr)
        return 1
    print(f"Validated {len(catalog.passes)} passes, {len(catalog.data)} data IDs, "
          f"{len(catalog.parameter_catalog['parameters'])} parameters; "
          f"execution profiles: {len(catalog.profiles)}; adapter configurations: {len(catalog.adapters)}.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
