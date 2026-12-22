"""Regression tests for deterministic C++ descriptor generation."""

from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from terrain.cpp_descriptors import GenerationError, generate_header, render_header
from terrain.generate import load_catalog, validate_parameters


DIRECTORY = Path(__file__).resolve().parent


class CppDescriptorTests(unittest.TestCase):
    def setUp(self):
        self.catalog = load_catalog(DIRECTORY)

    def test_generation_is_deterministic(self):
        original = render_header(self.catalog)
        self.catalog.passes.reverse()
        self.assertEqual(render_header(self.catalog), original)
        with tempfile.TemporaryDirectory() as directory:
            output = generate_header(self.catalog, Path(directory))
            timestamp = output.stat().st_mtime_ns
            self.assertEqual(generate_header(self.catalog, Path(directory)), output)
            self.assertEqual(output.stat().st_mtime_ns, timestamp)
            self.assertEqual(output.read_text(encoding="utf-8"), original)

    def test_parameter_default_changes_generated_traits(self):
        parameters = self.catalog.parameter_catalog["parameters"]
        original = render_header(self.catalog)
        parameters["river_density"]["default"] = 1.5
        parameters["biome_noise"]["demo_default"]["seed"] = 321
        validate_parameters(self.catalog.parameter_catalog)
        updated = render_header(self.catalog)
        self.assertNotEqual(updated, original)
        self.assertIn("return 1.5f;", updated)
        self.assertIn("noise.seed = 321;", updated)

    def test_engine_assets_stay_out_of_generated_core(self):
        original = render_header(self.catalog)
        self.assertNotIn("res://", original)
        self.assertNotIn(".tres", original)
        self.catalog.adapters["godot"]["surface_profiles"]["desert"] = "res://custom.tres"
        self.catalog.adapters["godot"]["vegetation_assets"]["palm"] = "res://custom.glb"
        self.assertEqual(render_header(self.catalog), original)

    def test_incompatible_native_parameter_mapping(self):
        declaration = self.catalog.parameter_catalog["parameters"]["temperature_cutoffs"]
        declaration["type"] = "float3"
        declaration["default"] = [0.1, 0.5, 0.9]
        validate_parameters(self.catalog.parameter_catalog)
        with self.assertRaisesRegex(GenerationError, "native cutoff mapping requires float2"):
            render_header(self.catalog)

    def test_cpp_identifier_collision(self):
        parameters = self.catalog.parameter_catalog["parameters"]
        parameters["grid__size"] = parameters["grid_size"].copy()
        with self.assertRaisesRegex(GenerationError, "identifiers collide"):
            render_header(self.catalog)

    def test_native_float_overflow(self):
        self.catalog.parameter_catalog["parameters"]["vegetation_density"]["default"] = 1e100
        validate_parameters(self.catalog.parameter_catalog)
        with self.assertRaisesRegex(GenerationError, "cannot be represented"):
            render_header(self.catalog)

    def test_cli_generates_header(self):
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "generated"
            result = subprocess.run(
                [sys.executable, str(DIRECTORY / "generate.py"), "--output-dir", str(output)],
                capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual((output / "terrain_catalog.generated.h").read_text(encoding="utf-8"),
                             render_header(self.catalog))


if __name__ == "__main__":
    unittest.main()
