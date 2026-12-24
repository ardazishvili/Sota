#!/usr/bin/env python3
"""Build Sota with SCons and run desktop Godot integration checks."""

import argparse
import os
import re
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

from godot_checkout import CHECKOUTS, DEFAULT_VERSION, checkout, validate_checkout


ROOT = Path(__file__).resolve().parents[1]
ARCHITECTURES = {
    "linux": "x86_64",
    "windows": "x86_64",
    "android": "arm64",
}
TEMPLATES = ("template_debug", "template_release")
TARGETS = ("editor", *TEMPLATES)
MODES = ("module", "extension")
SMOKE_CASES = (("module", "editor"), ("extension", "template_debug"))
TEST_EDITOR_SUFFIX = "sota_tests"
SMOKE_FIXTURE = ROOT / "tests/smoke"


def build_matrix(args):
    for platform in args.platform or ARCHITECTURES:
        arch = ARCHITECTURES[platform]
        if args.arch and arch not in args.arch:
            continue
        cases = (SMOKE_CASES if args.suite == "smoke"
                 else [(mode, target) for mode in MODES for target in TARGETS])
        for mode, target in cases:
            if args.mode in ("both", mode) and (not args.target or target in args.target):
                yield platform, mode, arch, target


def runtime_binary(platform, mode, arch, target, godot, binaries, godot_version, extra_suffix=""):
    if mode == "module":
        engine_platform = "linuxbsd" if platform == "linux" else platform
        suffix = ".console.exe" if platform == "windows" else ""
        return godot / "bin" / f"godot.{engine_platform}.{target}.{arch}{extra_suffix}{suffix}"
    if target == "editor":
        if platform == "windows":
            return binaries / f"Godot_v{godot_version}-stable_win64_console.exe"
        return binaries / f"Godot_v{godot_version}-stable_linux.x86_64"
    variant = target.removeprefix("template_")
    if platform == "windows":
        return binaries / f"windows_{variant}_{arch}_console.exe"
    return binaries / f"linux_{variant}.{arch}"


def repair_linux_editor_archives(godot, arch):
    # Older CI jobs built tests=yes in this checkout under the same filenames.
    # Remove only archives that still reference the test code and the objects
    # that supplied those references.
    variant = f"linuxbsd.editor.{arch}"
    affected = (
        (f"main/libmain.{variant}.a", "test_main(int, char**)",
         (f"main/main.{variant}.o",)),
        (f"modules/libmodule_gdscript.{variant}.a", "GDScriptTests::",
         (f"modules/gdscript/gdscript.{variant}.o",
          f"modules/gdscript/register_types.{variant}.o")),
    )
    for archive, symbol, objects in affected:
        if not (godot / archive).is_file():
            continue
        result = subprocess.run(["nm", "--undefined-only", "--demangle", archive],
                                cwd=godot, capture_output=True, text=True, check=True)
        if symbol in result.stdout:
            print(f"Rebuilding {archive} because it references Godot test code", flush=True)
            for obj in objects:
                (godot / obj).unlink(missing_ok=True)
            (godot / archive).unlink()


def run_godot(platform, mode, arch, target, binary):
    use_wine = platform == "windows" and sys.platform != "win32"
    if platform == "windows":
        console_suffix = ".console.exe" if mode == "module" else "_console.exe"
        executable = binary.with_name(binary.name.removesuffix(console_suffix) + ".exe")
        if use_wine:
            # Run Godot directly without the Windows console wrapper's process monitor.
            binary = executable

    with TemporaryDirectory(prefix="sota-runtime-") as directory:
        project = Path(directory)
        shutil.copytree(SMOKE_FIXTURE, project, dirs_exist_ok=True,
                        ignore=shutil.ignore_patterns(".godot"))
        if target in TEMPLATES:
            # Stock templates look for project data beside the executable.
            if platform == "windows" and not use_wine:
                shutil.copy2(executable, project)
            binary = Path(shutil.copy2(binary, project))

        (project / ".godot").mkdir()
        (project / ".godot/global_script_class_cache.cfg").write_text("list=[]\n", encoding="utf-8")
        if mode == "extension":
            addon = project / "addons/sota"
            (addon / "bin").mkdir(parents=True)
            source = ROOT / "project/addons/sota"
            shutil.copy2(source / "sota.gdextension", addon)
            variant = "release" if target == "template_release" else "debug"
            suffix = "dll" if platform == "windows" else "so"
            library = f"libsota.{platform}.{variant}.{arch}.{suffix}"
            shutil.copy2(source / "bin" / library, addon / "bin")
            (project / ".godot/extension_list.cfg").write_text(
                "res://addons/sota/sota.gdextension\n", encoding="utf-8")

        command = [str(binary), "--headless"]
        if use_wine:
            command.insert(0, "wine")
        print(shlex.join(command), flush=True)
        env = dict(os.environ, XDG_DATA_HOME=str(project / "user-data"))
        try:
            output = subprocess.run(command, cwd=project, env=env, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, text=True, errors="replace", timeout=120)
        except subprocess.TimeoutExpired as error:
            if error.output:
                # TimeoutExpired carries bytes even when subprocess.run uses text mode.
                print(error.output.decode(errors="replace"), end="", flush=True)
            raise
    print(output.stdout, end="", flush=True)
    if output.returncode or "Sota runtime check passed" not in output.stdout.splitlines():
        raise RuntimeError(f"Godot runtime check failed (exit status {output.returncode})")
    if "SCRIPT ERROR:" in output.stdout:
        raise RuntimeError("Godot runtime check reported a script error")
    check_terrain_logs(output.stdout)


def check_terrain_logs(output):
    phases = (
        "grid layout", "tile offsets", "tile creation", "tile coordinate mapping",
        "biome grouping", "height preparation", "final height calculation", "normal calculation",
        "base terrain", "initial water bodies", "temperature", "atmospheric moisture and precipitation",
        "drainage and runoff", "lakes and basins", "river channel selection", "local moisture",
        "land cover", "climate relief", "rendering and vegetation",
    )
    lines = output.splitlines()
    for level in ("phases", "verbose"):
        start = f"Sota terrain smoke begin: {level}"
        end = f"Sota terrain smoke end: {level}"
        if start not in lines or end not in lines:
            raise RuntimeError(f"Missing terrain logging smoke output for {level}")
        # Module print_line adds spaces between arguments. GDExtension print concatenates them.
        logs = [" ".join(line.split()) for line in lines[lines.index(start) + 1:lines.index(end)]]
        conditional_phases = {
            "temperature": "Temperature",
            "atmospheric moisture and precipitation": "Atmospheric Moisture and Precipitation",
            "local moisture": "Local Moisture",
            "land cover": "Climate and Land Cover",
        }
        for phase in phases:
            if phase in conditional_phases and f"[Sota terrain] Skipped {conditional_phases[phase]}" in logs:
                continue
            if f"[Sota terrain] Starting {phase}" not in logs:
                raise RuntimeError(f"{level} scene did not log the start of {phase}")
            timing = rf"\[Sota terrain\] Finished {phase} in \d+(?:\.\d+)?(?:[eE][+-]?\d+)? ms"
            if any(re.fullmatch(timing, line) for line in logs) != (level == "verbose"):
                raise RuntimeError(f"Unexpected timing output for {phase} in the {level} scene")
        counts = r"\[Sota terrain\] Tiles: [1-9]\d* ?, biome groups: [1-9]\d*"
        if any(re.fullmatch(counts, line) for line in logs) != (level == "verbose"):
            raise RuntimeError(f"Unexpected tile and biome group counts in the {level} scene")


def run_windows_unit_tests(binary):
    command = [str(binary), "--headless", "--test", "--test-case=*[Sota]*", "--no-colors"]
    if sys.platform != "win32":
        command.insert(0, "wine")
    print(shlex.join(command), flush=True)
    with TemporaryDirectory(prefix="sota-unit-tests-") as directory:
        result = subprocess.run(command, cwd=directory, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True, errors="replace", timeout=120)
    print(result.stdout, end="", flush=True)
    if result.returncode:
        raise RuntimeError(f"Godot module tests failed (exit status {result.returncode})")
    if not re.search(r"test cases:\s+[1-9][0-9]*\s*\|", result.stdout):
        raise RuntimeError("Godot did not report running any Sota module test cases")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--godot-version", choices=CHECKOUTS,
                        default=os.environ.get("SOTA_GODOT_VERSION") or DEFAULT_VERSION,
                        help=f"Godot source version (also read from SOTA_GODOT_VERSION, default: {DEFAULT_VERSION})")
    parser.add_argument("--godot-source", type=Path, default=os.environ.get("GODOT_SOURCE"),
                        help="Godot source directory (also read from GODOT_SOURCE)")
    parser.add_argument("--godot-binaries", type=Path, default=os.environ.get("GODOT_BINARIES"),
                        help="directory of official desktop Godot binaries (also read from GODOT_BINARIES)")
    parser.add_argument("--suite", choices=("smoke", "full"), default="full")
    parser.add_argument("--build-only", action="store_true", help="skip desktop runtime checks")
    parser.add_argument("--linux-editor-test-binary", type=Path,
                        help="build the Linux module editor with tests enabled and copy it to this file")
    parser.add_argument("--windows-editor-test-directory", type=Path,
                        help="build the Windows module editor with tests enabled and copy both executables to this directory")
    parser.add_argument("--windows-module-tests", action="store_true",
                        help="build and run the Windows module editor's Sota doctest suite")
    parser.add_argument("--mode", choices=("both", *MODES), default="both")
    parser.add_argument("--platform", action="append", choices=ARCHITECTURES,
                        help="limit to this platform (repeatable, default is all)")
    parser.add_argument("--arch", action="append",
                        help="limit to this architecture (repeatable)")
    parser.add_argument("--target", action="append", choices=TARGETS,
                        help="limit to this SCons target (repeatable)")
    parser.add_argument("-j", "--jobs", type=int, default=2, help="parallel jobs per build (default: 2)")
    parser.add_argument("--dry-run", action="store_true", help="print the selected SCons commands")
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")

    builds = list(build_matrix(args))
    if not builds:
        parser.error("no build configurations match the filters")
    if args.linux_editor_test_binary and ("linux", "module", "x86_64", "editor") not in builds:
        parser.error("--linux-editor-test-binary requires a Linux module editor build")

    if args.windows_module_tests or args.windows_editor_test_directory:
        if ("windows", "module", "x86_64", "editor") not in builds:
            parser.error("Windows test editor options require a Windows module editor build")
    if args.windows_module_tests and args.build_only:
        parser.error("--windows-module-tests cannot be combined with --build-only")

    scons = shutil.which("scons")
    if not args.dry_run and not scons:
        parser.error("SCons is required on PATH")

    if args.godot_version not in CHECKOUTS:
        parser.error(f"unsupported Godot version {args.godot_version!r}")
    godot, godot_commit = checkout(args.godot_version, args.godot_source)
    if not args.dry_run and any(mode == "module" for _, mode, _, _ in builds):
        try:
            validate_checkout(args.godot_version, godot, godot_commit)
        except ValueError as error:
            parser.error(str(error))
    binaries = args.godot_binaries.expanduser().resolve() if args.godot_binaries else None
    if not args.dry_run and not args.build_only and not binaries and any(
        platform != "android" and mode == "extension" for platform, mode, _, _ in builds
    ):
        parser.error("provide --godot-binaries or GODOT_BINARIES to run desktop extensions")

    failures = []
    for platform, mode, arch, target in builds:
        label = f"{platform}/{mode}/{arch}/{target}"
        print(f"\n[{label}]", flush=True)
        scons_platform = "linuxbsd" if platform == "linux" and mode == "module" else platform
        command = [scons or "scons", f"-j{args.jobs}", f"platform={scons_platform}",
                   f"arch={arch}", f"target={target}"]
        directory = ROOT
        linux_module_editor = (platform, mode, target) == ("linux", "module", "editor")
        test_binary = args.linux_editor_test_binary if linux_module_editor else None
        windows_module_editor = (platform, mode, target) == ("windows", "module", "editor")
        windows_module_tests = args.windows_module_tests and windows_module_editor
        windows_test_directory = args.windows_editor_test_directory if windows_module_editor else None
        with_tests = bool(test_binary or windows_test_directory) or windows_module_tests
        if mode == "module":
            directory = godot
            command += [f"custom_modules={ROOT}", "custom_modules_recursive=no",
                         f"module_{ROOT.name}_enabled=yes", "tests=yes" if with_tests else "tests=no"]
            if platform == "windows":
                # Godot's input.cpp can include math.h before GamepadMotion.hpp
                # defines _USE_MATH_DEFINES, leaving M_PI unavailable on MinGW.
                # Match the header's empty definition to avoid a redefinition warning.
                command += ["d3d12=no", "cppdefines=_USE_MATH_DEFINES="]
            if with_tests:
                command.append(f"extra_suffix={TEST_EDITOR_SUFFIX}")
        else:
            command.append(f"api_version={args.godot_version}")

        run_desktop = platform != "android" and not args.build_only
        binary = None
        if run_desktop or test_binary or windows_test_directory:
            binary = runtime_binary(platform, mode, arch, target, directory,
                                    binaries or Path("<godot-binaries>"), args.godot_version,
                                    f".{TEST_EDITOR_SUFFIX}" if with_tests else "")
        windows_editor = None
        if windows_module_editor and binary:
            windows_editor = binary.with_name(binary.name.removesuffix(".console.exe") + ".exe")
        print(f"{directory}  {shlex.join(command)}", flush=True)
        if args.dry_run:
            if windows_editor:
                print(f"Relink Windows module editor: {windows_editor}", flush=True)
            if run_desktop:
                print(f"Run headless: {binary}", flush=True)
            if windows_module_tests:
                print(f"Run Sota module tests: {binary}", flush=True)
            if test_binary:
                print(f"Copy {binary} to {test_binary}", flush=True)
            if windows_test_directory:
                print(f"Copy {windows_editor} and {binary} to {windows_test_directory}", flush=True)
            continue
        if mode == "module" and ROOT.name != "Sota":
            error = "the module checkout directory must be named Sota for Godot's registration hooks"
        elif mode == "extension" and not (ROOT / "godot-cpp/SConstruct").is_file():
            error = "initialize godot-cpp with git submodule update --init"
        else:
            try:
                if linux_module_editor and not test_binary:
                    repair_linux_editor_archives(directory, arch)
                if windows_editor and windows_editor.exists():
                    # SCons can update the custom module archive without relinking
                    # the Windows editor that the smoke test launches.
                    print(f"Relinking Windows module editor: {windows_editor}", flush=True)
                    windows_editor.unlink()
                subprocess.run(command, cwd=directory, check=True)
                if run_desktop:
                    run_godot(platform, mode, arch, target, binary)
                if windows_module_tests:
                    run_windows_unit_tests(binary)
                if test_binary:
                    test_binary.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy2(binary, test_binary)
                if windows_test_directory:
                    windows_test_directory.mkdir(parents=True, exist_ok=True)
                    shutil.copy2(windows_editor, windows_test_directory / "godot.exe")
                    shutil.copy2(binary, windows_test_directory / "godot.console.exe")
                continue
            except (OSError, RuntimeError, subprocess.SubprocessError) as exc:
                error = str(exc)
        print(error, flush=True)
        failures.append(label)

    if args.dry_run:
        print(f"\n{len(builds)} configurations selected.")
    else:
        print(f"\n{len(builds) - len(failures)} passed, {len(failures)} failed.")
        for label in failures:
            print(f"  {label}")
    return int(bool(failures))


if __name__ == "__main__":
    sys.exit(main())
