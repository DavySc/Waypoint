# Erga spec: fourth adversarial review

The spec has 3 blockers: the read-pass resume test can skip a line for good after a clone or restore, and two guarantee rows (U3, M2) are contradicted by their own rules. There are also 5 majors, the worst being that 1.12 step 2, read literally, never terminates on an install's first edit.

Nothing in `/home/user/erga-spec/` was modified. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review4/` (`base/` copies, `cfgs/` small configs, `m/<name>/` one folder per mutation with TLC output, `mut.py` and `muts1.py`–`muts4.py` drivers).

## Reproduction of section 11

TLC reports version 2026.12.06, as section 11 says.

| Row | Result |
|---|---|
| ErgaStore | 1,307,648 distinct, pass. Reproduced. |
| ErgaStore_clones | 152,580, pass. Reproduced. |
| ErgaStore_careless | `WriteWins` (S3) violated. Reproduced. |
| ErgaStore_wallclock | `WriteWins` (S3) violated. Reproduced. |
| ErgaMove | 27,000, pass. Reproduced. |
| ErgaMove_sourceonly | `BlueIsSafe` (M4) violated. Reproduced. |
| ErgaUndo | 14,400, pass. Reproduced. |
| ErgaTimer_untick | 25,824, pass. Reproduced. |
| ErgaTimer_jumps1 | 966,036, pass. Reproduced. |
| ErgaTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps2, _jumps3 | Not rerun, as instructed. Constants and invariant lists in each `.cfg` were read and match the table's "size and bounds" and "guarantees" columns. |

Every "checked" row of the guarantee tables has its property in at least one `.cfg`.

---

## BLOCKER

**B1. The resume test (1.7) can skip a line for ever; two installs then disagree permanently. [read + script]**
- Rules: 1.7 (`tail` = CRC-32 of the last 32 bytes before `pos`), S1, S4, the [assumed] paragraph ("the sync tool keeps both versions as conflict copies, which 1.1 reads").
- The 32-byte window covers only the end of the last line: item id, field and value. It does not cover the stamp or the line's CRC. Every "timer ended" line ends in the same bytes, `…<id>","run",null]]}\n`; so does every delete of the same task.
- Scenario (cloned or restored phone, which the spec says it supports):
  1. Devices A and A' share an install id and both hold `<id>.log` = P, with a timer running in P.
  2. The user stops the timer on A (line X, end 10:15) and on A' (line X', end 11:00). X and X' have the same length (220 bytes in my reconstruction) and the same last 32 bytes.
  3. Device B syncs with A first and reads P+X: `pos = |P+X|`, `tail` = CRC of X's last 32 bytes.
  4. The sync tool resolves the conflict: `<id>.log` becomes P+X', and P+X becomes `<id>.sync-conflict-….log`.
  5. B's next read pass: `pos > 0`, the file has `pos` bytes, the CRC of the same positions matches. B continues at `pos`, where nothing is left. B never applies X'.
  6. Device C syncs later and reads both files from the start.
- Result: C has both segments and B has one. Measured minutes differ (45 against 60 here) until B's cache is rebuilt, which nothing triggers.
- The same happens with two deletes of one task, or a phone restored from a backup taken while a timer ran.
- Script check: the 1.7 test on the two byte strings returns "continue at pos" with 0 bytes left.
- Why BLOCKER: permanent disagreement without the spec saying so, inside a case S1 claims by name. Preconditions are narrow (two histories under one log name, equal line length). Extending `tail` to all bytes `[0, pos)` would close it.

**B2. U3 is false for creating a task inside a day (3.2). [read]**
- U3: "Right after a user action other than Undo changes such a field, Undo for it is on offer (for `place`: when the day changed)."
- 3.2 writes `place` from the default `null` to day D, so the day changed. 7.1 says a `place` write made by 3.2 empties the slot. No Undo is on offer.
- The rule is clear and only the row is wrong. It is a blocker by the definition "a stated guarantee is false"; no data is at risk.
- ErgaUndo cannot see this: `Local` always fills the slot (see minor 12).

**B3. M2 "Every such task is offered" is false by 5.3. [read]**
- Scenario: day D is over; task X is on D, not done, no start time, `len` 30; this install's timer runs on X. 5.3 does not offer X.
- The same holds for any task on a day before today.
- The note under the table says these conditions are "not in the model". It does not qualify the row. `OfferComplete` checks the unqualified statement.
- Blocker by the same definition; wording-only fix.

---

## MAJOR

**J1. 1.12 step 2 never terminates when the own log is empty or missing, which includes the first edit of every install. [read]**
- 1.7: the resume test says "continue at `pos`" only "if `pos` > 0 …; in every other case the log is processed from its first byte".
- 1.12 step 2: "Unless it says 'continue at `pos`' with `pos` equal to the log's length, first process the own log … then go back to step 1."
- With no own log, `pos` is 0, so the test can never say "continue at `pos`". The log is processed (nothing), control returns to step 1, and step 2 gives the same answer.
- A literal implementer loops for ever. A non-literal one must guess that `pos = 0 = length` passes.
- The same loop occurs when the own log ends in bytes without `\n` at run time (the sync tool delivered another clone's version), because `pos` can never reach the length.

**J2. T2b's "every timer end uses exactly the `x` of the 6.2 table" is checked only as an upper bound. [TLC]**
- `EndsAsRuled` tests `x.e <= r.at` and `x.e <= hist[e][i].s`.
- `t33_seeEndsAtOwnStart` (rule 3 ends with `x = 0`, so the whole session is thrown away): passes tA, tB, t0, tD.
- `t34_learnEndsAtZero` (rule 1 the same): passes all four.
- `t31` (a tick writes `done = 0` instead of now): passes all; no property constrains the done time.
- `Exact` (T4) cannot help: `lost` is defined as `Wall − e` for every end, so `Rec + lost = truth` holds for any `e` in `[start, now]`.
- REVIEW3 J1 is therefore only partly fixed. "Ends at now instead of `x`" is now caught (`t04`, `t05`, `t06`); "ends too early" is not.

**J3. S3 "checked" for shared install ids depends on a guard the real file layout does not give. [TLC + read]**
- `ErgaStore_clones` passes because of R2: `(Careful /\ e # d) => OwnDone(d)`. A device may not read the other clone's lines while its own line is unapplied.
- `s09_R2onlyNonClone` (R2 kept between different ids, dropped between clones): `WriteWins` violated in `ErgaStore_clones`.
- Real scenario:
  1. Clone A' appends a line and dies before 1.12 step 6.
  2. The sync tool makes A's version `<id>.log` and moves A' 's version to a conflict copy.
  3. On restart 1.7 reads "the own log" first, which now holds A's lines, then the conflict copy with A' 's pending line.
  4. If A's line has a greater stamp or the same stamp with greater value bytes, the pending edit is never shown.
- The known limits mention the file layout. The section 11 row still lists S1–S4 for the clones config, and the S3 row has no exception.

**J4. The order of the writes inside `w` is not specified. [read]**
- 1.12 step 4 fixes the order of `l, c, d, w` and of members inside object values. Nothing fixes the order of the elements of `w`.
- Create (3.2): `created, title, place` (order of mention) or `title, created, place` (table order)?
- Tick with timer rule: `done, seg, run` or `seg, run, done`?
- Step move (3.8): by new position or by id?
- Two literal implementers produce different bytes and different CRCs for the same action. State is unaffected. The stated bar is byte-identical logs, and HARNESS layer 6 golden files pin bytes.

**J5. "Folder unavailable" has no way out when the folder is gone. [read]**
- 3.10: changing the folder is "not possible in 'Folder unavailable' mode". 1.10 ends the mode only when repair and a read pass succeed on the stored folder.
- If the folder was on removed storage, was deleted, or lost its permission for good, the app is read-only for ever. No rule lets the user pick another folder or keep working locally.
- If the user recreates an empty folder at the same path, the mode ends with a cache whose lines exist in no log; the next edit then hits J1 (own log missing).

---

## MINOR

1. **T3's rule `max(now, E)` is dead code in every no-jump config. [TLC]**
   - `t03_startNoE` (start = now) passes tA, tB, t0, tD, tR and the shipped `ErgaTimer_untick`. Only jump configs catch it.
   - The shipped jump config with restarts (`jumps1`) has `MaxDone = 1`, so tick, un-tick, start again under a jumping clock is in no shipped config.
   - The T3 row reads as if both were covered together.
   - My config `tJU` (1 install, time 0–2, 3 starts, 3 done-changes, jumps) passes at 16,148,802 states and catches `t03`.
2. **T1 and T6 are false while a 6.3 write has failed. [read]**
   - A read pass delivers the tick or the newer run; the 6.3 edit's append fails; the app enters "Folder unavailable" with the timer running on a task it knows is done.
   - This heals when the mode ends. A stamp-limit refusal (1.12 step 3) gives the same state permanently.
3. **1.12 step 5 contradicts itself. [read]**
   - "The user action has no effect", yet if the whole line reached the file and only the flush failed, repair plus read pass apply it up to 30 s later.
   - The change then appears without an undo slot.
4. **Undo can be dropped by 1.12 step 1. [read]**
   - The cache holds `len = 2000` (not allowed, effective 0). The user sets length 0. The write survives step 1 and the slot is `{before 0, after 0}`.
   - Tapping Undo writes 0, which now equals the raw value and is dropped.
   - 7.3 says Undo "empties the slot"; section 3 says an action that writes nothing "has no effect of any kind". By one reading the offer stays for good, against U2.
5. **3.10 copy names can collide. [read]**
   - Two logs with the same first 16 characters that both differ in `F` map to the same `<16 hex>.from-<now>.log`.
   - No rule covers a `.from-<now>` name that already exists.
6. **6.3 rule 1 against 2.6. [read]**
   - A task is both ticked (10:05) and deleted (10:06) on another device.
   - Rule 1 reads `done` of an invisible task and ends at 10:05. 2.6 says rules use visible tasks only "except where a rule says otherwise (7.5)", which leads to rule 2 and an end at now.
   - The explicit ordering suggests the first reading.
7. **1.12 step 3 "Read the clock as `w`" against 0.1. [read]**
   - 0.1 says one reading per action. One implementer reads again, another reuses `now`. `l` then differs from `created` or `done` in the same line, and the count of clock calls differs under the injected clock.
8. **Validity and "allowed" leftovers. [read]**
   - 1.3(c): are `"a"` and `"\u0061"` the same member name?
   - A lone surrogate escape such as `"\ud800"` passes the RFC grammar; it cannot be written back as "raw UTF-8" (1.12 step 4).
   - `prio` and `part` are given as "0–3" without "integer (0.6)", so `2.0` is open.
9. **Cache edge cases with no rule. [read]**
   - Where N of "N damaged lines skipped" is kept across restarts.
   - What happens when the rebuild's own transaction fails again (disk full): 1.9 loops.
   - A log that shrinks or vanishes under a live cache, the own log included: the cache keeps showing data that no log holds, with no warning.
10. **Display gaps. [read]**
    - 10.5 " · took N" follows "the length text", which 4.4 hides when `len = 0`.
    - Whether the 8.4 note stays on the running card after 10.4 replaces the length text.
    - "Use N" is not in the 0.4 list ("Use 45" or "Use 45 min").
11. **Edits against read passes. [read]**
    - Only steps 2–6 of 1.12 are protected from a read pass; whether a user action may start during one is not said.
    - After step 2's "go back to step 1" the action's values (`E`, step `pos`, the task's `start`) were computed from the earlier cache.
    - 6.3 is not evaluated after step 2's own-log processing.
12. **ErgaUndo does not model the 7.1 `place` exception. [read]**
    - `Local` always fills the slot. U3's "(for `place`: when the day changed)" and the "empties the slot instead" rule are unchecked.
    - This is how B2 passed.
13. **Parts of 6.3 with no model counterpart. [read]**
    - The order "rule 1 before rule 3" within one read pass.
    - "If several, the one with the greatest stamp".
    - Starting on another task as one edit (the model requires `run = None`).
14. **HARNESS and STACK against SPEC. [read]**
    - Layer 2 replays every model behaviour with "state must equal"; only ErgaStore has an exception. ErgaTimer orders stamps by a logical counter where the core uses the clock-based stamp, and delivers a tick and its `run = null` separately although they are one line. Many model behaviours cannot be replayed.
    - Layer 1 forbids file, clock and random APIs in the core; STACK puts SQLite in the core.
    - STACK lists two cache tables; 1.9 also needs the folder path, install id and N.
15. **A read-only folder flaps. [read]**
    - Repair and read pass succeed, so the mode ends; every edit then fails and re-enters it. Each user action is silently lost.

---

## NITPICK

1. Section 11 says "T3 only across tasks: one segment per install" for ErgaTimer; with one start per install T3 simply cannot fail there.
2. `ErgaTimer.tla` comments: "A timer ends in one of five ways" (6.2 has six), labels "T2c" and "T1b" that SPEC does not use. `MCIdClones` in `ErgaStore.tla` is unused.
3. Guarantee ids are still out of order (T1, T2, T3, T5, T6, T2b, T4, T4b, T7).
4. 2.1 allows any string for `icon`; 10.6 says the allowed values are the token names.
5. Clock or dates out of range: `now < 0` makes `done = now` not allowed (the task is not done, the timer is ended); D = 9999-12-31 makes 5.6 write a `place` that is not allowed.
6. 0.5 does not pin the Unicode version for White_Space (8.1 does for NFC). 1.5 does not say a shorter byte string that is a prefix sorts first.
7. The snooze can attach to a different timer when two runs get the same `start` (clock set back, no segment in between).
8. "The panel" (5.6) is used without a definition.
9. Two surviving mutants are equivalent, not findings: reversing the id tie-break (`s10`) and leaving the slot set after Undo (`u03`, hidden by the stamp test).

---

## Mutation coverage

Configs:
- Store, Move, Undo: the shipped configs.
- Timer, 2 installs, 1 task, no jumps:
  - `tA`: time 0–2, 1 start, 1 done-change, skew <<0,2>>; 98,426 states.
  - `tB`: as `tA`, skew <<2,0>>.
  - `t0`: as `tA`, no skew, plus T7.
  - `tD`: time 0–1, 2 done-changes; 168,279 states.
  - `tR`: time 0–1, 2 starts; 1,731,979 states.
- Timer, other:
  - `tU`: the shipped `ErgaTimer_untick`.
  - `tJ`: 1 install, jumps, time 0–2, 2 starts.
  - `tJU`: described in minor 1.
  - `small2t`: 2 tasks, time 0–1.

| Planted bug | Config | Result |
|---|---|---|
| s01 apply always overwrites | Store, clones | caught, CacheIsFold |
| s02 `c` not incremented | Store, clones | caught, WriteWins |
| s03 no R1 | Store, clones | caught, WriteWins (now also in clones) |
| s04 no R2 | Store, clones | caught, WriteWins |
| s05 no value tie-break | Store / clones | pass (no ties possible) / caught, CacheIsFold evaluation error |
| s06 torn line applied | Store, clones | caught, CacheIsFold |
| s07 `c` reset wrongly | Store, clones | caught, WriteWins |
| s08 `w ≥ L` instead of `w > L` | Store, clones | caught, WriteWins |
| s09 R2 not between clones | Store / clones | pass / caught, WriteWins (J3) |
| s10 id tie-break reversed | Store, clones | survives (equivalent) |
| s11 `(L, C)` from own lines only | Store, clones | caught, ClockCovers |
| m01 done tasks offered | Move | caught, OfferSound |
| m02 never offered | Move | caught, OfferComplete |
| m03 blue needs `src > 0` | Move | caught, BlueExact |
| m04 load skips done tasks | Move | caught, LoadCountsAll |
| m05 over means `free ≤ 0` | Move | caught, OfferSound |
| m06 blue ignores `len` on destination | Move | caught, BlueExact |
| m07 move clears length | Move | caught, OfferSound |
| m08 only blue moves offered | Move | caught, OfferComplete |
| m09 zero-length tasks offered | Move | caught, OfferSound |
| m10 move sets done | Move | caught, OfferSound |
| m11 load of the wrong day | Move | caught, LoadCountsAll |
| m12 blue source test ignores `len` | Move | caught, BlueExact |
| u01 offer ignores stamp | Undo | caught, UndoFresh |
| u02 offer ignores `after` | Undo | caught, UndoFresh |
| u03 Undo keeps slot | Undo | survives (equivalent) |
| u04 change fills no slot | Undo | caught, OfferedAfterChange |
| u05b expire clears one field only | Undo | caught, ExpireClears |
| u06 Undo refills slot | Undo | caught, UndoFresh |
| u07 wrong `before` | Undo | caught, UndoFresh |
| u08 Undo writes other fields | Undo | caught, UndoRestores |
| u09 slot holds old stamp | Undo | caught, OfferedAfterChange |
| t01 start on done task | tA–tJ | caught, RunningNotDone |
| t02 zero-length segment | tA–tJ | caught, SegsPositive |
| t03 start = now, no `E` | tA, tB, t0, tD, tU, tR / tJ, tJU | **survives** / caught, NoOverlap (minor 1) |
| t04 rule 3 ends at now | tA, tB, t0, tD | caught, EndsAsRuled |
| t05 rule 1 ends at now | tA, tB, t0, tD | caught, EndsAsRuled |
| t06 correction ignored | tA, tB, t0, tD, tU | caught, EndsAsRuled |
| t07 stale tick ends timer | tD only | caught, LearnEndsOnlyIfDone (needs 2 done-changes) |
| t08 rule 3 without stamp test | tB, t0, tD / tA | caught, EndsAsRuled / pass |
| t09 local tick does not end | all | caught, RunningNotDone |
| t10 rule 1 never fires | 2-install configs | caught, RunningNotDone |
| t11 rule 3 never fires | 2-install configs | caught, OneTimer |
| t12 no id tie-break | 2-install configs | caught, OneTimer |
| t13 Stop ends early | no-jump configs | caught, PlainExact |
| t14 no clamp to now | tA, tB, tD / t0 | caught, SegsInPast / pass (needs skew) |
| t16 newest start wins, not stamp | 2-install configs | caught, OneTimer or EndsAsRuled |
| t19 correction + 1 | no-jump configs | caught, EndsAsRuled |
| t21 start back-dated | no-jump configs | caught, Exact |
| t23 `run = null` not published | all | caught, RunPublished |
| t27 start while running | tU, tR / 1-start configs | caught, Exact / pass |
| t28 `E` over all installs | tA, tB / others | caught, Exact / pass (needs skew) |
| t31 tick writes `done = 0` | all | **survives** (J2) |
| t32 tick of any task ends timer | small2t only | caught, LearnEndsOnlyIfDone (needs 2 tasks) |
| t33 rule 3 ends at `x = 0` | all | **survives** (J2) |
| t34 rule 1 ends at `x = 0` | all | **survives** (J2) |
| t36 start stamp not increased | tA, tB, tD | caught, OneTimer |
| t38 clock not advanced on reading a run | tA, tB, tD | caught, OneTimer |
| t39 clock not advanced on reading a tick | tA, tB, tD | survives in ErgaTimer; the same bug is caught in ErgaStore (s11) |
| t40 local tick ends at 0 | tA, tB, tD | caught, PlainExact |

In total 60 planted bugs. Real survivors: t31, t33, t34 (J2) and t03 outside jump configs (minor 1).

---

## REVIEW3.md status

| # | Status | Reason |
|---|---|---|
| B1 torn newline resurrected | Fixed | 1.8 repair runs before the first read pass; 1.3 no longer leaves the fragment "for later"; 1.12 step 2 enforces R1; removing R1 is caught in both store configs (`s03`). The step 2 wording introduced J1. |
| B2 T2b false for rule 2 | Fixed | The T2b and T1 rows now exclude rule 2 explicitly. |
| B3 U1 with equal stamps | Fixed | 7.2 also compares the value; the model has `RemoteTie`; `u02` is caught. |
| J1 T2b not checked | Partly | `EndsAsRuled` catches ends at now (`t04`–`t06`); it is only an upper bound, so `t33`, `t34`, `t31` survive while the row says "exactly". |
| J2 T3 hardly exercised | Partly | `restart`, `untick`, `untick2` were added, but `t03` survives every no-jump config; un-tick plus restart under jumps is in no shipped config. |
| J3 T1 rows vacuous | Fixed | Section 11 says where T1 and T3 cannot fail; the T1 row names what is covered. |
| J4 clones in separate files | Partly | `MaxOps = 2` makes R1 live in clones; conflict copies are read right after the own log; R2 between clones is still not given by real files (`s09`, J3). |
| J5 raw against default | Fixed | 1.6 defines the effective value and lists the three raw uses; 7.1 says effective. |
| J6 line validity | Fixed | 1.3 (a)–(g), 0.6 and a strict own parser in STACK. Leftovers in minor 8. |
| J7 allowed values | Fixed | Section 2 preamble: exact members, time range, real dates, whole-id kinds. Leftover: `prio` and `part` number form. |
| J8 folder change loses data | Fixed | 3.10 copies every log. New gaps: J5 and minor 5. |
| J9 failed step in 1.12 | Fixed | Steps 5 and 6 and 1.10 define it. Wording contradiction in minor 3. |
| J10 missing visible behaviour | Fixed | Section 10 added. Leftovers in minor 10. |

Verdict: 3 blockers, 5 majors, 15 minors, 9 nitpicks
