"""Standalone regression tests for the terrain DSL validator."""

from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import yaml

from terrain.generate import (
    ValidationError,
    load_catalog,
    read_yaml,
    validate_adapter,
    validate_data,
    validate_parameters,
    validate_passes,
    validate_profiles,
    validate_rules,
)


DIRECTORY = Path(__file__).resolve().parent


class TerrainCatalogTests(unittest.TestCase):
    def setUp(self):
        self.catalog = load_catalog(DIRECTORY)
        self.parameters = self.catalog.parameter_catalog["parameters"]

    def validate_passes(self):
        return validate_passes(self.catalog.passes, self.catalog.data, self.parameters)

    def test_existing_catalog(self):
        self.assertEqual(len(self.catalog.passes), 11)
        self.assertEqual(len(self.catalog.data), 32)
        self.assertEqual(len(self.parameters), 62)
        self.assertEqual(self.catalog.dependencies["temperature"], {"base_terrain"})
        self.assertIn("atmosphere", self.catalog.dependencies["local_moisture"])
        self.assertIn("godot", self.catalog.adapters)

    def test_rule_schedule_uses_effective_profile_outputs(self):
        self.assertEqual(self.catalog.rule_schedule["temperature_difference"],
                         {"ridge_grid": "temperature", "polyhedron": "land_cover"})
        self.assertEqual(self.catalog.rule_schedule["lake_levels"]["polyhedron"], "rendering_and_vegetation")

    def test_invalid_rules(self):
        rule = self.catalog.rules["temperature_difference"]
        for changes, error in [
            ({"profiles": ["unknown"]}, "unknown profile"),
            ({"requires": ["precipitation"]}, "unproduced inputs in polyhedron"),
            ({"profile_requires": {"polyhedron": ["water_levels"]}}, "unproduced inputs in polyhedron"),
            ({"profile_requires": {"other": ["water_levels"]}}, "inapplicable profile"),
            ({"profile_requires": {"ridge_grid": ["temperature"]}}, "duplicate identifier"),
            ({"requires": []}, "empty requires"),
            ({"requires": ["temperature", "temperature"]}, "duplicate identifier"),
            ({"severity": "info"}, "unknown severity"),
            ({"minimum": 1}, "reversed"),
            ({"maximum": float("nan")}, "finite"),
            ({"relative_tolerance": -1}, "nonnegative"),
        ]:
            with self.subTest(changes=changes), self.assertRaisesRegex(ValidationError, error):
                validate_rules({"test": {**rule, **changes}}, self.catalog.profiles)

    def test_optional_dependencies_and_conditions(self):
        drainage = self.catalog.passes[4]
        self.assertEqual(drainage["optional_requires"]["precipitation"]["fallback"], "unit_runoff")
        self.assertIn("atmosphere", self.catalog.dependencies["drainage_and_runoff"])
        drainage["optional_requires"]["precipitation"]["fallback"] = "no_climate"
        with self.assertRaisesRegex(ValidationError, "incompatible fallback"):
            self.validate_passes()

    def test_conditional_required_input(self):
        drainage = self.catalog.passes[4]
        drainage["optional_requires"] = {}
        drainage["requires"].append("precipitation")
        with self.assertRaisesRegex(ValidationError, "conditionally unavailable input"):
            self.validate_passes()

    def test_condition_is_consumed_boolean_parameter(self):
        self.catalog.passes[2]["when"] = "temperature_frequency"
        with self.assertRaisesRegex(ValidationError, "boolean parameter"):
            self.validate_passes()
        self.catalog.passes[2]["when"] = "climate_enabled"
        self.catalog.passes[2]["parameters"].remove("climate_enabled")
        with self.assertRaisesRegex(ValidationError, "consumed parameter"):
            self.validate_passes()

    def test_optional_output_must_be_owned(self):
        self.catalog.passes[0]["optional_produces"] = ["temperature"]
        with self.assertRaisesRegex(ValidationError, "optional outputs must be declared outputs"):
            self.validate_passes()

    def test_profile_requires_existing_producer(self):
        profiles = read_yaml(DIRECTORY / "profiles.yaml")
        profiles["polyhedron"]["passes"].remove("basins")
        del profiles["polyhedron"]["overrides"]["basins"]
        with self.assertRaisesRegex(ValidationError, "missing required input"):
            validate_profiles(profiles, self.catalog.passes, self.catalog.data, self.parameters)

    def test_unknown_data(self):
        self.catalog.passes[0]["requires"].append("unknown_data")
        with self.assertRaisesRegex(ValidationError, "unknown identifier 'unknown_data'"):
            self.validate_passes()

    def test_unknown_parameter(self):
        self.catalog.passes[0]["parameters"].append("unknown_parameter")
        with self.assertRaisesRegex(ValidationError, "unknown identifier 'unknown_parameter'"):
            self.validate_passes()

    def test_duplicate_pass_identifier(self):
        self.catalog.passes[1]["pass"] = self.catalog.passes[0]["pass"]
        with self.assertRaisesRegex(ValidationError, "duplicate pass identifier"):
            self.validate_passes()

    def test_duplicate_stage(self):
        self.catalog.passes[1]["stage"] = self.catalog.passes[0]["stage"]
        with self.assertRaisesRegex(ValidationError, "duplicate stage"):
            self.validate_passes()

    def test_duplicate_reference(self):
        self.catalog.passes[1]["requires"].append("topology")
        with self.assertRaisesRegex(ValidationError, "duplicate identifier"):
            self.validate_passes()

    def test_duplicate_producer(self):
        self.catalog.passes[1]["produces"].append("base_geometry")
        with self.assertRaisesRegex(ValidationError, "duplicate producer for 'base_geometry'"):
            self.validate_passes()

    def test_missing_producer(self):
        self.catalog.passes[0]["produces"].remove("base_geometry")
        with self.assertRaisesRegex(ValidationError, "missing producer"):
            self.validate_passes()

    def test_external_data_cannot_be_produced(self):
        self.catalog.passes[0]["produces"].append("authored_biomes")
        with self.assertRaisesRegex(ValidationError, "cannot produce external data"):
            self.validate_passes()

    def test_dependency_cycle(self):
        self.catalog.passes[3]["requires"].append("local_moisture")
        with self.assertRaisesRegex(ValidationError, r"dependency cycle: .*atmosphere.*"):
            self.validate_passes()

    def test_self_dependency(self):
        self.catalog.passes[0]["requires"].append("base_geometry")
        with self.assertRaisesRegex(ValidationError, "dependency cycle"):
            self.validate_passes()

    def test_invalid_external_flag(self):
        self.catalog.data["authored_rivers"]["external"] = "true"
        with self.assertRaisesRegex(ValidationError, "external must be a boolean"):
            validate_data(self.catalog.data)

    def test_invalid_defaults_and_bounds(self):
        cases = [
            ("river_density", "default", 5.0, "outside range"),
            ("river_density", "demo_default", 0.1, "outside range"),
            ("river_density", "range", [4.0, 0.25], "reversed"),
            ("temperature_frequency", "default", 0.0, "must exceed"),
            ("climate_seed", "default", True, "finite numeric"),
            ("river_length", "default", float("nan"), "finite numeric"),
            ("temperature_cutoffs", "default", [0.8, 0.2], "strictly increasing"),
            ("biome_thresholds", "default", [0.2, 0.1, 0.8], "nondecreasing"),
            ("biome_elevation_range", "default", [2.0, 2.0], "all-zero vector"),
            ("layout", "default", "sphere", "expected one of"),
            ("layout", "type", "imaginary_type", "unknown parameter type"),
            ("biome_noise", "demo_default", {"unknown_field": 2}, "unknown noise field"),
            ("biome_noise", "demo_default", {"algorithm": "unknown"}, "expected one of"),
            ("biome_noise", "demo_default", {"seed": 1.5}, "expected an integer"),
            ("surface_profiles", "default", {"desert": "res://asset.tres"}, "adapter configuration"),
        ]
        for name, field, value, message in cases:
            with self.subTest(parameter=name, field=field, value=value):
                original = self.parameters[name].copy()
                self.parameters[name][field] = value
                try:
                    with self.assertRaisesRegex(ValidationError, message):
                        validate_parameters(self.catalog.parameter_catalog)
                finally:
                    self.parameters[name] = original

    def test_cross_parameter_constraint(self):
        self.parameters["marsh_runoff_threshold"]["demo_default"] = 6.0
        with self.assertRaisesRegex(ValidationError, "demo_default: marsh_runoff_threshold must be <="):
            validate_parameters(self.catalog.parameter_catalog)

    def test_inspector_range_is_only_a_hint(self):
        self.parameters["vegetation_density"]["default"] = 5.0
        validate_parameters(self.catalog.parameter_catalog)

    def test_adapter_validation(self):
        cases = [
            ({"unknown": {}}, "unknown parameter"),
            ({"river_density": 1.0}, "not adapter-owned"),
            ({"surface_profiles": []}, "expected a mapping"),
            ({"surface_profiles": {"desert": 42}}, "expected a nonempty string"),
            ({"vegetation_assets": {"unknown_plant": "plant.scene"}}, "unknown asset identifiers"),
        ]
        for value, message in cases:
            with self.subTest(value=value):
                with self.assertRaisesRegex(ValidationError, message):
                    validate_adapter(value, self.parameters, self.catalog.parameter_catalog["types"], "adapter")

    def test_godot_vegetation_assets(self):
        assets = self.catalog.adapters["godot"]["vegetation_assets"]
        self.assertEqual(assets.keys(), self.parameters["vegetation_assets"]["default"].keys())
        script = (DIRECTORY.parent / "project/demo_terrain/terrain_vegetation.gd").read_text()
        for asset_id, resource in assets.items():
            self.assertIn(f'"{asset_id}": {asset_id.upper()}', script)
            self.assertIn(f'const {asset_id.upper()} = preload("{resource}")', script)
            self.assertTrue(resource.startswith("res://"))
            self.assertTrue((DIRECTORY.parent / "project" / resource.removeprefix("res://")).is_file(), resource)

    def test_alternative_engine_asset_mapping(self):
        validate_adapter({"surface_profiles": {"desert": "materials/desert"},
                          "vegetation_assets": {"palm": "models/palm"}},
                         self.parameters, self.catalog.parameter_catalog["types"], "adapter")

    def test_duplicate_yaml_key(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "duplicate.yaml"
            path.write_text("parameter: 1\nparameter: 2\n", encoding="utf-8")
            with self.assertRaisesRegex(ValidationError, r"duplicate.yaml: line 2: duplicate key 'parameter'"):
                read_yaml(path)

    def test_non_string_yaml_key(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "invalid.yaml"
            path.write_text("1: value\n", encoding="utf-8")
            with self.assertRaisesRegex(ValidationError, "expected a string mapping key"):
                read_yaml(path)

    def test_core_only_and_split_pass_files(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for filename in ("data.yaml", "parameters.yaml", "profiles.yaml", "validation.yaml"):
                (root / filename).write_text((DIRECTORY / filename).read_text(encoding="utf-8"), encoding="utf-8")
            paths = [root / "first.yaml", root / "remaining.yaml"]
            for path, entries in zip(paths, (self.catalog.passes[:1], self.catalog.passes[1:])):
                path.write_text(yaml.safe_dump(entries), encoding="utf-8")
            catalog = load_catalog(root, paths)
            self.assertEqual(catalog.passes, self.catalog.passes)
            self.assertEqual(catalog.dependencies, self.catalog.dependencies)
            self.assertEqual(catalog.adapters, {})

    def test_cli_success(self):
        result = subprocess.run([sys.executable, str(DIRECTORY / "generate.py")],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Validated 11 passes", result.stdout)

    def test_cli_invalid_yaml(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "data.yaml").write_text("data: [", encoding="utf-8")
            result = subprocess.run(
                [sys.executable, str(DIRECTORY / "generate.py"), "--directory", str(root)],
                capture_output=True, text=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("Terrain DSL error:", result.stderr)
            self.assertNotIn("Traceback", result.stderr)


if __name__ == "__main__":
    unittest.main()
