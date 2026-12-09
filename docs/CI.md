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
| `selftest` (fast, slow 0/6 to 5/6) | a PR that touches `harness/` (other than `ctests/`, `vectors/`, `build_checks/`, `fakes/c/`), `spec/`, `core/include/` or the workflow, and a push to main that does; every night | `pytest harness/tests`, split over seven runners, each with pytest-xdist |
| `android` | every run | the core and every C check built with NDK r27c for x86_64 and run on an API 34 emulator (`harness/build_checks/android_ctest.py`) |
| `core-python` (checks, replay 0/6 to 5/6) | every run | the core as a shared library; the Python checks listed in `harness/build_checks/core_pytests.txt` against it (`WAYPOINT_CORE_LIB`). The `test_replay.py` ids run split over six runners (`WAYPOINT_REPLAY_SPLIT=i/6`): each takes every step that first reaches a state plus a sixth of the rest, so together they take every step; the others run in part `checks` |
| `all-green` | always | fails unless every job passed or the self-test was skipped by that rule |

Merge on `all-green`.

Nothing is checked less than before: each test still runs before a
change to its inputs reaches main, and every night, and the slow tests now take one test per plant
(`test_compare.py`) so they spread over cores; what each asserts is the
same.  `WAYPOINT_SHARD=i/n` (in `harness/tests/conftest.py`) picks every
n-th test, so the shards together run each test once.

**When the comparison runs against the C core** (once CI sets
`WAYPOINT_CORE_LIB`), those tests depend on `core/src` too: give them
their own job that runs on every PR, or add `core/` to the rule in the
`changes` job.  Until then, a change to `core/src` cannot change the
self-test's result.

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
