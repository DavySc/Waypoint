# Waypoint

A day planner for Windows and Android that works without a server.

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

Needs Python 3.12 or later with `pytest` and `hypothesis`; the model export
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
  no check names. A check names its rules in a comment line:
  `# covers: 1.3, S1`.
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
  implementation (HARNESS.md layer 2). The Move, Store and Undo adapters run
  against the reference today and will run against the core unchanged.
  Set `TLA_JAR` to run them; without it they are skipped (in CI they fail).
  The two largest replays take minutes and run only in CI or with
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

## Build

```bash
cmake -S . -B build -DWAYPOINT_SANITIZE=ON
```

```bash
cmake --build build
```
