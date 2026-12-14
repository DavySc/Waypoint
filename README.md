# Waypoint

A day planner for Windows and Android that works without a server.

## Your data stays yours

Waypoint has no account, no server and no telemetry. Your plans are plain
log files in a folder you choose, one per device; to use them on two
devices you sync that folder with a tool of your own, such as Syncthing
(`docs/SYNC.md`). The only thing the apps send over the network is a
check for a newer version of Waypoint on GitHub, which carries nothing
about you. Settings has **Export…**, which writes all your tasks and steps
to a CSV file for any spreadsheet. The details, and the check that holds
the code to them, are in `docs/PRIVACY.md`.

## Layout

| Folder | What is in it |
|---|---|
| `design/` | The design canvas: every screen and flow as images, with their source |
| `spec/` | The rule book (`SPEC.md`), the TLA+ models it is checked with, the harness plan (`HARNESS.md`) and the technology choices (`STACK.md`) |
| `core/` | The core library in C: every rule of the rule book. Only the draft API header so far |
| `docs/` | The C style guide |
| `harness/` | The checks that hold the core to the rule book |
| `assets/` | The app icon |

## Harness

Needs Python 3.13 or later (its Unicode 15.1, see
`harness/reference/usually.py`) with `pytest` and `hypothesis` (the
versions CI pins are in `.github/workflows/harness.yml`); the model export
also needs Java and `tla2tools.jar`.

```bash
python -m pytest -q harness/tests
```

```bash
python harness/coverage/rule_coverage.py
```

```bash
TLA_JAR=/path/to/tla2tools.jar python harness/tlc/export.py spec WaypointUndo WaypointUndo.cfg undo.json
```

- `harness/coverage/` lists every rule and guarantee of `spec/SPEC.md` that
  no check run against an implementation names (layers 2-4 and the golden
  lines; tests of the reference alone do not count). A check names its
  rules in a comment line: `# covers: 1.3, S1`. With `--strict`, as in CI,
  a gap fails.
- `harness/tlc/` runs the model checker on one model and writes every state
  and step it found as JSON, for replay against the core.
- `harness/fakes/` holds fake versions of the clock, folder, random source
  and app-private storage that the core is given in tests.
- `harness/reference/` is the second, slow and plain implementation of the
  rule book in Python (HARNESS.md layer 3). So far: the line format, the
  merge, items, storage, the actions on tasks and steps, "does the day
  fit", undo, the timer, "usually", fields, views and controls, and
  `screen()`, the whole visible state as plain data.
- `harness/replay/` replays every step of an exported model against an
  implementation (HARNESS.md layer 2). The Move, Store and Undo adapters and
  the timer driver run against the reference today. Against the core they
  need the test entry points of `core/include/waypoint_test.h` (clone, the
  cache's entries, effective values, offers and the day line for any day,
  the last step of a read pass alone) and a small adapter from those to
  the methods they call; `test_compare_core.py` lists which entry point
  each call uses. Each model step is replayed once, from one state that
  reached the model state before it (a spanning tree of the state graph),
  not along every path: a core whose hidden state depends on the path to
  a model state is not tried on every path.
  Set `TLA_JAR` to run them; without it they are skipped (in CI they fail).
  The largest replays and the timer driver at the sizes of the
  `WaypointTimer` configs take minutes and run only in CI or with
  `WAYPOINT_SLOW=1`.
- `harness/sim/` is the seeded simulator (HARNESS.md layer 4): two or three
  installs on the fakes, random steps and faults from one seed, the
  guarantees asserted after every step.  It drives an adapter
  (`harness/sim/adapter.py`); today the one for the reference.
  `python -m harness.sim --kind equal --seed 3` makes one run again;
  `--shrink` makes a failing one smaller.
- `harness/compare/` is the random comparison (HARNESS.md layer 3): random
  sequences of events, clock advances, second installs and faults run on
  the reference and on an implementation under test, and after every
  operation what each shows and every byte in every folder must be equal.
  `adapter.py` says what an implementation under test has to offer;
  `core_adapter.py` is that for the C core (it needs a built core, which
  does not exist yet). Until then the comparison is tried on planted bugs:
  every one in `harness/tests` must be found within the first 1000 sequences, or be
  listed in `plants.py` with the reason. A failure prints its sequence as
  a file for `harness/tests/regressions/`.

  ```bash
  python -m harness.compare.measure --reach            # what the sequences reach
  python -m harness.compare.measure --plants --hints   # which plants they find; rewrites hints.json
  ```

  Run the second after any change to the generator or to the plants:
  `hints.json` says in which sequence each plant is found, and the tests
  only use it to look there first.
- `core/include/waypoint.h` is the draft of the core's API.
- `harness/fakes/c/` is the C version of `harness/fakes/interfaces.py`
  (docs/PLAN.md H11): the four host interfaces with the same faults, for
  the C checks.  `harness/ctests/scenario.h` replays the storage scenarios
  of `harness/vectors/storage_scenarios.py` (written to `storage.tsv` by
  `gen.py` from `reference/storage.py`) on those fakes through a driver
  each check file brings, and checks what the reference held after every
  operation.

- `harness/fuzz/` holds the libFuzzer targets of the line parser (1.3)
  and value validation (1.6) and their committed corpus;
  `harness/mutation/` the Mull settings and the reviewed equivalent
  mutants (layer 5); `harness/coverage/uncovered.tsv` and `skips.tsv` the
  reviewed lists of the coverage gate. `tools/evidence/` builds the gate
  report and the check-drift list (docs/PLAN.md, "Quality evidence";
  docs/CI.md).

  ```bash
  cmake -S . -B build/fuzz -DCMAKE_C_COMPILER=clang -DWAYPOINT_SANITIZE=ON -DWAYPOINT_FUZZ=ON
  cmake --build build/fuzz && build/fuzz/harness/fuzz/fuzz_line -max_total_time=60 harness/fuzz/corpus/line
  harness/coverage/local.sh   # coverage of core/src (clang 18+); build/cov/uncovered.tsv lists what the gate misses
  python3 tools/evidence/check_drift.py --base origin/main
  ```

Not built yet, because each needs the core: the layer 1 build check that
the core calls no file, clock, random or platform API but through its
host; fuzzing of the read pass; the golden files of layer 6 run on Windows and
Android builds; sanitizer runs of layers 2 to 4 against the core; a C
Host and Install for the simulator (layer 4). The golden lines of 1.3 do
already run through the entry point a core will have
(`harness/tests/test_golden_lines.py`).

## Build

```bash
cmake -S . -B build -DWAYPOINT_SANITIZE=ON
```

```bash
cmake --build build
```

## Before you push, and how a PR merges

`tools/ci-local` runs the checks a PR's CI runs (`--setup` once, `--only`
to rerun a step, `--full` for the train lane). When the PR's `all-green`
passes, label it `train`: the merge train (`.github/workflows/train.yml`)
runs the full suite once on all queued PRs together and moves main to
that commit. Details: docs/CI.md.
