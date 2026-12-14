# CI: what runs, and why it is fast

## The workflow for every thread (2026-12-13)

CI is the confirmation, not the debugging loop.  On 2026-12-12/13 about twenty runs from parallel
threads queued for up to 7 hours: every push of every PR ran ~25 jobs, and the slow self-test
(8 shards, ~40-60 min each) and the replays on the core (6 shards, ~15 min each) were about 70% of
all runner minutes.  The repository is public and owned by a user account: Actions minutes are
free, the plan allows 20 jobs at once, and GitHub's merge queue is not offered (it needs an
organization).  So:

1. **Test locally before every push**: `tools/ci-local` runs the PR lane on your machine (setup
   once: `tools/ci-local --setup`).  It prints one line per step and the logs' paths, and exits 0
   only when everything ran and passed.  `--only core,drift` reruns what failed; `--full` adds
   the train lane (hours: only to reproduce a train failure); `--pr-body FILE` gives check-drift
   your PR description (it otherwise reads the open PR of the branch).  MSVC and the Android app
   (Gradle, emulator) run in CI only, and so does Wine where it cannot start (it reports CI ONLY).
   Measured in a 4-core cloud container on 2026-12-13: `core` 29 min for both compilers
   (`actions_test` under ASan is 13 min of each), `coverage` 5.5 min, `check-drift` 2 min,
   `core-python` 1 min; the whole run about 40 min.  While iterating, `--cc gcc` and `--only`
   what you touched; run it all once before the push that asks for the train.
2. **Push and open the PR.**  Its CI is the PR lane (below): minutes, not hours.
3. **When `all-green` is green, add the label `train`** (`gh api repos/DavySc/Waypoint/issues/<n>/labels
   -f "labels[]=train"`).  That is the merge: do not merge PRs by hand any more.  (If auto mode
   refuses the label, post the merge card as before, worded "Put PR n on the train".)
4. **The train** (`.github/workflows/train.yml`, `tools/train.py`) takes every ready PR with that
   label (up to 8, oldest first), merges them onto main as branch `train`, runs the whole harness
   workflow once on that merge, and when it passes fast-forwards main to exactly that commit.  The
   PRs then show as merged, each with a comment, and the Windows and Android pre-releases are built
   from main as before.  Subscribe to your PR as before: its merge is your "done".
5. **If the train fails**: a train of several PRs splits; each rides a train alone (label
   `train-solo`, set by the train, nothing to do).  A PR that fails alone, or does not merge
   cleanly, gets `train-failed` and a comment naming the failed jobs.  Fix it (`tools/ci-local
   --full --only <step>` reproduces the train lane), push, wait for green, remove `train-failed`
   and add `train` again.

Nothing reaches main without every check: the train lane runs on the exact commit main becomes.
A merge outside the train still works (a push to main runs both lanes, as before), but it makes
the running train miss its fast-forward and start over.

## The two lanes

| lane | where | jobs |
|---|---|---|
| PR lane | every push of a PR (and by hand with `light`) | `changes`, `core` (gcc, clang), `windows-wine`, `windows-msvc`, `android`, `coverage`, `check-drift`, `core-python` (checks), `selftest` (fast, when its inputs changed), `all-green`; and `windows-shell`, `android-shell` when their paths changed |
| train lane | the train; a push to main from outside a train; weekly (Sunday); by hand | the PR lane plus `selftest` slow 0/8 to 7/8 (when its inputs changed) and `core-python` replay 0/6 to 5/6 |

The job `changes` decides the lane and hands the matrices to `selftest` and `core-python`.  The
gate report (evidence.yml) reads a landed commit's train-lane results from the train's run: the
train marks the commit with a status `train` that links it.

## Where a PR's minutes go, and what was cut (2026-12-14)

Measured 2026-12-13 over every job since 15:00 UTC: for hours GitHub ran **one or two of this
account's jobs at a time** while 25-30 waited (no other repository of the account ran anything), so
a PR waited 3-4 hours for jobs that take 10-15 minutes.  Under that limit every runner minute is
waiting time for someone, so the cuts are of minutes, never of checks:

- **The C checks**: `ctest` in `core`, `windows-wine`, `windows-msvc` and `coverage` was one long
  pole: the vectors (`harness/vectors/gen.py`, 130 s, everything waits for it) and then
  `actions_test` alone (735 s under the sanitizers).  `gen.py` now runs its generators on every
  core and works out the items generator's per-field candidate lists once instead of per row
  (77 s to 11 s in a 4-core container; the files are byte for byte the same, but `logname.tsv`,
  which differs from run to run already).  `actions_test` runs in five ctest entries
  (`actions` the direct cases, `actions-1of5` .. `actions-4of5` the rows; vec.h `vec_parts`), side by side under `ctest -j`;
  every row still runs, under every compiler.  `windows-wine` now runs `ctest -j 4` too (14 to 10
  min).  `windows-msvc` stays one check at a time: there, with `-j 4`, the SQLite-heavy checks ran
  ten times slower each (api_ui 111 s alone, 1,515 s beside the others) and the job timed out.
- **After a train lands** it no longer dispatches the PR lane again on main (11 jobs, about 70
  runner minutes, on the exact commit the train just checked): it dispatches `evidence.yml` for
  that commit, which reads the train's run (results and drift list).
- **The scheduled full run** of `harness.yml` is weekly (Sunday 02:17 UTC), not nightly: every
  commit on main has already run both lanes and the Hypothesis tests are derandomized, so the
  nightly run repeated ~400 runner minutes on a commit that had passed them.
- **`evidence.yml`** starts its six replay-coverage runners only in a full run (they used to start
  after every landing only to print "not this time").

## Before the trains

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
| `selftest` (fast, slow 0/8 to 7/8) | a PR that touches `harness/` (other than `ctests/`, `vectors/`, `build_checks/`, `fakes/c/`), `spec/`, `core/include/` or `harness.yml`, and a push to main that does; every Sunday | `pytest harness/tests`, split over nine runners, each with pytest-xdist |
| `android` | every run | the core and every C check built with NDK r27c for x86_64 and run on an API 34 emulator (`harness/build_checks/android_ctest.py`) |
| `core-python` (checks, replay 0/6 to 5/6) | every run | the core as a shared library; the Python checks listed in `harness/build_checks/core_pytests.txt` against it (`WAYPOINT_CORE_LIB`). The `test_replay.py` ids run split over six runners (`WAYPOINT_REPLAY_SPLIT=i/6`): the model's states are dealt out as whole subtrees of a breadth-first spanning tree, balanced by step count, and each part takes the steps out of its own states, so together they take every step once and each about a sixth; the others run in part `checks` |
| `coverage` | every run | `harness/coverage/local.sh`: the core with clang coverage under the C checks and the golden, comparison and simulator checks; fails if an outcome of `core/src` that no check reaches has no entry in `harness/coverage/uncovered.tsv`, or an entry matches nothing (docs/PLAN.md H19); about four minutes, beside `core` |
| `check-drift` | every run | `tools/evidence/check_drift.py`: fails a PR that removes or weakens a check unless its description has `CHECK-CHANGE: <why>` (docs/PLAN.md H20); about two minutes, beside `core` |
| `all-green` | always | fails unless every job passed or the self-test was skipped by that rule |

Merge on `all-green` (since 2026-12-13: label `train` on `all-green`; see the top).

Nothing is checked less than before: each test still runs before a
change to its inputs reaches main, and every Sunday, and the slow tests now take one test per plant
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
