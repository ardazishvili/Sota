# Triage terrain validation findings

Use the same saved input for diagnosis and verification. Keep the original run
directory as the baseline. A seed alone cannot reproduce the exact settings,
authored paths, validation limits and ordered edits after the sampler changes.

## Run a batch and choose a case

From the repository root, use a headless Godot editor with the Sota module.
The runner uses the default checkout from `scripts/godot_checkout.py`. Supply
`--godot /path/to/editor` to select another binary.

```bash
python3 scripts/validate-terrain.py run --grids-only --seed 344 --cases 100 --workers 4
```

Copy the printed output directory into `cases` below. Each run creates a fresh
directory under `.cache/terrain/validation` by default. Progress lines give
the case ID, outcome and last completed pass.

```bash
cases=/path/to/run-directory/cases
less "$cases/report.md"
```

Start with a hard error or a worker failure. For a warning, pick an example
from the **Findings** table. Each group combines a rule, generation pass,
terrain profile and explanation. The case count tells you how many inputs
were affected. The finding count includes repeated occurrences in one input.
Check several examples before assigning a common cause.

The **Cases** table links to the input, result and worker log. Use the
`case-####.json` input for replay. The stable `case_id` identifies the case
across runs, where the runner may assign a different filename. For automated
triage, read `report.json` and follow `groups[].example.input` to the input
and `cases[].result` to the full result.

## Reproduce the finding

Set `input` to the example from your report. The following example uses a
sharp river bend from seed 344.

```bash
input="$cases/case-0058.json"
python3 scripts/validate-terrain.py replay "$input" --grids-only --compare
```

Replay uses the saved settings and writes a new report. When the input has
a sibling `.result.json`, the report compares findings against that result.
Check the original and replayed `revision` fields for the Sota commit, Godot
version and build mode. Record the binary you used when diagnosing a
revision difference.

In the result, `steps[0]` is the initial generation. Each subsequent step
applies one saved edit. Find the rule in `steps[].rules` and compare the
explanation, tile IDs, directed segments, location, measured value and
threshold where present. Read the corresponding `trace` to see which passes
ran, reused earlier data, were skipped, failed or were blocked.

| Outcome | What to inspect |
| --- | --- |
| `completed` | Warnings allow generation to finish. Inspect the reported feature and the rule's documented tolerance. |
| `invalid` | An error stopped generation. Start with the first failing pass and check which later rules were skipped. |
| `failed` | Check the worker log, return code and any script error. Inspect the first failed pass if a trace exists. |
| `crashed` | Check the log and process return code. Replay alone and use a debugger to locate the fault. |
| `timeout` | Compare the last started and completed passes. Retry with a longer `--timeout` in seconds and inspect timings for slow or stalled work. |
| `mismatch` | Read `comparisons` for the first differing field and generation path. Check which edits should invalidate that output. |

Only a `checked` rule with an empty finding list confirms a clean check.
For `unavailable`, inspect `missing` and the requested stage. An `unbound`
rule lacks a handler. A `pending` rule still awaits execution. A worker
failure can leave only the log and last pass markers. Preserve those files.

## Inspect the terrain

In the Godot editor, enable the Sota plugin and open **Validation** in the
bottom panel. Choose **Load grid case** and select the input JSON. Compare
the flagged grid with a completed case of the same layout and similar
settings. A visually suspicious case with zero findings is worth recording.

Select a finding to highlight its tiles and directed segments. **Map** shows
the available tile outlines and river geometry. **3D** displays the native
grid, rivers and water for a completed rendering step. Drag to orbit, scroll
to zoom and use **Fit grid** for context. For an early stop, inspect the map
and the last available pass outputs. The editor regenerates the case with
its installed Sota build, so check the build if the findings differ.

## Trace the earliest affected pass

Use the [rule reference](terrain_validation.md) and `terrain/validation.yaml`
to identify the inputs to the check. Follow each input to its producer in
the [generation order](terrain_generation_order.md). The scheduled pass
identifies when the validator can run. Trace upstream until you find the
first output that violates its contract.

For example, case `344-0058` reported a 129.17° bend at tile 258 against
a 120° limit. The `rendering_and_vegetation` check used the incoming
segment `242 → 258` and outgoing segment `258 → 241`. Inspect the replay's
compressed snapshot to follow those links and the rendered junction.

```bash
replay=/path/to/replay-directory/cases
python3 - "$replay/case-0000.snapshot.json.gz" <<'PY'
import gzip, json, sys

with gzip.open(sys.argv[1]) as stream:
    state = json.load(stream)
print([row for row in state["selected_channels"] if row[0] in (242, 258)])
print([junction for junction in state["river_geometry_diagnostics"][1]
       if 258 in junction[1]])
PY
```

Check `select_grid_channels` in `src/terrain/terrain_hydrology.cpp` against
the basin routing and wet outlets. For this tile-crossing case, follow
`make_river_network` in `src/ridge_impl/river_ribbon.cpp` to the rendered
arms. Compare the incoming travel direction and outgoing direction in
`check_river_angles` in `src/terrain/terrain_validation.cpp`. A sharp turn
can be a valid result of the selected path.

The snapshot records the final attempted step. For an earlier edit, use
the editor or replay a copy with the edit list truncated at that step.
For an incremental mismatch, compare the affected output with a fresh
generation and inspect dependency invalidation in `src/terrain/terrain_executor.cpp`.

## Classify, fix and verify

- **Implementation defect** — the producer violates an invariant or an edit
  leaves stale data. Record the earliest faulty output and its inputs.
- **Validation defect** — the check misinterprets valid data, misses a
  violation or uses an incorrect tolerance. Test both sides of the boundary.
- **Acceptable configuration** — the settings produce a permitted feature.
  Record the visual evidence and rule that supports the decision.
- **Open design question** — the expected behavior needs clarification.
  Record the competing interpretations and the smallest reproducible case.

For an implementation or validation defect, add a focused regression test
that fails before the fix. Use `tests/standalone/terrain_validation_test.cpp`
for constructed snapshots, `tests/standalone/terrain_executor_test.cpp` for
pass scheduling, or `tests/test_sota_terrain_snapshot.h` for native grid
behavior. Use `terrain/test_batch.py` and `terrain/test_verification.py`
for runner and reporting defects. Keep the original input and thresholds
when testing the correction.

After rebuilding the affected code, replay the original input and verify the
related collection.

```bash
python3 scripts/validate-terrain.py replay "$input" --grids-only --compare
python3 scripts/validate-terrain.py verify "$cases" --grids-only --workers 4 --compare
```

Verification matches the step, pass, rule, explanation, tiles and directed
segments within each case. A changed measurement can still be **persistent**.
**Resolved** means a previously reported occurrence disappeared after the
rule ran. **New** means a checked rule gained an occurrence. **Unverified**
means coverage was insufficient to confirm a change. Check the report even
when the command succeeds, since warnings allow completion.

Record the case ID, baseline and replay paths, revisions, rule, location,
measurement, classification, earliest affected pass, regression test and
verification outcome in the defect record. Update its status after reviewing
any new or unverified findings. For a visual defect, include the camera
view and the feature that needs another inspection.

## Check that a hard error stops only one case

Use this controlled check when changing the runner or the validation hooks.
It creates two identical flat grids in a temporary directory. The first
uses an intentionally strict triangle tolerance of 0.2 tile diameters.
The second uses the catalog defaults.

```bash
work=$(mktemp -d)
python3 - "$work" <<'PY'
from pathlib import Path
import sys
from terrain.cases import encode_case, make_case

root = Path(sys.argv[1])
origin = {"sota_revision": "fixture", "godot_version": "fixture", "build_mode": "module"}
for index, limits in enumerate([{"terrain_triangles": 0.2}, {}]):
    case = make_case(f"flat-{index}", {"grid_size": 1, "divisions": 3}, origin,
                     authored_biomes="PPPPPPP", limits=limits)
    (root / f"case-{index:04d}.json").write_text(encode_case(case))
PY
python3 scripts/validate-terrain.py run --input-dir "$work" --output "$work/results" --workers 1
python3 scripts/validate-terrain.py replay "$work/results/case-0000.json"
```

Both commands should return a nonzero exit status because the first case
is `invalid`. In `$work/results/report.md`, check that `flat-0` stopped at
`climate_relief` with `terrain_triangles` errors and `flat-1` completed
rendering. The replay should report the original errors as persistent.
The deliberately strict limit explains these findings.
