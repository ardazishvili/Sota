"""Match findings within one saved case, keeping repeated occurrences distinct."""

from collections import defaultdict


def findings(result):
    for index, step in enumerate(result["steps"]):
        for rule in step.get("rules", []):
            for finding in rule["findings"]:
                yield index, rule, finding


def index(result):
    checked = set()
    occurrences = defaultdict(list)
    if result["status"] not in ("completed", "invalid", "mismatch"):
        return checked, occurrences
    for step, data in enumerate(result["steps"]):
        for rule in data["rules"]:
            if rule["status"] == "checked":
                checked.add((step, rule["pass"], rule["rule"]))
    for step, rule, finding in findings(result):
        key = (step, rule["pass"], rule["rule"], finding["explanation"],
               tuple(sorted(finding["tiles"])), tuple(sorted(map(tuple, finding["segments"]))))
        occurrences[key].append(finding)
    return checked, occurrences


def compare_findings(previous, current):
    if previous["case_id"] != current["case_id"]:
        raise ValueError("case ID differs from the baseline")
    old_checks, before = index(previous)
    new_checks, after = index(current)
    changes = []
    for key in sorted(before.keys() | after.keys()):
        old, new = before[key], after[key]
        for offset in range(max(len(old), len(new))):
            if offset < min(len(old), len(new)):
                status = "persistent"
            elif key[:3] not in old_checks or key[:3] not in new_checks:
                status = "unverified"
            else:
                status = "resolved" if offset < len(old) else "new"
            changes.append({"step": key[0], "pass": key[1], "rule": key[2], "status": status,
                            "previous": old[offset] if offset < len(old) else None,
                            "current": new[offset] if offset < len(new) else None})
    return changes
