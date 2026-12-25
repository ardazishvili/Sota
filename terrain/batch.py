"""Isolated headless Godot workers for resolved terrain cases."""

from concurrent.futures import ThreadPoolExecutor
import gzip
import json
import math
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from terrain.cases import encode_case, load_case
from terrain.report import write_report


ROOT = Path(__file__).resolve().parents[1]
WORKER = ROOT / "scripts/terrain_worker.gd"
CASE_SCRIPT = Path("addons/sota/terrain_case.gd")


def progress(log):
    result = {"last_started": None, "last_completed": None}
    for line in log:
        if line.startswith("SOTA_PASS_STARTED "):
            result["last_started"] = line.split(maxsplit=1)[1].strip()
        elif line.startswith("SOTA_PASS_COMPLETED "):
            result["last_completed"] = line.split(maxsplit=1)[1].strip()
        elif "SCRIPT ERROR:" in line:
            result["status"] = "failed"
    return result


def first_difference(expected, actual, path="terrain"):
    """Match the native terrain reference's absolute tolerance for real values."""
    if type(expected) != type(actual):
        return f"{path}: different types"
    if isinstance(expected, dict):
        if expected.keys() != actual.keys():
            return f"{path}: different fields"
        for key in expected:
            mismatch = first_difference(expected[key], actual[key], f"{path}.{key}")
            if mismatch:
                return mismatch
    elif isinstance(expected, list):
        if len(expected) != len(actual):
            return f"{path}: different lengths ({len(expected)} != {len(actual)})"
        for index, (left, right) in enumerate(zip(expected, actual)):
            mismatch = first_difference(left, right, f"{path}[{index}]")
            if mismatch:
                return mismatch
    elif isinstance(expected, float):
        if not math.isfinite(expected) or not math.isfinite(actual) or abs(expected - actual) > 0.0001:
            return f"{path}: {expected} != {actual}"
    elif expected != actual:
        return f"{path}: {expected} != {actual}"
    return None


def compare_results(data, case_path, result):
    baseline = data["snapshot"]
    snapshot = case_path.with_suffix(".snapshot.json.gz")
    snapshot.write_bytes(gzip.compress(json.dumps(baseline, separators=(",", ":"), allow_nan=False).encode(),
                                       compresslevel=3, mtime=0))
    result["snapshot"] = snapshot.name
    comparisons = {}
    for path, sample in data.get("comparisons", {}).items():
        mismatch = first_difference(baseline, sample["snapshot"])
        if sample["status"] != result["status"]:
            mismatch = f"status: {result['status']} != {sample['status']}"
        comparisons[path] = {"status": sample["status"], "difference": mismatch}
    result["comparisons"] = comparisons
    if any(entry["difference"] for entry in comparisons.values()):
        result["status"] = "mismatch"


def run_case(binary, case_path, timeout, revision, compare=False):
    started = time.perf_counter()
    case = load_case(case_path)
    result = {"case_id": case["case_id"], "revision": revision, "status": "failed", "steps": []}
    log_path = case_path.with_suffix(".log")
    with tempfile.TemporaryDirectory(prefix="sota-terrain-") as directory:
        project = Path(directory)
        (project / "project.godot").write_text('config_version=5\n[application]\nconfig/name="Terrain worker"\n',
                                               encoding="utf-8")
        shutil.copy2(WORKER, project)
        (project / CASE_SCRIPT).parent.mkdir(parents=True)
        shutil.copy2(ROOT / "project" / CASE_SCRIPT, project / CASE_SCRIPT)
        output = project / "result.json"
        command = [str(binary), "--headless", "--path", str(project), "--script", "res://terrain_worker.gd",
                   "--", str(case_path.resolve()), str(output)]
        if compare:
            command.append("--compare")
        with log_path.open("wb") as stream:
            try:
                process = subprocess.run(command, cwd=project, stdout=stream, stderr=subprocess.STDOUT,
                                         env=dict(os.environ, XDG_DATA_HOME=str(project / "user-data")),
                                         timeout=timeout)
            except subprocess.TimeoutExpired:
                result["status"] = "timeout"
            except OSError as error:
                result["error"] = str(error)
            else:
                result["returncode"] = process.returncode
                if process.returncode < 0:
                    result["status"] = "crashed"
                elif process.returncode == 0:
                    try:
                        data = json.loads(output.read_text(encoding="utf-8"))
                        if data["case_id"] != case["case_id"] or not data["steps"]:
                            raise ValueError("invalid worker result")
                        result["status"] = data["steps"][-1]["status"]
                        result["steps"] = data["steps"]
                        if compare:
                            compare_results(data, case_path, result)
                    except (OSError, ValueError, KeyError, TypeError) as error:
                        result["status"] = "failed"
                        result["error"] = str(error)
    with log_path.open(encoding="utf-8", errors="replace") as stream:
        result.update(progress(stream))
    if log_path.stat().st_size > 1024 * 1024:
        with log_path.open("rb") as source, gzip.open(log_path.with_suffix(".log.gz"), "wb", compresslevel=3) as target:
            shutil.copyfileobj(source, target)
        log_path.unlink()
    result["seconds"] = time.perf_counter() - started
    case_path.with_suffix(".result.json").write_text(encode_case(result), encoding="utf-8")
    return result


def run_batch(binary, cases, output, workers, timeout, revision, compare=False, baselines=None):
    output.mkdir(parents=True, exist_ok=False)
    paths = []
    for index, case in enumerate(cases):
        path = output / f"case-{index:04d}.json"
        path.write_text(encode_case(case), encoding="utf-8")
        paths.append(path)
    with ThreadPoolExecutor(max_workers=workers) as pool:
        futures = [pool.submit(run_case, binary, path, timeout, revision, compare) for path in paths]
        results = []
        for future in futures:
            result = future.result()
            results.append(result)
            print(result["case_id"], result["status"], result["last_completed"], flush=True)
    report = write_report(output, baselines)
    if baselines is not None:
        print("Verification", report["verification"])
    return results
