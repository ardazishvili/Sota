#!/usr/bin/env python3
"""Package the desktop smoke build outputs for manual testing."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
from tempfile import TemporaryDirectory
from zipfile import BadZipFile

from godot_checkout import CHECKOUTS
from prepare_test_env import (
    ARCH, MANIFEST, check_stock_editor, download_editor, editor_names, library_name, load_package,
    require_file,
)


ROOT = Path(__file__).resolve().parents[1]
PLUGIN_SETTING = 'enabled=PackedStringArray("res://addons/sota/plugin.cfg")'


def write_package(stage, system, mode, version, editor_dir):
    name = f"project-{mode}"
    project = stage / name
    tracked = subprocess.check_output(["git", "ls-files", "-z", "--", "project/"], cwd=ROOT)
    for entry in os.fsdecode(tracked).split("\0"):
        if not entry:
            continue
        source = Path(entry)
        relative = source.relative_to("project")
        if ".godot" in relative.parts or relative.parts[:3] == ("addons", "sota", "bin"):
            continue
        if mode == "module" and relative.parts[:2] == ("addons", "sota"):
            continue
        target = project / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT / source, target)

    if mode == "module":
        config = project / "project.godot"
        text = config.read_text(encoding="utf-8")
        section = f"\n[editor_plugins]\n\n{PLUGIN_SETTING}\n"
        if section not in text:
            raise ValueError(f"Cannot find the expected Sota editor plugin section in {config}")
        config.write_text(text.replace(section, "", 1), encoding="utf-8")
        for editor in editor_names(system):
            target = stage / editor
            shutil.copy2(require_file(editor_dir / editor), target)
            if system == "linux":
                target.chmod(0o755)
    else:
        library = library_name(system)
        binaries = project / "addons/sota/bin"
        binaries.mkdir()
        shutil.copy2(require_file(ROOT / "project/addons/sota/bin" / library), binaries)

    (stage / MANIFEST).write_text(json.dumps({
        "mode": mode, "platform": system, "arch": ARCH, "godot_version": version,
    }, indent=2) + "\n", encoding="utf-8")
    shutil.copy2(ROOT / "scripts/prepare_test_env.py", stage)
    setup = "python3 prepare_test_env.py" if system == "linux" else "py -3 prepare_test_env.py"
    editor = ("The script uses the bundled Sota module editor." if mode == "module" else
              f"The script finds or downloads the stock Godot {version} stable editor. "
              "Use `--editor PATH` to point it at a matching installation.")
    (stage / "README.md").write_text(
        f"# Sota {mode} demo for {system} {ARCH}\n\n"
        f"Built with Godot {version} stable.\n\n"
        "1. Extract the entire archive into a new directory.\n"
        f"2. From that directory, run `{setup}`. {editor}\n"
        f"3. Run the printed command to open `{name}/project.godot` in the editor. "
        "Wait for Godot to finish importing the project.\n"
        "4. Press F5 to run the demo's main scene.\n",
        encoding="utf-8",
    )


def verify_package(archive, extracted):
    shutil.unpack_archive(archive, extracted)
    mode, system, version, project = load_package(extracted)
    launcher = ["wine"] if system == "windows" and sys.platform != "win32" else []
    if mode == "extension":
        editor = download_editor(extracted / "stock-godot", system, version)
        check_stock_editor(editor, system, version, launcher)
        if system == "windows":
            editor = editor.with_name(editor_names(system, version)[1])
    else:
        editor = extracted / editor_names(system)[-1]
        if system == "linux" and not os.access(editor, os.X_OK):
            raise ValueError(f"The extracted module editor is not executable: {editor}")

    command = [*launcher, str(editor), "--headless", "--path", "."]
    env = dict(os.environ, XDG_DATA_HOME=str(extracted / "user-data"),
               XDG_CACHE_HOME=str(extracted / "cache"), XDG_CONFIG_HOME=str(extracted / "config"))
    for options in (["--editor", "--import"], ["--quit-after", "5"]):
        result = subprocess.run(command + options, cwd=project, env=env, timeout=180,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                text=True, errors="replace")
        print(result.stdout, end="", flush=True)
        if result.returncode or any(line.startswith(("ERROR:", "SCRIPT ERROR:", "Parse Error:"))
                                    for line in result.stdout.splitlines()):
            raise ValueError(f"Godot failed to run {archive.name} with {' '.join(options)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--platform", choices=("linux", "windows"), required=True)
    parser.add_argument("--godot-version", choices=CHECKOUTS, required=True)
    parser.add_argument("--editor-dir", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path, required=True)
    parser.add_argument("--verify", action="store_true", help="import and run both freshly extracted demos")
    args = parser.parse_args()
    output = args.output_dir.resolve()
    try:
        output.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(prefix="sota-package-", dir=output) as temporary:
            work = Path(temporary)
            archives = []
            for mode in ("extension", "module"):
                stage = work / mode
                stage.mkdir()
                write_package(stage, args.platform, mode, args.godot_version, args.editor_dir)
                name = f"sota-{mode}-{args.platform}-{ARCH}"
                archive_format = "gztar" if (args.platform, mode) == ("linux", "module") else "zip"
                archive = Path(shutil.make_archive(str(work / name), archive_format, root_dir=stage))
                if args.verify:
                    with TemporaryDirectory(prefix="extracted-", dir=work) as directory:
                        verify_package(archive, Path(directory))
                archives.append(archive)
            for archive in archives:
                archive.replace(output / archive.name)
                print(output / archive.name)
    except (OSError, ValueError, KeyError, BadZipFile, tarfile.TarError, subprocess.SubprocessError) as error:
        parser.exit(1, f"Could not package the manual tests: {error}\n")


if __name__ == "__main__":
    main()
