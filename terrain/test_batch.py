"""Worker failure isolation without requiring a local Godot build."""

import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from terrain.batch import first_difference, run_batch
from terrain.cases import make_case


class WorkerTests(unittest.TestCase):
    def test_comparison_respects_presence_types_and_numeric_tolerance(self):
        baseline = {"geometry": [[7, [1.0, 0.0, 2.0]]], "temperature": None}
        self.assertIsNone(first_difference(baseline, {"geometry": [[7, [1.00001, 0.0, 2.0]]],
                                                      "temperature": None}))
        self.assertIn("terrain.geometry[0][1][0]", first_difference(
            baseline, {"geometry": [[7, [1.01, 0.0, 2.0]]], "temperature": None}))
        self.assertIn("terrain.temperature", first_difference(baseline, {**baseline, "temperature": []}))
        self.assertIsNotNone(first_difference([1], [True]))
        self.assertIsNotNone(first_difference([float("inf")], [float("inf")]))

    def test_batch_continues_after_crash_and_timeout(self):
        origin = {"sota_revision": "example", "godot_version": "4.7", "build_mode": "module"}
        cases = [make_case(name, {"grid_size": 1}, origin) for name in ("crash", "timeout", "ok")]
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "cases"
            binary = Path(directory) / "worker"
            binary.write_text("""#!/usr/bin/env python3
import json
from pathlib import Path
import signal
import sys
import time

case = json.loads(Path(sys.argv[-2]).read_text())
print("SOTA_PASS_STARTED  base_terrain", flush=True)
print("SOTA_PASS_COMPLETED  base_terrain", flush=True)
print("SOTA_PASS_STARTED  temperature", flush=True)
if case["case_id"] == "crash":
    signal.raise_signal(signal.SIGTERM)
if case["case_id"] == "timeout":
    time.sleep(5)
finding = {"explanation": "gradient", "tiles": [1, 2]}
rule = {"rule": "temperature_difference", "severity": "warning", "pass": "temperature",
        "findings": [finding, {**finding, "tiles": [2, 3]}]}
Path(sys.argv[-1]).write_text(json.dumps({"case_id": case["case_id"], "steps": [{"status": "completed", "rules": [rule]}]}))
""", encoding="utf-8")
            binary.chmod(0o755)
            with patch("builtins.print"):
                results = run_batch(binary, cases, output, 1, 0.5, origin)
            self.assertEqual([item["status"] for item in results], ["crashed", "timeout", "completed"])
            for item in results[:2]:
                self.assertEqual(item["last_started"], "temperature")
                self.assertEqual(item["last_completed"], "base_terrain")
            self.assertEqual(len(list(output.glob("*.result.json"))), 3)
            report = json.loads((output / "report.json").read_text())
            self.assertEqual(report["statuses"], {"crashed": 1, "timeout": 1, "completed": 1})
            self.assertTrue(all(case["seconds"] > 0 for case in report["cases"]))
            self.assertIn("case-0000.log", (output / "report.md").read_text())
            group, = report["groups"]
            self.assertEqual((group["case_count"], group["finding_count"]), (1, 2))
            self.assertEqual(group["example"]["input"], "case-0002.json")
