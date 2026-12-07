# Waypoint

A day planner for Windows and Android that works without a server.

## Layout

| Folder | What is in it |
|---|---|
| `spec/` | The rule book (`SPEC.md`), the TLA+ models it is checked with, the harness plan (`HARNESS.md`) and the technology choices (`STACK.md`) |
| `core/` | The core library in C: every rule of the rule book. Empty so far |
| `harness/` | The checks that hold the core to the rule book |
| `assets/` | The app icon |

## Harness

Needs Python 3.12 or later with `pytest`; the model export also needs Java
and `tla2tools.jar`.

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

## Build

```bash
cmake -S . -B build -DWAYPOINT_SANITIZE=ON
```

```bash
cmake --build build
```
