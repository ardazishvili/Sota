"""Generate native terrain descriptors from a validated DSL catalog."""

import json
import math
from pathlib import Path
import struct
import tempfile


class GenerationError(ValueError):
    """A DSL declaration has no compatible native mapping."""


# Most parameter IDs match their C++ member names. These exceptions preserve
# existing native settings structures instead of duplicating their fields.
MEMBERS = {
    "ridge_top_offset": "ridge.top_ridge_offset",
    "ridge_bottom_offset": "ridge.bottom_ridge_offset",
    "ridge_variation_min": "ridge.variation_min_bound",
    "ridge_variation_max": "ridge.variation_max_bound",
    "climate_seed": "climate_sampling.seed",
    "temperature_frequency": "climate_sampling.temperature_frequency",
    "moisture_frequency": "climate_sampling.moisture_frequency",
}

VECTOR_MEMBERS = {
    "temperature_cutoffs": ("climate_thresholds.cold_temperature", "climate_thresholds.hot_temperature"),
    "moisture_cutoffs": ("climate_thresholds.dry_moisture", "climate_thresholds.wet_moisture"),
}

PARAMETER_TYPES = {
    "layout": ("enum", "TerrainLayout"),
    "polyhedron_mesh_style": ("enum", "PolyhedronMeshStyle"),
    "biome_thresholds": ("float3", "BiomeThresholds"),
    "biome_elevation_range": ("float2", "BiomeElevationRange"),
    "climate_seed": ("int", "std::int32_t"),
}

NOISE_TYPES = {
    "algorithm": ("enum", "NoiseAlgorithm"),
    "seed": ("int", "std::int32_t"),
    "offset": ("float3", "geometry::Point"),
    "fractal_type": ("enum", "NoiseFractalType"),
    "cellular_distance_function": ("enum", "NoiseCellularDistance"),
    "cellular_return_type": ("enum", "NoiseCellularReturn"),
    "domain_warp_type": ("enum", "NoiseDomainWarpType"),
    "domain_warp_fractal_type": ("enum", "NoiseDomainWarpFractalType"),
}

VALUE_TYPES = {
    "int": "int",
    "float": "float",
    "float2": "std::array<float, 2>",
    "float3": "std::array<float, 3>",
    "bool": "bool",
    "int_list": "std::vector<int>",
    "noise": "std::optional<TerrainNoiseSettings>",
    "asset_reference": "AssetReference",
    "asset_map": "AssetMap",
}


def cpp_name(identifier):
    return "".join(part.capitalize() for part in identifier.split("_"))


def cpp_string(value):
    return json.dumps(value, ensure_ascii=False)


def enumerator(enum, identifier):
    # State types can share a PascalCase name with their data identifier.
    # Follow the existing native Biome/LandCover enum convention for data IDs.
    return identifier.upper() if enum == "TerrainDataId" else cpp_name(identifier)


def enum_value(enum, identifier):
    return f"{enum}::{enumerator(enum, identifier)}"


def enum_declaration(name, identifiers, explicit_values=None):
    names = [enumerator(name, identifier) for identifier in identifiers]
    if len(set(names)) != len(identifiers):
        raise GenerationError(f"{name}: identifiers collide after conversion to C++ names")
    entries = [
        f"  {enum_name}" + (f" = {explicit_values[identifier]}" if explicit_values else "")
        for identifier, enum_name in zip(identifiers, names)
    ]
    return f"enum class {name} {{\n" + ",\n".join(entries) + "\n};\n"


def array_declaration(cpp_type, name, items):
    if not items:
        return f"inline constexpr std::array<{cpp_type}, 0> {name}{{}};\n"
    body = ",\n".join(f"  {item}" for item in items)
    return f"inline constexpr std::array<{cpp_type}, {len(items)}> {name}{{{{\n{body}\n}}}};\n"


def cpp_number(value, suffix=""):
    # Floating literals require a decimal point or exponent before a suffix.
    try:
        number = float(value)
        if suffix == "f":
            rounded = struct.unpack("f", struct.pack("f", number))[0]
            if not math.isfinite(rounded) or (number != 0.0 and rounded == 0.0):
                raise OverflowError
    except OverflowError as error:
        raise GenerationError(f"Numeric value {value} cannot be represented in the native type") from error
    return repr(number) + suffix


def cpp_optional_number(value):
    return "std::nullopt" if value is None else cpp_number(value)


def cpp_range(bounds):
    if bounds is None:
        return "std::nullopt"
    return "TerrainNumericRange{" + ", ".join(map(cpp_optional_number, bounds)) + "}"


def cpp_bool(value):
    return "true" if value else "false"


def native_type(name, declaration, native_mappings):
    kind = declaration["type"]
    if name in native_mappings:
        expected_kind, cpp_type = native_mappings[name]
        if kind != expected_kind:
            raise GenerationError(f"{name}: native mapping requires type '{expected_kind}', got '{kind}'")
        return cpp_type
    if kind not in VALUE_TYPES:
        raise GenerationError(f"{name}: no native mapping for parameter type '{kind}'")
    return VALUE_TYPES[kind]


def cpp_value(declaration, value, cpp_type):
    kind = declaration["type"]
    if kind == "enum":
        return enum_value(cpp_type, value)
    if kind == "bool":
        return cpp_bool(value)
    if kind == "int":
        return str(value)
    if kind == "float":
        return cpp_number(value, "f")
    if kind in {"float2", "float3"}:
        suffix = "" if cpp_type == "geometry::Point" else "f"
        return cpp_type + "{" + ", ".join(cpp_number(item, suffix) for item in value) + "}"
    if kind == "int_list":
        return cpp_type + "{" + ", ".join(map(str, value)) + "}"
    if kind == "asset_reference":
        return "std::nullopt" if value is None else cpp_string(value)
    if kind == "asset_map":
        entries = [f"{{{cpp_string(key)}, {'std::nullopt' if asset is None else cpp_string(asset)}}}"
                   for key, asset in value.items()]
        return cpp_type + "{" + ", ".join(entries) + "}"
    raise GenerationError(f"Cannot generate a value of type '{kind}'")


def value_metadata(name, declaration, enum_values):
    kind = enum_value("TerrainValueKind", declaration["type"])
    return ("{" + ", ".join([
        cpp_string(name), kind, cpp_string(declaration.get("description", "")),
        cpp_range(declaration.get("range")), cpp_range(declaration.get("inspector_range")),
        cpp_optional_number(declaration.get("exclusive_min")),
        enum_value("TerrainValueOrder", declaration.get("order", "unspecified")), enum_values,
    ]) + "}")


def noise_factory(fields):
    lines = ["inline TerrainNoiseSettings make_terrain_noise_settings() {", "  TerrainNoiseSettings settings;"]
    for name, declaration in fields.items():
        cpp_type = native_type(name, declaration, NOISE_TYPES)
        value = cpp_value(declaration, declaration["default"], cpp_type)
        lines.append(f"  static_assert(std::is_same_v<decltype(settings.{name}), {cpp_type}>);")
        lines.append(f"  settings.{name} = {value};")
    return "\n".join(lines + ["  return settings;", "}\n"])


def noise_value(fields, value):
    if value is None:
        return ["return std::nullopt;"]
    lines = ["auto noise = make_terrain_noise_settings();"]
    for name, override in value.items():
        declaration = fields[name]
        cpp_type = native_type(name, declaration, NOISE_TYPES)
        lines.append(f"noise.{name} = {cpp_value(declaration, override, cpp_type)};")
    return lines + ["return noise;"]


def parameter_traits(name, declaration, noise_fields):
    cpp_type = native_type(name, declaration, PARAMETER_TYPES)
    settings_type = "TerrainAdapterSettings" if declaration.get("adapter_owned") else "TerrainSettings"
    lines = [
        "template <>",
        f"struct TerrainParameterTraits<{enum_value('TerrainParameterId', name)}> {{",
        f"  using Value = {cpp_type};",
        f"  using Settings = {settings_type};",
        "  static Value default_value(TerrainSettingsProfile profile) {",
    ]

    def default_lines(value):
        if declaration["type"] == "noise":
            return noise_value(noise_fields, value)
        return ["return " + cpp_value(declaration, value, cpp_type) + ";"]

    overrides = [("polyhedron_default", "Polyhedron"), ("demo_default", "Demo")]
    for key, profile in overrides:
        if key in declaration:
            lines.append(f"    if (profile == TerrainSettingsProfile::{profile}) {{")
            lines.extend("      " + line for line in default_lines(declaration[key]))
            lines.append("    }")
    if not any(key in declaration for key, _ in overrides):
        lines.append("    (void)profile;")
    lines.extend("    " + line for line in default_lines(declaration["default"]))
    lines.extend(["  }", "  static void apply(Settings& settings, Value value) {"])
    if name in VECTOR_MEMBERS:
        if declaration["type"] != "float2":
            raise GenerationError(f"{name}: native cutoff mapping requires float2")
        for i, member in enumerate(VECTOR_MEMBERS[name]):
            lines.append(f"    static_assert(std::is_same_v<decltype(settings.{member}), float>);")
            lines.append(f"    settings.{member} = value[{i}];")
    else:
        member = MEMBERS.get(name, name)
        lines.append(f"    static_assert(std::is_same_v<decltype(settings.{member}), Value>);")
        lines.append(f"    settings.{member} = std::move(value);")
    lines.append("  }")
    if name in VECTOR_MEMBERS:
        value = "{" + ", ".join(f"settings.{member}" for member in VECTOR_MEMBERS[name]) + "}"
    else:
        value = f"settings.{MEMBERS.get(name, name)}"
    lines.extend(["  static Value get(const Settings& settings) {", f"    return {value};", "  }"])
    return "\n".join(lines + ["};\n"])


def data_traits(name, declaration):
    return "\n".join([
        "template <>",
        f"struct TerrainDataTraits<{enum_value('TerrainDataId', name)}> {{",
        f"  using Value = {declaration['type']};",
        f"  static constexpr std::optional<Value> TerrainState::* member = &TerrainState::{name};",
        "};\n",
    ])


def settings_factory(parameters, adapter=False):
    cpp_type = "TerrainAdapterSettings" if adapter else "TerrainSettings"
    function = "make_terrain_adapter_settings" if adapter else "make_terrain_settings"
    lines = [f"inline {cpp_type} {function}(TerrainSettingsProfile profile = TerrainSettingsProfile::Native) {{",
             f"  {cpp_type} settings;"]
    for name, declaration in parameters.items():
        if declaration.get("adapter_owned", False) != adapter:
            continue
        traits = f"TerrainParameterTraits<{enum_value('TerrainParameterId', name)}>"
        lines.append(f"  {traits}::apply(settings, {traits}::default_value(profile));")
    return "\n".join(lines + ["  return settings;", "}\n"])


def pass_arrays(entries, dependencies, prefix):
    sections = []
    stage = {entry["pass"]: entry["stage"] for entry in entries}
    for entry in sorted(entries, key=lambda entry: entry["stage"]):
        name = prefix + entry["pass"]
        for field, enum in (("requires", "TerrainDataId"), ("produces", "TerrainDataId"),
                            ("parameters", "TerrainParameterId"), ("optional_produces", "TerrainDataId")):
            sections.append(array_declaration(enum, f"{name}_{field}",
                                              [enum_value(enum, item) for item in entry.get(field, [])]))
        sections.append(array_declaration("TerrainOptionalInput", f"{name}_optional_requires", [
            "{" + enum_value("TerrainDataId", item) + ", " + enum_value("TerrainFallbackId", spec["fallback"]) + "}"
            for item, spec in entry.get("optional_requires", {}).items()]))
        ordered = sorted(dependencies[entry["pass"]], key=stage.get)
        sections.append(array_declaration("TerrainPassId", f"{name}_dependencies",
                                          [enum_value("TerrainPassId", item) for item in ordered]))
    return sections


def pass_items(entries, prefix):
    result = []
    for entry in sorted(entries, key=lambda entry: entry["stage"]):
        name = entry["pass"]
        detail = f"terrain_descriptor_detail::{prefix}{name}"
        condition = enum_value("TerrainParameterId", entry["when"]) if "when" in entry else "std::nullopt"
        result.append("{" + ", ".join([
            enum_value("TerrainPassId", name), cpp_string(entry["name"]), enum_value("TerrainPassKind", entry["kind"]),
            cpp_string(name), cpp_string(entry["execute"]),
            *(f"{detail}_{field}" for field in ("requires", "parameters", "produces", "dependencies")),
            enum_value("TerrainExecutionId", entry["execute"]),
            f"{detail}_optional_requires", f"{detail}_optional_produces", condition,
        ]) + "}")
    return result


def render_header(catalog):
    if __package__:
        from .generate import rule_inputs
    else:
        from generate import rule_inputs

    parameters = catalog.parameter_catalog["parameters"]
    noise_fields = catalog.parameter_catalog["types"].get("noise", {}).get("fields", {})
    passes = sorted(catalog.passes, key=lambda entry: entry["stage"])
    pass_ids = [entry["pass"] for entry in passes]
    producers = {output: entry["pass"] for entry in passes for output in entry["produces"]}
    profiles = catalog.profiles
    all_entries = passes + [entry for entries, _ in profiles.values() for entry in entries]
    executions = sorted({entry["execute"] for entry in all_entries})
    fallbacks = sorted({spec["fallback"] for entry in all_entries for spec in entry.get("optional_requires", {}).values()})
    sections = [
        "// Generated from terrain YAML catalogs. Do not edit.\n#pragma once\n",
        "#include <array>\n#include <type_traits>\n#include <utility>\n",
        '#include "terrain/terrain_descriptors.h"\n#include "terrain/terrain_settings.h"\n#include "terrain/terrain_state.h"\n',
        "namespace sota {\n",
        enum_declaration("TerrainPassId", pass_ids, {entry["pass"]: entry["stage"] for entry in passes}),
        "// Data and parameter IDs are symbolic; their integer ordinals are not persistent IDs.\n",
        enum_declaration("TerrainDataId", sorted(catalog.data)),
        enum_declaration("TerrainParameterId", sorted(parameters)),
        enum_declaration("TerrainExecutionId", executions),
        enum_declaration("TerrainFallbackId", fallbacks),
        enum_declaration("TerrainExecutionProfileId", sorted(profiles)),
        enum_declaration("TerrainRuleId", sorted(catalog.rules)),
        "namespace terrain_descriptor_detail {\n",
    ]
    sections.extend(pass_arrays(passes, catalog.dependencies, ""))
    for profile, (entries, dependencies) in sorted(profiles.items()):
        sections.extend(pass_arrays(entries, dependencies, f"profile_{profile}_"))

    rules = []
    for name, rule in sorted(catalog.rules.items()):
        schedule = []
        for profile, after in sorted(catalog.rule_schedule[name].items()):
            inputs = f"rule_{name}_{profile}_requires"
            sections.append(array_declaration("TerrainDataId", inputs,
                                              [enum_value("TerrainDataId", item) for item in rule_inputs(rule, profile)]))
            schedule.append("{" + ", ".join([enum_value("TerrainExecutionProfileId", profile),
                                              enum_value("TerrainPassId", after), inputs]) + "}")
        sections.append(array_declaration("TerrainRuleSchedule", f"rule_{name}_schedule", schedule))
        rules.append("{" + ", ".join([
            enum_value("TerrainRuleId", name), cpp_string(name), enum_value("TerrainSeverity", rule["severity"]),
            f"terrain_descriptor_detail::rule_{name}_schedule",
            "{" + cpp_optional_number(rule.get("minimum")) + ", " + cpp_optional_number(rule.get("maximum")) + "}",
            cpp_optional_number(rule.get("relative_tolerance")),
        ]) + "}")

    values = {}
    for prefix, declarations in (("parameter", parameters), ("noise", noise_fields)):
        for name, declaration in declarations.items():
            choices = declaration.get("values", [])
            if choices:
                array = f"{prefix}_{name}_values"
                sections.append(array_declaration("std::string_view", array, list(map(cpp_string, choices))))
                values[prefix, name] = f"terrain_descriptor_detail::{array}"
            else:
                values[prefix, name] = "{}"
    sections.append("}  // namespace terrain_descriptor_detail\n")
    sections.append(array_declaration("TerrainRule", "terrain_rules", rules))

    data_items = []
    for name, declaration in catalog.data.items():
        producer = enum_value("TerrainPassId", producers[name]) if name in producers else "std::nullopt"
        data_items.append("{" + ", ".join([
            enum_value("TerrainDataId", name), cpp_string(name), cpp_string(declaration["type"]),
            cpp_string(declaration["description"]), cpp_bool(declaration.get("external", False)), producer,
        ]) + "}")
    sections.append(array_declaration("TerrainDataDescriptor", "terrain_data", data_items))

    sections.append(array_declaration("TerrainPass", "terrain_passes", pass_items(passes, "")))
    for profile, (entries, _) in sorted(profiles.items()):
        sections.append(array_declaration("TerrainPass", f"profile_{profile}_passes",
                                          pass_items(entries, f"profile_{profile}_")))
    sections.append(array_declaration("TerrainExecutionProfile", "terrain_execution_profiles", [
        "{" + ", ".join([enum_value("TerrainExecutionProfileId", profile), cpp_string(profile),
                           f"profile_{profile}_passes"]) + "}" for profile in sorted(profiles)]))

    parameter_items = [
        "{" + ", ".join([enum_value("TerrainParameterId", name),
                           value_metadata(name, declaration, values["parameter", name]),
                           cpp_bool(declaration.get("adapter_owned", False))]) + "}"
        for name, declaration in parameters.items()
    ]
    sections.append(array_declaration("TerrainParameterDescriptor", "terrain_parameters", parameter_items))
    sections.append(array_declaration("TerrainValueDescriptor", "terrain_noise_fields",
                                      [value_metadata(name, declaration, values["noise", name])
                                       for name, declaration in noise_fields.items()]))
    sections.append(array_declaration("TerrainParameterConstraint", "terrain_parameter_constraints",
                                      ["{" + ", ".join(enum_value("TerrainParameterId", name)
                                                        for name in constraint["less_equal"]) + "}"
                                       for constraint in catalog.parameter_catalog["constraints"]]))
    sections.extend(data_traits(name, declaration) for name, declaration in catalog.data.items())
    visitor = ["template <typename Visitor>", "void visit_terrain_data_members(Visitor&& visitor) {"]
    for index, name in enumerate(catalog.data):
        traits = f"TerrainDataTraits<{enum_value('TerrainDataId', name)}>"
        visitor.append(f"  visitor(terrain_data[{index}], {traits}::member);")
    sections.append("\n".join(visitor + ["}\n"]))
    sections.append("""template <typename State, typename Visitor>
void visit_terrain_data(State& state, Visitor&& visitor) {
  visit_terrain_data_members([&](const auto& descriptor, auto member) {
    visitor(descriptor, state.*member);
  });
}
""")
    sections.append(noise_factory(noise_fields))
    sections.extend(parameter_traits(name, declaration, noise_fields) for name, declaration in parameters.items())
    parameter_visitor = ["template <typename Visitor>", "void visit_terrain_parameters(Visitor&& visitor) {"]
    for index, name in enumerate(parameters):
        traits = f"TerrainParameterTraits<{enum_value('TerrainParameterId', name)}>"
        parameter_visitor.append(f"  visitor(terrain_parameters[{index}], {traits}{{}});")
    sections.append("\n".join(parameter_visitor + ["}\n"]))
    sections.append(settings_factory(parameters))
    sections.append(settings_factory(parameters, adapter=True))
    sections.append("}  // namespace sota\n")
    return "\n".join(sections)


def generate_header(catalog, output_dir):
    content = render_header(catalog)
    output_dir.mkdir(parents=True, exist_ok=True)
    path = output_dir / "terrain_catalog.generated.h"
    # Preserve the timestamp if input changes do not affect generated C++.
    if not path.exists() or path.read_text(encoding="utf-8") != content:
        temporary = None
        try:
            with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=output_dir, delete=False) as file:
                temporary = Path(file.name)
                file.write(content)
            temporary.replace(path)
        finally:
            if temporary is not None:
                temporary.unlink(missing_ok=True)
    return path
