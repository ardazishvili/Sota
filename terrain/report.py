"""Local reports for resolved terrain cases and native worker results."""

from collections import Counter
import json
from pathlib import Path

from terrain.cases import encode_case, load_case
from terrain.verification import compare_findings, findings


def case_files(directory):
    return sorted(path for path in Path(directory).glob("case-*.json")
                  if not path.name.endswith(".result.json"))


def profile_name(case):
    settings = case["settings"]
    layout = settings["layout"]
    return layout if layout != "polyhedron" else layout + "/" + settings["polyhedron_mesh_style"]


def collect(directory, baselines=None):
    """Count individual findings and distinct affected cases independently."""
    groups = {}
    counts = {key: Counter() for key in ("rule", "severity", "profile", "pass")}
    cases = []
    statuses = Counter()
    changes = Counter()
    for path in case_files(directory):
        case = load_case(path)
        result_path = path.with_suffix(".result.json")
        result = json.loads(result_path.read_text(encoding="utf-8"))
        if result["case_id"] != case["case_id"]:
            raise ValueError(f"{result_path}: case ID does not match the saved input")
        profile = profile_name(case)
        statuses[result["status"]] += 1
        log = path.with_suffix(".log")
        entry = {
            "case_id": case["case_id"], "profile": profile, "input": path.name, "result": result_path.name,
            "log": log.name if log.exists() else path.with_suffix(".log.gz").name,
            "status": result["status"], "seconds": result.get("seconds"),
            "last_started": result["last_started"], "last_completed": result["last_completed"],
            "revision": result["revision"], "finding_count": 0,
        }
        for field in ("returncode", "error", "comparisons"):
            if field in result:
                entry[field] = result[field]
        cases.append(entry)
        if baselines is not None:
            baseline = baselines[int(path.stem.removeprefix("case-"))]
            entry["baseline"] = baseline["revision"]
            entry["changes"] = compare_findings(baseline, result)
            changes.update(change["status"] for change in entry["changes"])
        seen = set()
        for step, rule, finding in findings(result):
            category = finding["explanation"]
            key = (rule["rule"], rule["pass"], profile, category)
            if key not in groups:
                groups[key] = {
                    "rule": rule["rule"], "pass": rule["pass"], "profile": profile, "category": category,
                    "severity": rule["severity"], "case_count": 0, "finding_count": 0,
                    "example": {"input": path.name, "step": step, "finding": finding},
                }
            group = groups[key]
            group["finding_count"] += 1
            if key not in seen:
                group["case_count"] += 1
                seen.add(key)
            entry["finding_count"] += 1
            for field in counts:
                counts[field][profile if field == "profile" else rule[field]] += 1
    report = {"case_count": len(cases), "statuses": dict(statuses), "counts": counts,
              "groups": [groups[key] for key in sorted(groups)], "cases": cases}
    if baselines is not None:
        report["verification"] = {key: changes[key] for key in ("persistent", "resolved", "new", "unverified")}
    return report


def markdown(report):
    lines = ["# Terrain validation", "", f"Cases executed: {report['case_count']}", "",
             "| Outcome | Cases |", "| --- | ---: |"]
    for status in ("completed", "invalid", "failed", "crashed", "timeout", "mismatch"):
        lines.append(f"| {status} | {report['statuses'].get(status, 0)} |")
    if "verification" in report:
        lines += ["", "## Verification", ""]
        lines += [f"- {status.capitalize()} findings: {count}" for status, count in report["verification"].items()]
        lines += ["", "| Case | Step | Pass | Rule | Status | Tiles | Segments | Previous | Current |",
                  "| --- | ---: | --- | --- | --- | --- | --- | ---: | ---: |"]
        for case in report["cases"]:
            for change in case["changes"]:
                finding = change["current"] or change["previous"]
                previous = (change["previous"] or {}).get("measured", "—")
                current = (change["current"] or {}).get("measured", "—")
                lines.append(f"| [{case['case_id']}]({case['input']}) | {change['step']} | {change['pass']} | "
                             f"{change['rule']} | {change['status']} | {finding['tiles']} | {finding['segments']} | "
                             f"{previous} | {current} |")
    lines += ["", "## Findings", "", "| Rule | Severity | Pass | Profile | Category | Cases | Findings | Example |",
              "| --- | --- | --- | --- | --- | ---: | ---: | --- |"]
    for group in report["groups"]:
        example = group["example"]["input"]
        category = group["category"].replace("|", "\\|")
        lines.append(f"| {group['rule']} | {group['severity']} | {group['pass']} | {group['profile']} | "
                     f"{category} | {group['case_count']} | {group['finding_count']} | [{example}]({example}) |")
    lines += ["", "## Cases", "", "| Case | Profile | Outcome | Last started | Last completed | Seconds | Findings | Files |",
              "| --- | --- | --- | --- | --- | ---: | ---: | --- |"]
    for case in report["cases"]:
        duration = f"{case['seconds']:.3f}" if case["seconds"] is not None else "—"
        lines.append(f"| [{case['case_id']}]({case['input']}) | {case['profile']} | {case['status']} | "
                     f"{case['last_started'] or '—'} | {case['last_completed'] or '—'} | {duration} | "
                     f"{case['finding_count']} | [Result]({case['result']}) · [Log]({case['log']}) |")
    return "\n".join(lines) + "\n"


def write_report(directory, baselines=None):
    report = collect(directory, baselines)
    (directory / "report.json").write_text(encode_case(report), encoding="utf-8")
    (directory / "report.md").write_text(markdown(report), encoding="utf-8")
    return report
