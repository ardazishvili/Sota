#!/usr/bin/env python3
"""Run native terrain checks in separate headless Godot processes."""

import argparse
from collections import Counter
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from godot_checkout import DEFAULT_VERSION, checkout
from terrain.batch import ROOT, run_batch
from terrain.cases import load_case
from terrain.report import case_files
from terrain.sampling import generate_cases


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["run", "replay", "verify"])
    parser.add_argument("source", type=Path, nargs="?", help="Case JSON for replay or saved cases directory for verify")
    parser.add_argument("--cases", type=int, default=100)
    parser.add_argument("--seed", type=int, default=42)
    parser.add_argument("--workers", type=int, default=1)
    parser.add_argument("--timeout", type=float, default=60)
    parser.add_argument("--godot", type=Path, default=checkout(DEFAULT_VERSION)[0] /
                        "bin/godot.linuxbsd.editor.x86_64")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--input-dir", type=Path, help="Reuse saved case files instead of sampling new inputs")
    parser.add_argument("--grids-only", action="store_true", help="Run hexagonal and rectangular grids only")
    parser.add_argument("--compare", action="store_true", help="Compare typed snapshots across generation paths")
    args = parser.parse_args()
    if args.command == "run" and args.source:
        parser.error("use --input-dir to run saved cases")
    if args.command != "run" and (not args.source or args.input_dir):
        parser.error("replay and verify require a source path")
    if min(args.cases, args.workers) < 1 or not math.isfinite(args.timeout) or args.timeout <= 0:
        parser.error("cases, workers and timeout must be positive")
    binary = args.godot.expanduser().resolve()
    if not binary.is_file():
        parser.error(f"Godot editor with the Sota module is missing at {binary}")
    revision = {
        "sota_revision": subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(),
        "godot_version": subprocess.check_output([str(binary), "--version"], text=True).strip(),
        "build_mode": "module",
    }
    output = args.output
    if output is None:
        base = ROOT / ".cache/terrain/validation"
        base.mkdir(parents=True, exist_ok=True)
        output = Path(tempfile.mkdtemp(prefix="run-", dir=base)) / "cases"
    print(f"Output directory {output}", flush=True)
    baselines = None
    if args.source or args.input_dir:
        paths = [args.source] if args.command == "replay" else case_files(args.source or args.input_dir)
        cases = []
        if args.command == "verify" or (args.command == "replay" and args.source.with_suffix(".result.json").exists()):
            baselines = []
        for path in paths:
            try:
                case = load_case(path)
                if args.grids_only and case["settings"]["layout"] == "polyhedron":
                    continue
                if baselines is not None:
                    baseline = json.loads(path.with_suffix(".result.json").read_text(encoding="utf-8"))
                    if baseline["case_id"] != case["case_id"]:
                        parser.error(f"baseline ID does not match {path}")
                    baselines.append(baseline)
                cases.append(case)
            except (OSError, ValueError, KeyError) as error:
                parser.error(f"{path}: {error}")
        if not cases:
            parser.error("no matching saved cases")
    else:
        cases = generate_cases(args.cases, args.seed, revision, grids_only=args.grids_only)
    results = run_batch(binary, cases, output, args.workers, args.timeout, revision, args.compare, baselines)
    counts = Counter(result["status"] for result in results)
    print(dict(counts))
    print(f"Reports {output / 'report.md'} and {output / 'report.json'}")
    return int(counts["completed"] != len(results))


if __name__ == "__main__":
    sys.exit(main())
