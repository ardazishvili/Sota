Building from source
====================

## Choose a build configuration

Use `--mode` to select how Sota is integrated. `extension` builds the Sota
shared library for a standard Godot installation. `module` builds a custom
Godot editor or export template with Sota compiled in. Use `--target` to
select the editor, debug export, or release export configuration.

| Mode | Target | When to use it | Example |
| --- | --- | --- | --- |
| `extension` | `editor` | Develop and test Sota's editor-specific features in a standard Godot editor. | Generate tiles in the editor, save the scene, then reopen it to verify the generated nodes were saved. |
| `extension` | `template_debug` | Develop the add-on and test it in debug exports. | Run a debug export and use Godot's debugger to investigate a tile-generation error. |
| `extension` | `template_release` | Distribute a release export that uses the Sota add-on. | Export a Linux release build and verify that it loads the bundled Sota shared library on another machine. |
| `module` | `editor` | Open and edit projects in a custom Godot editor with Sota built in. | Open the demo project and edit a honeycomb scene using the built-in Sota classes. |
| `module` | `template_debug` | Debug an exported game that uses Sota as a built-in module. | Set the resulting binary as the custom debug export template and attach the debugger to investigate an export-only error. |
| `module` | `template_release` | Distribute an exported game with Sota built into its runtime. | Set the resulting binary as the custom release export template and build the game for distribution. |

The `extension/editor` and `extension/template_debug` builds write to the same
debug library path for a given platform and architecture. Build the variant you
want to use last. When the test script runs both, `template_debug` runs second
and replaces the editor variant, which contains Sota's editor-specific code.
The module configurations have separate outputs.

## Reload the GDExtension in the editor

On Linux, build the editor variant and open the `project` directory in the
stock Godot 4.7 editor.

```sh
scons platform=linux target=editor arch=x86_64 use_hot_reload=yes -j4
```

GDExtension builds enable `use_hot_reload` by default, including the
`template_debug` target used by smoke CI. Pass `use_hot_reload=no` to opt out.
The extension descriptor allows Godot to reload the library. Keep the editor
open while you rebuild with the same command. After the build finishes, switch
back to the editor window. Godot checks the library for changes when the editor
regains focus.

Existing scene nodes and resources stay in the scene. To see a change to terrain
generation, trigger a rebuild of the grid, for example by changing its width
in the Inspector and restoring it. Restart the editor if Godot requests it or
if a change to registered classes or their properties leaves the open scene
using stale state. After building `template_debug` for the same platform, rebuild
the editor variant if you need Sota's editor-specific code.

## Test the module and GDExtension builds

The full suite selects six configurations per platform, combining both modes
with all three SCons targets. The smoke suite selects `extension/template_debug`
and `module/editor` on each platform.

| Platform | Architecture | Smoke | Full | Validation |
| --- | --- | --- | --- | --- |
| Linux | x86_64 | 2 | 6 | Build and run headless |
| Windows | x86_64 | 2 | 6 | Build and run headless |
| Android | arm64 | 2 | 6 | Build native shared libraries |
| **Total** | | **6** | **18** | |

Each desktop case opens a temporary Godot project, instantiates Sota's
`RectHexGrid`, `RectHoneycomb`, and `HexagonalHoneycomb` through `ClassDB`,
and checks that the 2-by-3 honeycomb fixture produces six cells.
The extension cases use the matching stock
Godot editor or export template and load the library produced by that case.
The module cases use the custom Godot binary produced by that case. Android
uses the NDK to compile the native libraries and requires no emulator or device.

Install Python 3.9 or newer, SCons 4 or newer, and the toolchains listed below.
Sota's builds also require PyYAML 6 to generate the terrain catalog from
`terrain/*.yaml`. On Debian/Ubuntu, install `python3-yaml`. When using a
Python environment managed by pip, install the DSL dependency into the same
environment as SCons.

```sh
python3 -m pip install -r terrain/requirements.txt
```

Standalone, extension and module builds automatically generate
`.cache/terrain/generated/terrain_catalog.generated.h` from the YAML catalogs
and generator scripts. This file is ignored by Git.
Initialize the pinned bindings with `git submodule update --init`. Module cases
require a Godot source checkout and the Sota checkout directory must be named
`Sota` for Godot's module registration.

The build script defaults to the Godot 4.7 source checkout. Select a
different pin with `--godot-version` or `SOTA_GODOT_VERSION`. For a
checkout in a custom location, pass `--godot-source` or `GODOT_SOURCE`.
The script checks the selected source commit before running module builds.

| Godot source version | Checkout | Pinned commit |
| --- | --- | --- |
| 4.4 | `~/repos/godot` | `4c311cbee68c0b66ff8ebb8b0defdd9979dd2a41` |
| 4.5 | `~/repos/godot-4.5` | `876b290332ec6f2e6d173d08162a02aa7e6ca46d` |
| 4.6 | `~/repos/godot-4.6` | `89cea143987d564363e15d207438530651d943ac` |
| 4.7 (default) | `~/repos/godot-4.7` | `5b4e0cb0fd279832bbdd69fed5354d4e5ad26f88` |

For example, this selects the Godot 4.7 source checkout for a local Linux
module build:

```bash
python3 scripts/test-builds.py --godot-version 4.7 --mode module --platform linux --target editor
```

For desktop extension tests, pass `--godot-binaries` or `GODOT_BINARIES` with the
directory containing extracted desktop binaries for the selected Godot version. Put the
platform's editor and the contents of the export archive's `templates/`
directory alongside each other and keep their original filenames. For smoke
tests, only the desktop debug export templates are needed. On Linux, make
the Linux editor and templates executable. [Godot 4.7 downloads](https://github.com/godotengine/godot-builds/releases/tag/4.7-stable)

| Platform | Toolchain |
| --- | --- |
| Linux | GCC or Clang with C++20 support and the [Godot Linux build dependencies](https://docs.godotengine.org/en/4.7/contributing/development/compiling/compiling_for_linuxbsd.html). |
| Windows | For Linux cross-builds, use the MinGW-w64 POSIX toolchain and run the headless checks under Wine, for example with `xvfb-run -a`. On Windows, use Visual Studio with Desktop development with C++. [Godot Windows build guide](https://docs.godotengine.org/en/4.7/contributing/development/compiling/compiling_for_windows.html) |
| Android | Set `ANDROID_HOME` to the SDK directory and install NDK r28b with `sdkmanager 'ndk;28.1.13356709'`. [Godot Android build guide](https://docs.godotengine.org/en/4.7/contributing/development/compiling/compiling_for_android.html) |

```bash
python3 scripts/test-builds.py --suite smoke --dry-run
python3 scripts/test-builds.py --suite full --dry-run
python3 scripts/test-builds.py --suite smoke --godot-source ~/repos/godot-4.7 --godot-binaries ~/godot-4.7 -j4
python3 scripts/test-builds.py --platform linux --godot-source ~/repos/godot-4.7 --godot-binaries ~/godot-4.7 -j4
python3 scripts/test-builds.py --platform android --mode extension --target template_release
```

The script defaults to the full suite. Use `--platform`, `--arch`, `--mode`,
and `--target` to narrow the selection, or `--build-only` to skip desktop
execution locally. The script continues through the selected cases and
returns a nonzero status if any build or runtime check fails.

Windows module builds pass `d3d12=no` to Godot's SCons build so the headless
checks can run without the Direct3D 12 SDK dependencies. They also pass
`cppdefines=_USE_MATH_DEFINES=` so MinGW exposes `M_PI` when Godot first
includes `<math.h>`.

### Windows module unit tests

Use the pinned Godot source version configured for PR checks (4.7 by default).
On Windows, run the following from a Visual Studio Developer PowerShell with
Python and SCons on PATH:

```powershell
python scripts/test-builds.py --godot-source C:/repos/godot --platform windows --mode module --target editor --windows-module-tests
```

On Linux, the equivalent cross-build uses MinGW-w64 POSIX and runs the
Windows editor under Wine with Xvfb:

```bash
xvfb-run -a python3 scripts/test-builds.py --godot-source ~/repos/godot-4.7 --platform windows --mode module --target editor --windows-module-tests
```

The option builds the x86-64 module editor with `tests=yes` and
`extra_suffix=sota_tests`, then runs the headless `[Sota]` doctest filter.
The command fails if the editor returns an error or doctest reports zero
matching tests.

### Pull request checks

**Linux smoke build test** and **Windows and Android smoke build test**
are queued for every PR. The required **smoke build test** check reports
their combined result. **full build test** is queued when a maintainer
adds the `full-build` PR label and on updates while the label is present.

For PRs from branches in this repository, **standalone unit tests** runs
`scons test`. Linux smoke builds its module editor with `tests=yes`, runs
the headless smoke check, and uploads the editor. **godot-related unit
tests** starts after Linux smoke succeeds and runs the Sota test suite
with that editor. The Windows and Android smoke job cross-compiles and uploads
a test-enabled Windows module editor. **godot-related unit tests (Windows)**
starts after that smoke job succeeds, downloads the editor, and runs the same
suite under Wine and Xvfb. The builds use up to five parallel SCons jobs each.

Build and unit-test jobs wait for approval from the required reviewer on the
`sota-pr-checks` environment. Open the workflow run, select
**Review deployments**, then approve `sota-pr-checks` to start the waiting
jobs for that run. All jobs use the self-hosted Linux x86_64 runner
with the `sota-linux` label. Approved jobs queue while that runner is offline.

Run the setup script on Ubuntu x86-64 as the account that will run the
GitHub Actions service. Use Ubuntu 24.04 or newer with the Universe
repository enabled. The script uses sudo for system packages and prompts
for Android SDK licenses when the NDK needs to be installed.

```bash
./prepare_self_hosted_runner.sh
```

The script installs the Linux build tools, MinGW-w64 POSIX, Wine, Xvfb
and xauth, Android NDK `28.1.13356709`, and the GitHub Actions runner
application. It defaults to provisioning the pinned Godot 4.7 source
checkout at `~/repos/godot-4.7`. To provision another pin, run
`./prepare_self_hosted_runner.sh --godot-version 4.4` or select `4.5` or `4.6`.
An existing checkout must already point to the pinned commit. To use that
version in CI, set the GitHub repository variable `SOTA_GODOT_VERSION`.
Leave it unset for Godot 4.7. This setting selects the module source and
the desktop binaries used by GDExtension runtime checks.
Smoke builds reuse the editor outputs in the selected checkout and cache
GDExtension build outputs, including godot-cpp, in `~/.cache/sota/scons`.
The test-enabled smoke editor uses a separate SCons suffix in that
checkout. The full job builds Godot in a fresh temporary checkout.
Both build suites reuse the stock desktop binaries for GDExtension runtime
checks from the selected version’s cache, such as
`~/Downloads/sota-godot-4.7-stable`.
The first smoke or full job downloads and extracts the Linux and Windows
export templates. The first full job also downloads the desktop editors.

For a new runner, get the registration token from **Settings → Actions →
Runners → New self-hosted runner** in the Sota repository. Register and
start the service from the runner account:

```bash
cd ~/actions-runner
./config.sh --url https://github.com/ardazishvili/Sota --labels sota-linux
sudo ./svc.sh install
sudo ./svc.sh start
```

The Android SDK defaults to `~/Android/Sdk`. If you install it elsewhere,
set `ANDROID_HOME` in the runner service environment. The Windows runtime
checks use `xvfb-run -a` to give Wine a temporary X11 display. Linux
runtime checks run headlessly, and Android checks compile native libraries.

In the target branch's GitHub ruleset or branch protection, require
**smoke build test** from GitHub Actions and leave **full build test**
optional. [GitHub branch protection](https://docs.github.com/en/repositories/configuring-branches-and-merges-in-your-repository/managing-protected-branches/about-protected-branches)

## System variables and dependencies

### Documentation
See `doc/requirement.txt` for required modules. They may by installed via `pip install <name>`.

PlantUML syntax is used to generate diagrams. While "Read the docs" has internal support, local generation requires installed java, plantUML .jar file and system variable `PLANTUML_JAR_DIR` which points to directory with .jar file. See [plantuml releases](https://github.com/plantuml/plantuml/releases) for appropriate artefacts. Sample commands to generate docs:
```bash
make html # generate required files
rm -rf api && make clean html # clean and generate
```
