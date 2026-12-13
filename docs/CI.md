# CI: what runs, and why it is fast

Measured 2026-12-08 on PR 4: the C core (gcc and clang with sanitizers,
its checks, the symbol check), the format check, rule coverage and both
Windows builds take a few minutes together.  Nearly all of the old 80
minutes to 2.5 hours was the Python self-test of the harness, and most of
that was two tests that ran every planted bug against the corpus one
after another on one core.

The self-test checks the harness (the reference, the simulator, the
replays, the comparison).  It does not load the C core: nothing sets
`WAYPOINT_CORE_LIB` in CI.  So `.github/workflows/harness.yml` runs:

| job | when | what |
|---|---|---|
| `core` (gcc, clang) | every run | rule coverage, format, build with sanitizers, ctest, symbol check |
| `windows-wine`, `windows-msvc` | every run | MinGW under Wine, MSVC natively |
| `selftest` (fast, slow 0/8 to 7/8) | a PR that touches `harness/` (other than `ctests/`, `vectors/`, `build_checks/`, `fakes/c/`), `spec/`, `core/include/` or `harness.yml`, and a push to main that does; every night | `pytest harness/tests`, split over nine runners, each with pytest-xdist |
| `android` | every run | the core and every C check built with NDK r27c for x86_64 and run on an API 34 emulator (`harness/build_checks/android_ctest.py`) |
| `core-python` (checks, replay 0/6 to 5/6) | every run | the core as a shared library; the Python checks listed in `harness/build_checks/core_pytests.txt` against it (`WAYPOINT_CORE_LIB`). The `test_replay.py` ids run split over six runners (`WAYPOINT_REPLAY_SPLIT=i/6`): the model's states are dealt out as whole subtrees of a breadth-first spanning tree, balanced by step count, and each part takes the steps out of its own states, so together they take every step once and each about a sixth; the others run in part `checks` |
| `coverage` | every run | `harness/coverage/local.sh`: the core with clang coverage under the C checks and the golden, comparison and simulator checks; fails if an outcome of `core/src` that no check reaches has no entry in `harness/coverage/uncovered.tsv`, or an entry matches nothing (docs/PLAN.md H19); about four minutes, beside `core` |
| `check-drift` | every run | `tools/evidence/check_drift.py`: fails a PR that removes or weakens a check unless its description has `CHECK-CHANGE: <why>` (docs/PLAN.md H20); about two minutes, beside `core` |
| `all-green` | always | fails unless every job passed or the self-test was skipped by that rule |

Merge on `all-green`.

Nothing is checked less than before: each test still runs before a
change to its inputs reaches main, and every night, and the slow tests now take one test per plant
(`test_compare.py`) so they spread over cores; what each asserts is the
same.  `WAYPOINT_SHARD=i/n` (in `harness/tests/conftest.py`) deals the
chosen tests out to n parts by their CI times in
`harness/tests/durations.json`, longest first to the lightest part, so
the parts together run each test once and finish together.  A test not
in that file counts as one second: when a new test takes minutes, or the
`--durations` lines of a `selftest` job show the parts drifting apart,
add or refresh its line.

The checks against the C core are `core-python`, which runs on every PR;
the self-test (the harness against its own reference) still cannot change
with `core/src`.

Locally, a builder never waits for CI: `tools/wo-check` runs the C
checks of one work order in seconds.  `python -m pytest -n auto
harness/tests` runs the fast self-test in about two minutes on four cores.

## Timeouts, and waiting on CI without stalling

Every job has `timeout-minutes` (about twice its usual time): a hung job
otherwise holds its run, and the PR that merges on `all-green`, for six
hours (a MinGW job did, 2026-12-08).

Measured 2026-12-09: PR 16 was green at 02:16 UTC and merged at 07:27.
The thread that owned it had pushed and ended its turn waiting for the
PR's CI event, but a helper thread had also subscribed to the PR, and a
PR's events go to one session only; the helper saw green and stopped.
So, for every thread:

- Only the thread that owns and merges a PR subscribes to its activity.
  A helper checks CI with `gh api` and a scheduled check-in, and messages
  the owner with the result.
- A thread that ends its turn while waiting on CI also schedules a
  check-in for the expected CI time plus ten minutes, subscribed or not.

## The gate report (workflow `evidence`)

`.github/workflows/evidence.yml` (docs/PLAN.md "Quality evidence") runs
after the `harness` workflow has finished on `main`, never on a PR, so it
takes no runner a PR waits for: after every merge the C checks' coverage
(clang 18, line, branch and MC/DC), two minutes of fuzzing per target and
the report; nightly also the Python layers' coverage; on Saturday's
scheduled run, or by hand (Run workflow, `full`), also the replays' coverage,
20 minutes of fuzzing and Mull, one Mull shard and at most two other
runners at a time. This account runs only a few jobs at once and GitHub
starts scheduled runs here up to 16 hours late: do not start a full run by
hand while PRs wait for CI (on 2026-12-12 one queued every PR for hours). Its artifact `evidence-<commit>` holds
`evidence/<commit>/report.html` and `report.json` and the raw outputs they
were built from.

The jobs of `harness.yml` keep their JUnit results as artifacts
(`results-*`, and `drift` from `check-drift`) for that report; those
uploads are the only change to them.

A PR whose `check-drift` fails: read the job summary. If each listed
change is right (a plant the generator now finds, a renamed test, a
reviewed list entry), add a line `CHECK-CHANGE: <why>` to the PR
description and re-run the failed jobs. Never weaken a check to get green
(STYLE.md TEST-13).
