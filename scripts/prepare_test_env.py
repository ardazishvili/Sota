#!/usr/bin/env python3
"""Prepare a Sota manual test download using Python 3's standard library."""

import argparse
import json
import platform
from pathlib import Path
import re
import shlex
import shutil
import stat
import subprocess
import sys
from tempfile import TemporaryDirectory
from urllib.request import urlopen
from zipfile import BadZipFile, ZipFile


ROOT = Path(__file__).resolve().parent
MANIFEST = "package.json"
ARCH = "x86_64"


def library_name(system):
    suffix = {"linux": "so", "windows": "dll"}[system]
    return f"libsota.{system}.debug.{ARCH}.{suffix}"


def editor_names(system, version=None):
    if version is None:
        return ("godot",) if system == "linux" else ("godot.exe", "godot.console.exe")
    stem = f"Godot_v{version}-stable"
    if system == "linux":
        return (f"{stem}_linux.x86_64",)
    return (f"{stem}_win64.exe", f"{stem}_win64_console.exe")


def require_file(path):
    if not path.is_file() or not path.stat().st_size:
        raise ValueError(f"Missing or empty file: {path}")
    return path


def make_executable(path):
    mode = path.stat().st_mode
    if not mode & stat.S_IXUSR:
        path.chmod(mode | stat.S_IXUSR)


def load_package(root):
    package = json.loads((root / MANIFEST).read_text(encoding="utf-8"))
    mode = package["mode"]
    system = package["platform"]
    version = package["godot_version"]
    if (mode not in ("extension", "module") or system not in ("linux", "windows")
            or package["arch"] != ARCH or not re.fullmatch(r"[0-9]+\.[0-9]+(?:\.[0-9]+)?", version)):
        raise ValueError(f"Invalid package metadata in {root / MANIFEST}")
    project = root / f"project-{mode}"
    config = require_file(project / "project.godot").read_text(encoding="utf-8")
    main_scene = re.search(r'^run/main_scene="res://([^"]+)"$', config, re.MULTILINE)
    if main_scene is None:
        raise ValueError(f"No demo main scene is configured in {project / 'project.godot'}")
    require_file(project / main_scene[1])
    addon = project / "addons/sota"
    if mode == "extension":
        require_file(addon / "plugin.cfg")
        require_file(addon / "sota.gdextension")
        require_file(addon / "bin" / library_name(system))
    else:
        if addon.exists() or "res://addons/sota/plugin.cfg" in config:
            raise ValueError("The module demo still references the Sota extension")
        for name in editor_names(system):
            require_file(root / name)
    return mode, system, version, project


def download_editor(destination, system, version):
    names = editor_names(system, version)
    destination.mkdir(parents=True, exist_ok=True)
    release = f"https://github.com/godotengine/godot-builds/releases/download/{version}-stable"
    url = f"{release}/{names[0]}.zip"
    print(f"Downloading {url}", file=sys.stderr, flush=True)
    with TemporaryDirectory(dir=destination) as temporary:
        scratch = Path(temporary)
        archive = scratch / "editor.zip"
        with urlopen(url, timeout=60) as response, archive.open("wb") as target:
            shutil.copyfileobj(response, target)
        with ZipFile(archive) as source:
            members = {Path(member.filename).name: member for member in source.infolist()}
            for name in names:
                with source.open(members[name]) as binary, (scratch / name).open("wb") as target:
                    shutil.copyfileobj(binary, target)
        for name in names:
            require_file(scratch / name).replace(destination / name)
    return destination / names[0]


def check_stock_editor(editor, system, version, launcher=()):
    require_file(editor)
    with editor.open("rb") as binary:
        header = binary.read(64)
        if system == "linux":
            # 64-bit little-endian ELF with e_machine set to x86-64.
            matches = header.startswith(b"\x7fELF\x02\x01") and header[18:20] == b"\x3e\x00"
        else:
            # The PE header offset is stored in the DOS header at 0x3c.
            binary.seek(int.from_bytes(header[60:64], "little"))
            matches = header.startswith(b"MZ") and binary.read(6) == b"PE\0\0\x64\x86"
    if not matches:
        raise ValueError(f"Expected a {system} {ARCH} editor executable at {editor}")
    if system == "linux":
        make_executable(editor)
        version_binary = editor
    else:
        # Windows GUI editors print through their console companion when available.
        companions = (editor.with_name(f"{editor.stem}_console.exe"),
                      editor.with_name(f"{editor.stem}.console.exe"))
        version_binary = next((path for path in companions if path.is_file()), editor)
    result = subprocess.run([*launcher, str(version_binary), "--version"], capture_output=True,
                            text=True, errors="replace", timeout=60)
    stable_version = version if version.count(".") == 2 else f"{version}.0"
    prefixes = (f"{version}.stable.official.", f"{stable_version}.stable.official.")
    if result.returncode or not result.stdout.strip().startswith(prefixes):
        raise ValueError(f"Expected stock Godot {version} stable at {editor}, got {result.stdout.strip()!r}")


def find_editor(root, system, version, explicit):
    if explicit is not None:
        editor = explicit.expanduser().resolve()
        check_stock_editor(editor, system, version)
        return editor

    names = editor_names(system, version)
    cache = root / "stock-godot"
    generic = "godot" if system == "linux" else "godot.exe"
    candidates = [root / names[0], cache / names[0]]
    candidates.extend(Path(found).resolve() for name in (names[0], generic)
                      if (found := shutil.which(name)))
    for editor in candidates:
        if editor.is_file():
            try:
                check_stock_editor(editor, system, version)
                return editor
            except (OSError, ValueError, subprocess.SubprocessError) as error:
                print(f"Skipping {editor}: {error}", file=sys.stderr)
    editor = download_editor(cache, system, version)
    check_stock_editor(editor, system, version)
    return editor


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--editor", type=Path, help="path to an installed stock Godot editor (extension only)")
    args = parser.parse_args()
    try:
        mode, system, version, project = load_package(ROOT)
        if platform.system().lower() != system or platform.machine().lower() not in ("amd64", "x86_64"):
            raise ValueError(f"This package requires {system} {ARCH}")
        if mode == "module":
            if args.editor:
                raise ValueError("Use the bundled editor for the module package")
            editor = ROOT / editor_names(system)[0]
            if system == "linux":
                make_executable(editor)
        else:
            editor = find_editor(ROOT, system, version, args.editor)
        command = [str(editor), "--editor", "--path", str(project)]
        if system == "windows":
            quoted = ["'" + arg.replace("'", "''") + "'" for arg in command]
            print("& " + " ".join(quoted))
        else:
            print(shlex.join(command))
    except (OSError, ValueError, KeyError, TypeError, BadZipFile, subprocess.SubprocessError) as error:
        parser.exit(1, f"Could not prepare the test environment: {error}\n")


if __name__ == "__main__":
    main()
