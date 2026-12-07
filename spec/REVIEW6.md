# Waypoint spec: sixth adversarial review

No blocker this round. One major: the T2b clause "a timer ended by a correction does not run past `run.start + m` minutes" is marked checked, but the property cannot fail; a model in which the correction is ignored passes every config I ran. REVIEW5's blocker (B1) and major (J1) are fixed. The rest are 14 minors (a narrow residual of B1, two U3 row defects, several undefined cases, two model-size weaknesses, two HARNESS gaps) and 9 nitpicks.

Nothing in `/home/user/erga-spec/` was modified. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review6/`:
- `base/` holds the copies; `cfgs/` holds my small configs.
- `m/<name>/` has one folder per mutation with its TLC output.
- `mut.py` and `muts1.py`–`muts4.py` are the mutation definitions; results are in `muts1.out`–`muts4.out`.

## Reproduction of section 11

| Row | Result |
|---|---|
| WaypointStore | 1,307,648 distinct, pass. Reproduced. |
| WaypointStore_clones | 152,580, pass. Reproduced. |
| WaypointStore_careless | `WriteWins` (S3) violated. Reproduced. |
| WaypointStore_wallclock | `WriteWins` (S3) violated. Reproduced. |
| WaypointMove | 27,000, pass. Reproduced. |
| WaypointMove_sourceonly | `BlueIsSafe` (M4) violated. Reproduced. |
| WaypointUndo | 10,440, pass. Reproduced. |
| WaypointTimer_untick | 51,059, pass. Reproduced. |
| WaypointTimer_switch | 190,178, pass. Reproduced. |
| WaypointTimer_ticks | 1,305,239, pass. Reproduced. |
| WaypointTimer_jumpsS | 3,743,211, pass. Reproduced. |
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Constants and property lists in each `.cfg` match the table. |

- Section 11 says the big configs were run before one line of `Switch` changed, and that only `_jumpsS` can differ. I checked this by reading and it holds:
  - In `WaypointTimer`, `_skewB` and `_noskew`, `Switch` is never enabled (one start per install).
  - In `_switch2`, without jumps, `run.s > Wall` is impossible, so both versions of the line give the same value.
- Every "checked" row has its property in at least one `.cfg`. The exceptions are MAJOR 1 (property present but unable to fail) and MINOR 3 (not modelled).

---

## BLOCKER

None found.

- I tried each row S1–S5, M1–M4, T1–T7 and U1–U4 against scenarios with crashes, failed writes, vanishing and replaced logs, folder changes, clock jumps and concurrent devices.
- The breaks I found are either declared in the row or the limits lists, or are the narrow cases listed as MINOR 1 and 2.

---

## MAJOR

**1. T2b's correction clause is not checked; a model that ignores the correction passes. [TLC]**
- Rules: T2b row ("one ended by a correction not past `run.start + m` minutes … checked"), 6.2 table, 6.5, `EndsAsRuled`, `Correct`.
- `EndsAsRuled` only requires `x.s <= x.x /\ x.x <= x.cap` for a correction. The `x` on record is whatever `Correct` passed to `End`. The entered `m` is recorded nowhere else.
- The `ref` field written into `segs` for corrections is read by no property.
- Mutant `t8` (correction ends at now, `m` ignored) passes `WaypointTimer_untick`, `_switch`, `_ticks` and my `tA` and `t0`. State counts differ from the base (36,553 against 51,059 in `_untick`), so behaviour really changed.
- Mutant `t9` (correction ends one unit later than entered when that is still before now) also passes.
- The big configs use the same invariants, so they cannot catch it either.
- The harness inherits the hole: HARNESS layer 2 asserts "the model's invariants (T1–T7 as code)".
- Why MAJOR and not MINOR: it is an explicitly listed sub-claim of a "checked" row, and it is the same kind of defect as REVIEW4 J2. REVIEW4's `t06` and `t19` were caught then, so this looks like a regression from the rework of the `ends` record.
- Fix: record `m` in the `ends` record and require `x.x = x.s + x.m`.

---

## MINOR

1. **A cache rebuild while a foreign log is absent or unreadable still ends a running timer for good (residual of REVIEW5 B1). [read]**
   - Rules: 1.9, 1.7 second paragraph, 1.8 ("after each read pass … 6.3"), 6.3 rules 1 and 2, T4.
   - In steady state the fix works: nothing leaves the cache. A rebuild starts from empty, and 6.3 is evaluated after a pass that may have skipped a log.
   - Scenario:
     1. X was ticked on C at 09:00 and un-ticked on B at 09:05.
     2. A times X from 10:00.
     3. At 11:00 a cache transaction fails on A, so 1.9 deletes the cache and a read pass rebuilds it.
     4. B's log is in the Syncthing remove-then-rename window, or is locked. 1.7 ignores it or leaves it for the next pass.
     5. After the pass the cache holds `done = 09:00`. Rule 1 gives `e = max(10:00, min(09:00, 11:00)) = 10:00`: no segment, `run = null`. One hour is gone on every device.
   - Rule 2 variant: the log holding X's title is the missing one, so the timer is ended at now and stays off.
   - T4 allows time to be taken off only "by a correction or by an event from another device". No limit mentions this case.
   - MINOR and not higher because it needs two rare events at once. I considered MAJOR and rejected it on likelihood.

2. **U3 has undeclared exceptions created by 1.12 steps 5 and 6. [read]**
   - Step 6: "If the transaction fails, 1.9 applies (the rebuild reads the line from the log) and no undo slot is filled."
   - The user action did change `len` (the rebuild applies the line), yet no Undo is on offer. U3 says "Right after a user action … changes `len` … Undo for it is on offer" with no exception.
   - Step 5 gives the same result when the flush fails but the whole line reached the file: the change appears up to 30 seconds later without Undo.
   - MINOR by the precedent of REVIEW5 minor 4: the rule itself states the exclusion; the row does not.

3. **U3's "Creating a task … give[s] no Undo" is marked checked but is not modelled or declared. [read + TLC]**
   - `WaypointUndo` has one task that always exists and no create action.
   - Section 11's "Not in `WaypointUndo`" list names only the effective `before` and the dropped Undo.
   - The To-do case ("both `null`") is also absent: the three `place` values stand for one day and two places on another day.

4. **1.7 does not say `pos` and `head` are reset when a resume test fails. [read]**
   - Sentences: "`pos` and `head` advance past each line" and "A log whose resume test fails is processed again from its first byte."
   - Scenario: the own log is deleted (for example a delete propagated by the sync tool). The repair creates it empty. The resume test fails (0 bytes < `pos`). Re-processing finds no line.
   - Reading A: `pos` = 0 and `head` = 0 from the moment of failure; edits work.
   - Reading B: `pos` only moves when a line is processed, so it keeps the old value. 1.12 step 2 then fails on every action, forever; each action silently does nothing.
   - A careful reader takes A from the definition of `pos`, so this is MINOR.

5. **3.10 step 2 has no rule for a log that cannot be read outside "Folder unavailable" mode. [read]**
   - Since review 5 an unreadable foreign log no longer puts the app in that mode (1.7).
   - Step 2 says only "If writing a copy fails … stop" and "In 'Folder unavailable' mode, logs … that cannot be read are left out."
   - Reading 1: abort with "Cannot use this folder". Reading 2: leave the log out. The contents of `F` differ.

6. **Nobody creates the default folder. [read]**
   - Rules: 1.1, 10.1, 1.8 (the repair creates the own log, not the folder), 1.10 ("the folder cannot be listed"), 3.10 step 1 (a folder that cannot be listed is refused, so folders are not created there either).
   - A literal implementer starts the first run in "Folder unavailable" and stays there. Another creates the folder.

7. **The view shown on a start that is not the first run is undefined. [read]**
   - 10.1 says "opens on today" for the first run only.
   - 1.2 says app-private storage "holds exactly" five things, so no last view is stored.
   - The same gap applies to the restart in 3.10 step 3.

8. **The task view on a task that stops being visible is undefined. [read]**
   - Rules: 10.7, 2.6 ("Edits to a deleted task are stored and stay hidden").
   - Scenario: the task view is open on X and a read pass applies `deleted = true` from another device.
   - Reading 1: the view closes. Reading 2: it stays and its controls keep making edits. The logs differ.

9. **A panel offer has no stated content that identifies the task. [read]**
   - 5.3 and 5.4 define the two lines and the Move button "for each offer". No rule says an offer shows the task's title, card or length.
   - Implementers will show different strings.

10. **10.3, 10.4 and 10.5 collide when this install's run is on a done task. [read]**
    - Reachable case: a read pass applies a `done` line, and the 6.3 edit then fails at 1.12 step 5 (mode entered, "the cache is shown as it is") or is refused by step 3.
    - 10.4: text 2 "is always present" on the running card. 10.5: text 2 is "… took N" for a done task with measured time. 10.3: Stop control or none?
    - No precedence is given.

11. **The store model's edits write one field, so one stamp across several fields is unchecked. [TLC]**
    - Mutant `s3` (the stamp is taken from the written field's entry, not the whole cache) passes `WaypointStore` (1,023,232 states, behaviour changed) and `_clones`.
    - In the product most edits write several fields (tick + segment + run). A per-field clock would break S3 there, and would break the run-stamp comparison of 6.3 rule 3.
    - `ClockCovers` checks the definition of `MaxLC`, not the value `Edit` actually uses.

12. **M2's "it lands on the next day" cannot fail at two days. [TLC]**
    - Mutant `m5` (move to the day after next when there is one) passes `WaypointMove`.
    - In my 3-day config (`move3`, base 1,764 states, pass) the same mutant is caught by `OfferSound`.

13. **HARNESS layer 4 does not inject the faults behind REVIEW5 B1 and the new rules. [read]**
    - Its fault list has prefixes, conflict copies, crashes, failed writes, damaged lines, cache deletion, unavailable folder and clocks.
    - It has no log that vanishes, shrinks or is replaced, no unreadable foreign log, and no folder change.
    - Layer 2 says the resume test is "tested in layers 3 and 4", but no listed fault makes a resume test fail.

14. **HARNESS layer 4 asserts guarantees where SPEC says they do not hold. [read]**
    - "After every step it asserts … each guarantee" while injecting shared install ids, failed appends and failed cache transactions.
    - SPEC excludes S3 and the timer guarantees between devices sharing an id, and T1 and T6 for an install that cannot make edits. U3 fails under step 6 (minor 2).
    - HARNESS lists only the jump and equal-clock exclusions.

---

## NITPICK

1. **Section 11 overstates where the two new properties are checked.** It names `_untick`, `_switch`, `_switch2`, `_ticks` and `_jumpsS`.
   - Both are vacuous in `_switch2` and `_jumpsS` (no done-changes).
   - `LearnEndsAtWinner` is vacuous in the one-install configs (no `Learn` step).
   - Real coverage: `LearnEndsAtWinner` in `_ticks` only; `TickEndsOnlyOwn` in `_untick`, `_switch` and `_ticks`.
2. **Stale text in section 11.** "The rebuild of 1.7" no longer exists (1.7 re-reads; the rebuild is 1.9). "The three two-task timer configs" is no longer right: there are six.
3. **No property distinguishes the changed `Switch` line.** Mutant `t2` (the old line) passes `_jumpsS` with 3,673,323 states. The change is a fidelity fix only.
4. **0.4 for N = 0.** "Under 60" and "a multiple of 60" both apply. "Now · 0 min" occurs in the first minute of every timer on a task without length. First-match order resolves it.
5. **1.7 when the own log cannot be read.** It is not said whether the pass stops or goes on to the other logs. 1.10's "when both succeed" does not define a read pass that left a log for later. The final cache is the same either way.
6. **STACK's harness table is out of date.** The layer 4 row says "fake clock, folder and random interfaces"; HARNESS and the Parts table say four.
7. **Two terms for private storage.** 1.2 says app-private storage "holds exactly" five things; 1.1 puts the default folder "in the app's own data directory". The default folder's name is not given.
8. **"now" for display.** 0.1 defines it only for user actions and read passes. 10.4, 6.5 and 1.14 need the current clock for display refresh.
9. **3.10 details.** How `<now>` is written in the copy name, how "can be written" is tested, and what "restart the app" means while the lock is held are not said.

---

## Mutation coverage

Configs:
- Shipped: Store, Store_clones, Move, Undo, `WaypointTimer_untick`, `_switch`, `_ticks`, `_jumpsS`.
- `tA`, `t0`: 2 installs, 1 task, time 0–2, 1 start, 1 done-change, skew <<0,2>> and none; 103,195 states each.
- `t2t`: 2 installs, 2 tasks, time 0–1, 1 start, 1 done-change; 264,966 states.
- `tJ`: 1 install, jumps, 1 task, time 0–2, 2 starts, 1 done-change; 73,560 states.
- `tS`: 2 installs, 2 tasks, time 0, 2 starts, no done-changes; 549,009 states.
- `ticksNoEAR`: `_ticks` without `EndsAsRuled`.
- `move3`: 2 tasks, 3 days.

| Planted bug | Config | Result |
|---|---|---|
| t1 start ignores `E` | _untick / tJ, _jumpsS | pass (equivalent without jumps) / caught, NoOverlap |
| t2 switch without segment starts at old `run.start` (pre-change line) | _switch, _jumpsS | **survives** (nitpick 3) |
| t3 switch leaves out this edit's segment in `E` | _switch, _jumpsS | survives (equivalent) |
| t4 switch starts at now (REVIEW5 t55) | _switch / _jumpsS | pass / caught, NoOverlap |
| t5 `E` per task (REVIEW5 t74) | _switch, _untick / _jumpsS | pass / caught, NoOverlap |
| t6 rule 1 uses the earliest known tick (REVIEW5 t52) | tA / _ticks / ticksNoEAR | pass / caught, EndsAsRuled / caught, LearnEndsAtWinner |
| t6b rule 1 uses the earliest tick by another device | _ticks, ticksNoEAR | caught, LearnEndsAtWinner |
| t7 ticking any task ends the timer (REVIEW5 t78) | _switch / _untick, _ticks | caught, TickEndsOnlyOwn / pass (one task) |
| t8 correction ignored, ends at now | tA, t0, _untick, _switch, _ticks | **survives** (major 1) |
| t9 correction ends one unit late | tA, _untick, _switch | **survives** (major 1) |
| t10 rule 1 fires for a tick of another task | t2t / _ticks | caught, EndsAsRuled / pass (one task) |
| t11 `done` time from true time, not the device clock | tA, _ticks | caught, DoneTimes |
| t12 same, with the model's shadow field changed too | tA, _ticks | survives (`DoneTimes` compares two fields set together; REVIEW5 nitpick 8) |
| t13 rule 3 ends at own start | tA, t0 | caught, EndsAsRuled |
| t14 switch ends the old timer at its start | _switch | caught, EndsAsRuled |
| t15 rule 3 compares with the install's clock, not its run's stamp | t2t / tA, t0 | caught, OneTimer / pass |
| t16 rule 1 fires on any delivered done-value | _ticks / tA | caught, LearnEndsOnlyIfDone / pass |
| t17 un-tick also ends the timer | _untick | survives (equivalent: a timed task is never done) |
| t18 rule 3 ignores runs created by a switch | tS | caught, OneTimer |
| t19 stop ends at `max(now, E)` | _untick, tJ | survives (equivalent without jumps; T2b not claimed with jumps) |
| t20 switch keeps the old stamp (REVIEW5 t75) | tS, _switch | survives (not a product bug: 1.12 gives every edit a new stamp) |
| s1 stamp order compares `c` before `l` | Store / clones | caught, WriteWins / pass |
| s2 install id left out of the stamp | Store, clones | survives (equivalent for S1–S4: content breaks ties) |
| s3 `(L, C)` from the written field only | Store, clones | **survives** (minor 11) |
| s4 edit allowed with an unprocessed torn own line | Store, clones | survives (equivalent) |
| s5 R2 not kept between devices sharing an id | Store / clones | pass / pass (declared: S3 not claimed) |
| s6 equal stamps keep the first value | Store / clones | pass (no ties) / caught, CacheIsFold |
| s7 `c` reset when the clock equals `L` | Store / clones | caught, WriteWins / pass |
| m1 Move sets a start time | Move | caught, OfferSound |
| m2 offered only when the destination fits | Move | caught, OfferComplete |
| m3 blue ignores the task's length on the destination | Move | caught, BlueExact |
| m4 load skips done tasks with a start time | Move | caught, LoadCountsAll |
| m5 Move goes to the day after next | Move / move3 | **survives** at 2 days / caught, OfferSound (minor 12) |
| m6 offered only when the move fixes the source day | Move | caught, OfferComplete |
| m7 blue refused for long tasks | Move | caught, BlueExact |
| u1 every `place` change fills the slot | Undo | caught, OfferedAfterChange |
| u2 `len` treated like `place` | Undo | caught, OfferedAfterChange |
| u3 wrong value-to-day mapping | Undo | caught, OfferedAfterChange |
| u4 same-day change re-stamps the old slot | Undo | caught, UndoFresh |
| u5 `place` offer ignores `after` | Undo | caught, UndoFresh |
| u6 expiry keeps stale slots | Undo | survives (equivalent: a stale slot is never on offer) |
| u7 `before` kept from the previous slot | Undo | caught, UndoFresh |
| u8 Undo keeps the stamp | Undo | survives (equivalent in the model) |
| u9 same-stamp tie goes to the lower value | Undo | survives (equivalent for U1–U4) |

In total 44 planted bugs. Real survivors: t8 and t9 (major 1), s3 (minor 11), m5 at the shipped size (minor 12), t2 (nitpick 3).

---

## REVIEW5.md status

| # | Status | Reason |
|---|---|---|
| B1 absent log ends the timer | Fixed | 1.7: a missing log is ignored, a failed resume test re-reads, nothing leaves the cache. Narrow residual through a 1.9 rebuild: minor 1. |
| J1 card contents, steps, texts | Fixed | 10.7 gives card contents, `HH:MM`, the length text, the step text and the task view. Leftovers: minors 7, 8, 9, 10. |
| Minor 1 which tick ends the timer | Fixed | `_ticks` plus `LearnEndsAtWinner`; t6 and t6b are caught. |
| Minor 2 `max(now, E)` on switch under jumps | Fixed | `_jumpsS` catches t4 and t5. The model's `Switch` now matches 6.1. |
| Minor 3 local action on another task | Fixed | `TickEndsOnlyOwn` catches t7 in `_switch`. |
| Minor 4 M2 row and the last day | Fixed | The row names all three exceptions. |
| Minor 5 step 1 dead control | Fixed | 0.6: numbers are equal only when written with the same characters. |
| Minor 6 budget out of range | Fixed | 3.9 clamps to 0–1440. |
| Minor 7 step 5 on a missing own log | Fixed | "Creating the file if it does not exist". |
| Minor 8 unpaired surrogate | Fixed | 0.3 drops it when text enters the app. |
| Minor 9 rebuild against an unreadable log | Fixed | 1.9 says "with a cache error too"; 1.10 lists opening and creating the own log. Small leftover: nitpick 5. |
| Minor 10 reachable days | Fixed | 10.2 limits the range; 0.1 clamps today. |
| Minor 11 display rule inside known limits | Fixed | Now rule 1.14; 10.2 refers to it. |
| Minor 12 id direction after "descending" | Fixed | 0.3: "then id" is always ascending. |
| Minor 13 3.10 summary in "Folder unavailable" | Fixed | The cache is kept and the paragraph says what does not reach other installs. New gap: minor 5. |
| Minor 14 one failed read locks editing | Fixed | An unreadable foreign log is left for the next pass. An own-log failure still locks for up to 30 seconds, as 1.10 states. |
| Minor 15 re-reading all bytes | Fixed (documented) | Now a known limit with a size estimate. The cost itself is unchanged. |
| Minor 16 Undo model label only | Fixed | `Fills` and `DayOf` model the day comparison; u1–u3 are caught. The two unmodelled points are declared. Leftover: minor 3. |
| Minor 17 HARNESS replay of WaypointUndo | Fixed | The adapter mapping is stated and matches the model. |
| Minor 18 three interfaces | Fixed | Four interfaces in HARNESS and STACK. One stale row: nitpick 6. |
| Minor 19 N after a rebuild inside a pass | Fixed | 1.7 no longer rebuilds; a rebuild is always its own pass. |
| Nitpick 1 TTrace files | Fixed | Gone. |
| Nitpick 2 stale comment in WaypointStore | Fixed | |
| Nitpick 3 2.6 cross-reference | Fixed | Lists 6.3 rule 1 and 7.5. |
| Nitpick 4 day total / day line | Fixed | 10.2 says they are the same. |
| Nitpick 5 redundant "including the one written by this edit" | Not fixed | t3 confirms it is redundant. Harmless. |
| Nitpick 6 "each action is one edit" against 3.10 and "Still working" | Not fixed | |
| Nitpick 7 snooze can attach to a later run | Not fixed | |
| Nitpick 8 `DoneTimes` tautology | Not fixed | t12 survives. |
| Nitpick 9 "1 damaged lines" | Fixed | Singular form added. |
| Nitpick 10 random bytes when no segment is written | Not fixed | |
| Nitpick 11 White_Space in STACK | Fixed | |
| Nitpick 12 undo slot on a failed step 6 | Fixed | Stated; it creates minor 2. |
| Nitpick 13 `c` restart unchecked | Not fixed | |

Verdict: 0 blockers, 1 majors, 14 minors, 9 nitpicks
