#!/usr/bin/env python3
"""Resolve the pinned Godot source checkouts used by Sota build tests."""

import argparse
from pathlib import Path
import subprocess


DEFAULT_VERSION = "4.7"
CHECKOUTS = {
    "4.4": ("godot", "4c311cbee68c0b66ff8ebb8b0defdd9979dd2a41"),
    "4.5": ("godot-4.5", "876b290332ec6f2e6d173d08162a02aa7e6ca46d"),
    "4.6": ("godot-4.6", "89cea143987d564363e15d207438530651d943ac"),
    "4.7": ("godot-4.7", "5b4e0cb0fd279832bbdd69fed5354d4e5ad26f88"),
}


def checkout(version, source=None):
    directory, commit = CHECKOUTS[version]
    source = source if source is not None else Path.home() / "repos" / directory
    return source.expanduser().resolve(), commit


def validate_checkout(version, source, commit):
    if not all((source / name).is_file() for name in ("SConstruct", "version.py")):
        raise ValueError(f"Godot {version} source checkout is missing at {source} (expected commit {commit}).")
    try:
        result = subprocess.run(["git", "-C", str(source), "rev-parse", "HEAD"],
                                capture_output=True, text=True, check=True)
    except (OSError, subprocess.CalledProcessError) as error:
        raise ValueError(f"Cannot read the Git commit of the Godot {version} checkout at {source}.") from error
    actual = result.stdout.strip()
    if actual != commit:
        raise ValueError(f"Godot {version} checkout at {source} is at {actual}, expected {commit}.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", choices=CHECKOUTS, default=DEFAULT_VERSION)
    parser.add_argument("--validate", action="store_true", help="require a checkout at the pinned commit")
    args = parser.parse_args()

    source, commit = checkout(args.version)
    if args.validate:
        try:
            validate_checkout(args.version, source, commit)
        except ValueError as error:
            parser.exit(1, f"{error}\n")
    print(f"{source}\t{commit}")


if __name__ == "__main__":
    main()
