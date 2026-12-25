"""Reproducibility and input validation for headless terrain cases."""

from pathlib import Path
import tempfile
import unittest

from terrain.cases import encode_case, load_case, make_case
from terrain.generate import ValidationError
from terrain.sampling import generate_cases


ORIGIN = {"sota_revision": "example", "godot_version": "4.7", "build_mode": "module"}


class TerrainCases(unittest.TestCase):
    def test_grid_only_sampling_preserves_count_and_prefix(self):
        cases = list(generate_cases(24, 42, ORIGIN, grids_only=True))
        self.assertEqual(len(cases), 24)
        self.assertEqual(cases[:15], list(generate_cases(15, 42, ORIGIN, grids_only=True)))
        self.assertEqual({case["settings"]["layout"] for case in cases}, {"hexagonal_grid", "rectangular_grid"})

    def test_fixed_batch_is_reproducible_and_covers_all_profiles(self):
        cases = list(generate_cases(100, 42, ORIGIN))
        self.assertEqual(cases, list(generate_cases(100, 42, ORIGIN)))
        self.assertEqual(cases[:5], list(generate_cases(5, 42, ORIGIN)))
        self.assertEqual(len({case["case_id"] for case in cases}), 100)
        self.assertEqual({case["settings"]["layout"] for case in cases},
                         {"hexagonal_grid", "rectangular_grid", "polyhedron"})
        self.assertEqual({case["settings"]["polyhedron_mesh_style"] for case in cases
                          if case["settings"]["layout"] == "polyhedron"}, {"prism", "ridge", "noise"})
        self.assertNotEqual(cases[20]["settings"], list(generate_cases(21, 43, ORIGIN))[-1]["settings"])
        for case in cases:
            settings = case["settings"]
            self.assertTrue(1 <= settings["divisions"] <= 6)
            self.assertTrue(0.5 <= settings["tile_diameter"] <= 2.0)
            self.assertTrue(1 <= settings["patch_resolution"] <= 3)
            self.assertTrue(0.25 <= settings["river_density"] <= 4.0)
            self.assertTrue(0.25 <= settings["river_length"] <= 4.0)
            for key in ("temperature_cutoffs", "moisture_cutoffs"):
                low, high = settings[key]
                self.assertTrue(0 <= low < high <= 1)

    def test_round_trip_resolves_defaults_and_preserves_edit_order(self):
        case = make_case("grid-1", {"grid_size": 1, "biome_noise": {"seed": 22}}, ORIGIN,
                         authored_biomes="PPPWPPP", authored_rivers=[],
                         limits={"river_bend": 90}, edits=[
                             {"maximum_stage": 3},
                             {"settings": {"climate_seed": 17, "climate_enabled": True}},
                             {"maximum_stage": 11},
                         ])
        self.assertEqual(case["settings"]["biome_noise"]["frequency"], 0.01)
        self.assertEqual(case["limits"]["river_bend"], 90)
        self.assertEqual(case["limits"]["river_confluence"], 30)
        self.assertEqual([edit["maximum_stage"] for edit in case["edits"]], [3, 3, 11])
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "case.json"
            path.write_text(encode_case(case), encoding="utf-8")
            self.assertEqual(load_case(path), case)
            del case["settings"]["biome_noise"]["seed"]
            path.write_text(encode_case(case), encoding="utf-8")
            with self.assertRaisesRegex(ValidationError, "fully resolved"):
                load_case(path)
            case["schema_version"] = 2
            path.write_text(encode_case(case), encoding="utf-8")
            with self.assertRaisesRegex(ValidationError, "unsupported"):
                load_case(path)

    def test_profile_defaults_and_distinct_authored_inputs(self):
        globe = make_case("globe", {"layout": "polyhedron"}, ORIGIN)
        self.assertEqual(globe["settings"]["divisions"], 1)
        self.assertEqual(globe["settings"]["lake_runoff_threshold"], 80.0)
        self.assertIsNone(globe["authored_rivers"])
        grid = make_case("grid", {"grid_size": 1}, ORIGIN, authored_rivers=[])
        self.assertEqual(grid["authored_rivers"], [])
        self.assertEqual(grid["settings"]["divisions"], 3)

    def test_invalid_inputs(self):
        for kwargs in (
            {"maximum_stage": 0}, {"limits": {"river_bend": 181}},
            {"limits": {"river_confluence": float("nan")}},
            {"authored_biomes": "X"}, {"authored_rivers": [{"points": [[0, 0, 0], [1, 0, 1]], "widths": [1]}]},
            {"edits": [{"settings": {"layout": "polyhedron"}}]},
            {"edits": [{"settings": {"lake_runoff_threshold": 1}}]},
            {"edits": [{"settings": {"temperature_cutoffs": [0.7, 0.2]}}]},
        ):
            with self.subTest(kwargs=kwargs), self.assertRaises(ValidationError):
                make_case("grid", {"grid_size": 1}, ORIGIN, **kwargs)
