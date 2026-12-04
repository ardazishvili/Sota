#!/usr/bin/env python3
"""Refresh the Sota roadmap from GitHub milestones and issues."""

import argparse
from html import escape
import json
import os
from pathlib import Path
from urllib.request import Request, urlopen


MILESTONES = (3, 4, 5, 6, 2)
ISSUE_ORDER = {2: (167, 9, 136, 137, 15, 82, 139, 138)}
TEMPLATE = Path(__file__).with_name("index.html")
BEGIN = "<!-- roadmap:begin -->"
END = "<!-- roadmap:end -->"


def github_items(path):
    repository = os.environ.get("GITHUB_REPOSITORY", "ardazishvili/Sota")
    api_url = os.environ.get("GITHUB_API_URL", "https://api.github.com")
    headers = {"Accept": "application/vnd.github+json"}
    if token := os.environ.get("GITHUB_TOKEN"):
        headers["Authorization"] = f"Bearer {token}"
    for page in range(1, 10_000):
        url = f"{api_url}/repos/{repository}/{path}&per_page=100&page={page}"
        with urlopen(Request(url, headers=headers), timeout=30) as response:
            items = json.load(response)
        yield from items
        if len(items) < 100:
            return
    raise RuntimeError(f"Exceeded the GitHub pagination limit for {path}")


def render_milestone(milestone, issues):
    order = {number: position for position, number in enumerate(ISSUE_ORDER.get(milestone["number"], ()))}
    issues = sorted(
        issues,
        key=lambda issue: (order.get(issue["number"], len(order)), issue["state"] == "closed", issue["number"]),
    )
    closed = sum(issue["state"] == "closed" for issue in issues)
    progress = "<span>No issues assigned</span>"
    details = ""
    if issues:
        progress = (
            f'<progress value="{closed}" max="{len(issues)}" aria-label="Closed issues"></progress>'
            f"<span>{closed} of {len(issues)} closed</span>"
        )
        entries = []
        for issue in issues:
            state = "Closed" if issue["state"] == "closed" else "Open"
            entries.append(
                f'<li><a href="{escape(issue["html_url"])}"><span class="number">#{issue["number"]}</span> '
                f'{escape(issue["title"])}</a><span class="state {state.lower()}">{state}</span></li>'
            )
        details = f"<details><summary>View {len(issues)} GitHub issues</summary><ul>{''.join(entries)}</ul></details>"
    return (
        f'<li class="milestone"><h2><a href="{escape(milestone["html_url"])}">'
        f'{escape(milestone["title"])}</a></h2><p>{escape(milestone["description"] or "")}</p>'
        f'<div class="progress">{progress}</div>{details}</li>'
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="HTML output path")
    args = parser.parse_args()

    milestones = {item["number"]: item for item in github_items("milestones?state=all")}
    sections = []
    for number in MILESTONES:
        milestone = milestones.get(number)
        if milestone:
            issues = (
                issue for issue in github_items(f"issues?milestone={number}&state=all")
                if "pull_request" not in issue
            )
            sections.append(render_milestone(milestone, issues))

    template = TEMPLATE.read_text(encoding="utf-8")
    before, rest = template.split(BEGIN, 1)
    _, after = rest.split(END, 1)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        before + BEGIN + "\n" + "\n".join(sections) + "\n" + END + after, encoding="utf-8"
    )


if __name__ == "__main__":
    main()
