# Harness review B: does it catch bugs

**Verdict.** Layer 3 (compare) is strong: it caught 16 of my 22 new plants. The weak spots are line validity (1.3), where nothing that can reach a core exists, and the plumbing to a real core:
- Layers 2 and 4 cannot drive a C core through `waypoint.h` / `waypoint_test.h`.
- `core_adapter.py` has bugs that would make compare report differences a conforming core is allowed to have.
- Rule coverage counts tests of the reference itself as checks.

I worked on a copy at `/tmp/claude-0/s/749414063744/scratchpad/hreview-b/repo/`; nothing in `/home/user/waypoint` was changed. The baseline suite passes there with `TLA_JAR` set: 1292 passed, 18 skipped (all slow), 170 s.

## BLOCKER

**B1. Rule 1.3 (line validity) has no check that can reach a core, and five plausible parser bugs survive every layer.**
- **Where:**
  - The only 1.3 checks are `harness/tests/test_line_format.py` (`# covers: 0.6, 1.3, 1.4`). They call the reference's `parse_line` directly. The docstring says they are "the first golden lines for the core", but no runner feeds them to `wp_test_apply_line`.
  - Compare and sim only ever produce bit flips, junk lines and torn tails (`steps.py` `_damage`, `_litter`, `_sync`).
  - The Store replay uses one shape of torn line.
- **Evidence:** I planted each bug only while the app under test reads logs, and checked that each one changes a verdict versus the reference.

  | Plant | Rule | compare, 1000 sequences | sim, 60 seeds × 7 kinds | Store replay |
  |---|---|---|---|---|
  | `AcceptsUppercaseCrc` | 1.3 (a) | missed | survived | survived |
  | `AcceptsDuplicateNames` | 1.3 (c) | missed | survived | not run |
  | `AcceptsLAtLimit` (`<=` 2^53) | 1.3 (e) | missed | survived | not run |
  | `AcceptsLoneSurrogate` | 1.3 (b2) | missed | survived | not run |
  | `AcceptsBom` | 1.3 (b) | missed | survived | not run |

- **Why it is a blocker:** HARNESS.md layer 6 promises golden files that pin 1.3 byte for byte on both builds, and the memory-safety section promises fuzzing. Neither exists, so a whole class of parser bugs in the core would pass.
- **Fix:**
  - Run the VALID/INVALID tables of `test_line_format` through `wp_test_apply_line`.
  - Add a compare step that delivers those lines (and mutations of them) into a log.
  - Add a parser plant per sub-rule (a)–(g) to `plants.NEW`.

## MAJOR

**M1. Layers 2 and 4 cannot be driven against the core through the declared API.**
- README.md:47 says the Move, Store and Undo adapters "will run against the core unchanged". That is not true.
- What the adapters need that the headers do not offer:
  - `MoveAdapter` (`replay/move.py`) and `UndoAdapter` need `clone()`, `value()`, `free(day)`, `offers(day)`, `undo_offered()`, `newest_lc()`. Neither header has them.
  - The timer driver needs `clone()`, `log`, `after_read_pass(now)`, `own_run()`, `measured_minutes()`.
  - The sim `Host`/`Install` (`sim/adapter.py`) needs:
    - `positions(private)`: the pos/head of 1.7, which the whole S1 bookkeeping in `checks.py` rests on.
    - `entries()` as a full listing. `wp_test_entry` only answers for a named key, so a spurious cache entry would go unseen.
    - `day_line(any day)`, `offers(any day)`, `start_shown`.
    - Direct actions such as `set_length(task, n)`, which the C API only offers through fields and navigation.
- **The "app dies" faults cannot cross ctypes.** `Died`, raised in a callback, is swallowed by ctypes. A test of a `CFUNCTYPE(c_bool)` callback that raises `Died` returned **True**, so a "die during append" would look like a successful append to a C core.
- **Fix:** add test entry points (positions, entry iteration, L/C, clone or replay-from-log), and run the sim's die faults in a child process (fork, or exit in the callback).

**M2. `core_adapter.py` would report differences that a conforming core is allowed to have.**
1. **Stale caches between sequences.** `Core._cache_paths` is keyed by `id(private)` (core_adapter.py:577–592). Python reuses ids: over 30 sequences I saw 9 of 60 new `FakePrivateStorage` objects reuse an earlier id. Every world uses the same `FakeRandom` seeds, so the install id is the same too. The core would open a previous sequence's SQLite cache, built for the same install id, and show its tasks. Fix: key the cache path by the World/device object, or a fresh temp directory per start of a world.
2. **Ids are compared byte for byte, but the rule book fixes neither how ids are made nor when random bytes are drawn.** It says only "16 hex digits from 8 random bytes" (0.3) and "generated randomly" (1.2). Two variants that keep to the rule book are flagged (`/tmp/claude-0/s/749414063744/scratchpad/hreview-b/conforming.py`):
   - `IdBytesReversed` (bytes rendered in the other order): flagged at sequence 0.
   - `SegmentIdDrawnAlways` (draws a segment id even for an end that writes no segment): flagged at sequence 16.

   Fix: rename ids by order of first appearance before comparing, or pin the draws in the header or the rule book.
3. **A create can use up a planted fault.** The adapter's `append` with `len` 0 calls the fake's `append(b"")` (line 256 and after). The fake counts that against `fail_append` / `tear_append`. The header says `len` 0 "only creates", so a core that creates its log that way would hit the fault at the wrong call. Fix: skip the fake append when `length == 0`.
4. **Errors inside callbacks are hidden.** `folder_call` catches only `FolderError` (line 209). Any other exception, such as the `KeyError` the fake's `flush` raises for a file that is not there (`interfaces.py:240`), comes back to C as an arbitrary bool.
5. **Deleting the cache behind the app does not mean the same thing.** The reference treats `delete_cache` as an immediate failed transaction. For a core, `os.remove` of an open SQLite file goes unnoticed on POSIX and fails on Windows.
6. **Cache-fault counts may not line up.** `fail_cache` counts depend on which operations each implementation calls a transaction. This is acknowledged as an open point in the adapter.

**M3. `rule_coverage.py --strict` reports 94 of 94, mostly on tests of the reference, not on checks that will run against the core.**
- It scans only `harness/tests` and `harness/replay` (rule_coverage.py:92). `harness/compare` and `harness/sim` are not scanned, and `test_compare.py` (layer 3) has no `covers:` comment at all.
- I sampled 15 ids:
  - **Covered only by tests of reference functions:** 0.4, 0.6, 1.3, 1.4, 2.1, 2.5, 3.1, 5.5, 8.1, 8.2, 8.3, 9.1, 10.5.
    - `test_reference.py` checks `items.minutes_text`, `items.allowed`, `clean_title` and `Install.offers`.
    - `test_line_format` and `test_usually` exercise the reference directly.
  - **Covered by a test of harness code only:** `test_sim.py:317` (`# covers: 0.4, 5.2`) tests the harness's own text parser `view.minutes_of`.
  - **Real checks:** M1 and 7.2 (Move/Undo replay and the sim), and S5 (sim).
- **Consequence:** B1 is invisible to the coverage gate. CI also runs the script without `--strict`.
- **Fix:** scan `harness/compare` and `harness/sim`, and count only checks that take an implementation as a parameter.

**M4. HARNESS.md promises that are not kept.**
- **Timer driver smaller than the configs.** Layer 2 says the timer driver runs "up to the sizes of the WaypointTimer configs". `WaypointTimer.cfg` has 2 devices, 2 tasks, MaxT=2, MaxDone=2, and `_jumps1` has MaxT=3. No driver config (`test_timer_driver.py` `CONFIGS`/`SLOW`) reaches either size; the file itself says it is "cut down".
- **Replay is one path per state, not every behaviour.** `replay.py` replays each edge once, from one representative implementation per model state (a spanning tree). Layer 2's "every behaviour" is not met when a core has hidden state that depends on the path.
- **Undo mapping differs from the text.** Layer 2 says `place` value 1 is "a place on one day". `undo.py` maps it to the To-do list.
- **Layers and gates not built at all:** the layer 1 build check against forbidden APIs, Mull (layer 5), fuzzing, golden files on Windows/Android, and sanitizer runs of layers 2–4. Nothing is in CI, not even a placeholder that fails.

## MINOR

- **Plants counted as caught because the plant's own Python crashed.** 9 of 773 plants are found at their hinted sequence only as "raised". Three never show any other difference in 1000 sequences:
  - `compare.MoveStepWritesTheMovedStepOnly` (plants.py:236) is stale: it treats `before` (a step id) as an index, so `0 <= index` raises `TypeError`.
  - `test_tasks.SameValueWrittenAgain` is an `Install.edit` override wrapped onto `App`, so `self.log` is None.
  - `test_lists.DayLeavesOutEmptyParts` only raises `IndexError`.

  When I rewrote the first two correctly for `App`, both were found at sequence 5, so the bugs are catchable; the plants are just broken. Fix: have `test_every_planted_bug_is_found_within_the_budget` reject a plant whose only detection is an exception.
- **KNOWN_MISSES reason is false for `test_sim_plants.ComparesStampsOnly`** (plants.py:833). It says the compare world has no pair of lines with one stamp and different values. It does: `[('create',0,0,'x'), ('remote',0,0,0,0,'t'), ('prio',0,0,1), ('conflict',0,2)]` tells the plant from the reference. The remote line's `c` plus 1 equals the next `made` counter. Move it to the "rare" group and fix the reason.
- **Local-date changes without a clock change are never generated.** `utc_offset_min` is fixed (world.py:45/61, and the same in the sim). Plant `OffsetReadOnceAtStart` (0.1 "today", 7.4/9.1 slots) was missed by compare in 1000 sequences and cannot be caught by the sim by construction. Fix: add a time-zone change step.
- **A missing flush is caught only through a flush fault.**
  - `NeverFlushes` (1.12 step 5) was found at sequence 29 and `RepairWithoutFlush` (1.8) at sequence 834, both only through the "Folder unavailable" banner under `fail_flush`. The sim missed both.
  - The fakes never lose unflushed bytes, so there is no crash-before-flush model.
- **The fakes cannot do several things a real Windows or Android folder does.**
  - A subfolder named like a log (1.1).
  - Case-insensitive names (Windows).
  - A file changing between `size` and `read` inside one pass.
  - A sync tool replacing the own log by rename while the app has it open.
  - Android storage access framework (SAF) quirks: truncation on open, stale sizes, short reads.
  - A time-zone or DST change.

  Torn appends, failed flush, unreadable or unopenable files, conflict copies, deleted cache and clock jumps are all modelled.
- **CI is not fully reproducible.**
  - `tla2tools.jar` comes from the `v1.8.0` tag, which I believe is a rolling pre-release; I did not confirm this.
  - `pip install pytest hypothesis` is unpinned.
  - CI runs Python 3.12 (Unicode 15.0), while `usually.py` documents 15.1. The reference's 8.1 results therefore depend on which Python runs it.
  - `test_usually.py:94`, `assert UNICODE_VERSION == unicodedata.unidata_version`, compares a value with itself and cannot fail.
- **The sim's S1/S4 checks compare the implementation's own `entries()`, not what it shows.** That is acceptable because layer 3 compares screens, but S4's "show the same thing" is not checked in the sim.
- **Positive results.** Slow tests do run in CI (`CI` is set there). `TLA_JAR` and a missing compiler make the tests fail in CI rather than skip. Results did not change under `PYTHONHASHSEED` 1, 2 and 3 (hash of 60 compare recordings and 56 sim traces).

## NITPICK

- `check()` uses `got != expected` (compare.py:212), so `True` against `1`, or a dict subclass against a dict, counts as equal. This is despite `first_difference` treating the type as part of the data (the `test_screen.TextsAsObjects` miss).
- `Core.start` wraps `private.delete_cache` again on every start, and its temp directories are never removed.

## Mutation table (my 22 plants, none in any PLANTED list)

Plants are in `/tmp/claude-0/s/749414063744/scratchpad/hreview-b/myplants.py`. Compare used the first 1000 corpus sequences; sim used seeds 0–59 × 7 kinds. "Found at N" is the first corpus sequence that tells the plant from the reference.

| # | Plant (rule) | compare | sim | replay / timer driver | Survives all? |
|---|---|---|---|---|---|
| 1 | `AcceptsUppercaseCrc` (1.3a) | missed | survived | Store: survived | **yes** |
| 2 | `AcceptsDuplicateNames` (1.3c) | missed | survived | – | **yes** |
| 3 | `AcceptsLAtLimit` (1.3e) | missed | survived | – | **yes** |
| 4 | `AcceptsLoneSurrogate` (1.3b2) | missed | survived | – | **yes** |
| 5 | `AcceptsBom` (1.3b) | missed | survived | – | **yes** |
| 6 | `RepairWithoutFlush` (1.8) | found at 834 (banner, via `fail_flush`) | survived | – | no, barely |
| 7 | `NeverFlushes` (1.12 step 5) | found at 29 (banner) | survived | – | no |
| 8 | `ClockWarningAtExactly` (1.14) | found at 54 | survived | – | no |
| 9 | `ClockAboveLimitKept` (0.1) | found at 35 | survived | – | no |
| 10 | `DayLineZeroPadded` (0.4 / 5.2) | found at 1 | survived | – | no |
| 11 | `MeasuredRounded` (6.4) | found at 94 | survived | timer driver: survived (segments are whole minutes) | no |
| 12 | `QuestionStrictlyAfter` (6.5) | found at 20 | caught (shared, seed 1, 6.5) | timer driver: caught (`correct`) | no |
| 13 | `UsualNotClampedAt5` (8.3) | found at 21 | survived | – | no |
| 14 | `SlotsByUtcDate` (7.4 / 9.1) | found at 0 | survived | Undo replay: offset 0, cannot tell | no |
| 15 | `CopiesIdenticalLogs` (3.10) | found at 159 | survived | – | no |
| 16 | `LastEndOfAnyInstall` (6.1) | found at 1 | caught (jumps, seed 0) | timer driver: caught (`correct_two`) | no |
| 17 | `UnreadableConflictCopyIgnored` (1.7 / 1.10) | found at 1 | caught (chaos, seed 9, 1.10) | – | no |
| 18 | `CountsTornTail` (1.9) | found at 124 | survived | – | no |
| 19 | `TimerDisplayLeftAtZero` (10.4) | found at 1 | survived | timer driver: survived | no |
| 20 | `KeyFullLower` (8.1, full instead of simple lowercase) | found at 37 | – (8.x is not checked by the sim) | – | no |
| 21 | `StampWhenEqualTakesClock` (1.12 step 3, `>=`) | found at 3 | caught (calm, seed 0, S3) | Store replay: caught | no |
| 22 | `OffsetReadOnceAtStart` (0.1 / 9.1) | missed | not run (no step changes the offset) | – | **yes** |
| extra | `TieSmallerValueWins` (1.5 tie-break) | – | – | Store (fast config): survived; Store clones config: caught | no |

Six plants survive every layer, and all of them touch a rule: 1.3 five times (B1), and 0.1/9.1 once (time-zone change, MINOR).

## What I did not check or run

- **The slow set** (`WAYPOINT_SLOW=1`, about 54 min) on the reference. I ran only the `WaypointStore_clones` replay, with one plant.
- **Measurement scope:**
  - Sim plants used 60 seeds × 7 kinds, not more.
  - Compare used the 1000-sequence budget, not the Hypothesis strategy.
  - I did not rerun `measure --plants` over all 773 existing plants; I only re-checked them at their hinted sequence.
- **TLC dump:** I did not check that its edge set is complete, for example duplicate labels between the same two states.
- **Most KNOWN_MISSES reasons:** I spot-read most of them as plausible but proved only the `ComparesStampsOnly` one wrong.
- **The C side:**
  - No C core exists, so every core-adapter finding comes from reading the code plus small Python experiments (id reuse, a ctypes callback that raises).
  - I did not build the CMake targets.
  - I did not compare the field-level `wp_screen` semantics beyond what `test_compare_core` already round-trips.

Scripts and outputs are in `/tmp/claude-0/s/749414063744/scratchpad/hreview-b/`: the `run_*.py` drivers, `raised.py`, `det.py`, and `out/` with all results.
