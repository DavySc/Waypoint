# Waypoint spec: thirteenth adversarial review

No blockers, no majors, 5 minors, 7 nitpicks. REVIEW12's blocker and both its minors are fixed. The limit on lost own lines now disclaims the right guarantees, and I found no guarantee outside S3 and T1–T7 that fails after it (S1, S4, S5, M1–M4, U1–U4 walked through; S2 has a wording problem that is not specific to the limit, minor 3). What is left: one false sentence inside the limit, one way of getting into the limit that its wording does not name, and three smaller items.

Nothing in `/home/user/erga-spec/` was modified. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review13/`: `base/` (copies and rerun outputs), `cfgs/` (my four timer configs), `m/<name>/` (one folder per mutant with TLC output), `scripts/` (`mut.py`, `m1.py`, `m2.py`, `runall.sh`).

## Reproduction of section 11

| Row | Result |
|---|---|
| WaypointStore | 1,307,648 distinct, pass. Reproduced. |
| WaypointStore_clones | 152,580, pass. Reproduced. |
| WaypointStore_careless | `WriteWins` (S3) violated. Reproduced. |
| WaypointStore_wallclock | `WriteWins` (S3) violated. Reproduced. |
| WaypointMove | 27,000, pass. Reproduced. |
| WaypointMove_3days | 1,764, pass. Reproduced. |
| WaypointMove_sourceonly | `BlueIsSafe` (M4) violated. Reproduced. |
| WaypointUndo | 10,440, pass. Reproduced. |
| WaypointTimer_untick | 51,059, pass. Reproduced. |
| WaypointTimer_switch | 190,178, pass. Reproduced. |
| WaypointTimer_ticks | 1,305,239, pass. Reproduced. |
| WaypointTimer_twotasks | 29,915, pass. Reproduced. |
| WaypointTimer_jumpsS | 3,743,211, pass. Reproduced. |
| WaypointTimer_jumpsR | 34,209, pass. Reproduced. |
| WaypointTimer_jumpsD | 613,341, pass. Reproduced. |
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Constants in each `.cfg` match the table (one omission in the `_3dev` row, nitpick 6). |

- TLC reports version 2026.12.06, as section 11 says.
- Every "checked" row has its property in at least one `.cfg`.
- The reworded sentence on the changed `Switch` line is now correct: `Switch` needs two tasks, and without a backward clock jump both versions of the line give the same start. Of the configs with jumps, only `_jumpsS` and `_jumpsD` have two tasks.

---

## BLOCKER

None.

How I judged the limit on lost own lines, as asked:

- Ways a line an install wrote can be missing from its cache at a later edit:
  - never applied, still readable in the own log: 1.12 step 2 refuses the edit;
  - never applied, sitting in an own-id copy (`.from-` or conflict copy): the startup pass reads own-id logs before anything else, and an unreadable one puts the app in "Folder unavailable";
  - never applied and unreadable: second case of the limit;
  - applied, then the cache rebuilt without it: first case of the limit;
  - a failed cache transaction: `pos` rolls back with it, or 1.9 rebuilds and reads the line;
  - a folder change there and back: the newer own lines arrive as a `.from-` own-id log and are read at startup;
  - the cache put back to an older copy: not named by the limit (minor 2).
- Guarantees outside S3 and T1–T7 after the limit:
  - S1, S4, S5: unaffected; a reused stamp with a different value is settled by the value bytes on every install.
  - M rows: local and momentary, unaffected.
  - U1: holds even with a reused stamp, because 7.2 also compares the value. I tried a lost `len` line coming back with the same stamp and a smaller, greater and equal value.
  - U2, U3: hold, since a new edit's stamp is always above every entry in the writer's own cache.
  - U4: unaffected.
- Other installs: I found nothing beyond T6 that breaks for an install that only reads the affected install's lines.

---

## MAJOR

None.

---

## MINOR

**1. "Measured minutes are not inflated" is false after the limit; T7 is disclaimed "for that install" although it is a per-task guarantee. [read]**

- Rules: section 1 limit on lost own lines, last sentence; 6.2; 6.4; row T7; HARNESS layer 4.
- Sentence: "Measured minutes are not inflated, since 6.4 takes the union." The union only prevents double counting of overlap. It does not help when a lost Stop line brings a stopped timer back.
- Scenario:
  1. 9:00, A starts a timer on X (line S). 9:30, the user stops it (line P: segment 9:00–9:30, `run = null`). Both are applied and reach B.
  2. A's own log is cut back to before P and A's cache is rebuilt (first case of the limit).
  3. 10:30, A starts. Its cache holds S only, so its run is on X since 9:00. No rule of 6.3 fires. The card shows a running timer.
  4. 11:00, the user taps Stop. A writes a segment 9:00–11:00.
  5. Measured minutes of X are 120 on every install (union of 9:00–9:30 and 9:00–11:00). No timer ran between 9:30 and 10:30.
- T7 ("measured minutes of a task never exceed the time a timer really ran on it") is false for X. SPEC says T1–T7 are "not claimed for that install", but T7 is about a task, not an install. HARNESS layer 4 repeats "S3 and T1–T7 not for an install…", so two harness authors can scope the T7 assertion differently and one gets a false failure on step 5.
- Why MINOR and not BLOCKER: the sentence is not a table row and T7 is disclaimed in spirit. REVIEW10–12 each repeated the sentence as true.
- Fix: delete the sentence or say what is true (overlap is not double counted; a timer whose Stop line was lost runs on and can record time it did not run). Disclaim T7 for tasks that install timed, in SPEC and HARNESS.

**2. The limit names "once its cache is rebuilt" as the only way an applied own line leaves the cache; a cache put back to an older copy does the same without a rebuild. [read]**

- Rules: section 1 limit on lost own lines, first two sentences; 1.2 (the default folder is inside app-private storage); the [assumed] paragraph ("cloned or restored app data"); rows S3, T3.
- Sentence: "If lines this install made can no longer be read from any log in the folder (…), the install no longer knows those lines once its cache is rebuilt." Then: "In both cases it goes on without those lines."
- Scenario with one fault: on Windows the folder is the default `logs` in app-private storage, shared by the sync tool. App-private storage is restored from a backup taken at 9:10 (install id, cache and own log all go back together). The Stop line P of minor 1 is on B but no longer on A. No cache rebuild happens, so neither of the "both cases" applies as written. A goes on, stops the revived timer at 11:00, and when the sync tool brings P back (as a conflict copy), A holds two overlapping segments of its own. T3 and S3 are false outside the letter of the limit.
- Two readings: (A) this is the limit; the rebuild clause is only an example. (B) this is the shared-id limit, because [assumed] files "restored app data" under two devices with one id. Under B, T6 for the installs that read its lines is not disclaimed, and "two devices" does not fit one device at two times.
- HARNESS injects "the cache is deleted" but no cache rollback, so no check can fail; that is why I did not take BLOCKER. It is the same family as the blockers of reviews 10–12, and I was not fully sure. I took MINOR because the limit's opening condition is met and its consequences and disclaimers are the right ones; only the trigger clause is narrow.
- Fix: "once its cache is rebuilt or put back to an older state (restored app data)".

**3. S2 says "every line the install has read"; after a rebuild with a foreign log missing it is false as written, and HARNESS asserts it without exclusion. [read]**

- Rules: rows S1, S2; 1.9; section 1 limit on logs that disappear; HARNESS layer 4.
- S1 says "the lines read since it was last empty". S2 says "`(L, C)` is at least the `(l, c)` of every line the install has read".
- Scenario: B reads a line of A with `l` = 100 (A's clock is ahead); B's `L` is 100. A's log vanishes from B's folder; B's cache is deleted and rebuilt. B's `L` is now its own greatest, say 20, which is below a line B has read.
- Two readings: "has read" since the cache was last empty (true), or ever (false). The model cannot tell them apart: `read[d]` only grows and there is no cache deletion.
- HARNESS layer 4 injects both faults ("a log vanishes", "the cache is deleted") and asserts S2 after every step; its exclusions name S3 and T1–T7 only.
- The same wording is in T6 ("has read every other install's latest `run`"); there the section 6 limit on a cache rebuild and the HARNESS exclusion carry it.
- Fix: "every line it has read since its cache was last empty".

**4. What an open panel, task view or note does when the user goes to another day or view is not said, and HARNESS layer 3 now drives exactly that. [read]**

- Rules: 5.3, 5.6, 8.5, 10.2, 10.7, 0.7; HARNESS layer 3 (changed this round).
- SPEC gives closing rules only: the panel "closes when no task is offered any more"; the task view closes when its task stops being visible; the note closes after a tap or when 8.4 gives no note; and there are user controls to close each. 0.7 treats "going to another view or day" as an action that can happen while a task-view field is dirty.
- Scenario: Monday and Tuesday are both over. The user opens Monday's panel and taps "next day".
  - Reading A (only the listed reasons close it): the panel stays and lists Monday's offers; Move writes `day` = Tuesday.
  - Reading B (the panel is the list of offers of the day shown): it now lists Tuesday's offers; Move writes `day` = Wednesday.
  - Reading C: navigation closes it.
  - A and B give different log lines for the same taps.
- Same question for the task view: if navigation closes it, a dirty create-step input is discarded ("the task view closes … by the user"); if not, it stays dirty.
- This was REVIEW9 nitpick 8 and was never answered. It is a minor now because HARNESS layer 3 generates "navigation (10.2, 10.7: another day or view, opening and closing a task view, the panel and a note)" and compares all visible state after every step, so the reference model and the core must each pick a reading.

**5. U2 "touches no other field" is checked for values only. [TLC]**

- Rules: 7.3; row U2; `UndoRestores` in `WaypointUndo.tla`.
- Mutant `uP2`: Undo also re-stamps every other field of the task (a rewrite of the same value under a new stamp). It passes `WaypointUndo` (10,764 states against 10,440).
- `UndoRestores` constrains `val'` and the offer for the undone field. It says nothing about `ver'` or `slot'` of other fields.
- In the product such a rewrite takes away the other field's Undo offer and can beat a concurrent edit of that field from another device. It needs an implementation that skips both 7.3 and 1.12 step 1, which is why this is a minor.
- Fix: add `ver' = [ver EXCEPT ![t][f] = @ + 1]` to `UndoRestores`.

---

## NITPICK

1. **The conditional in `Switch` is still dead** (REVIEW12 nitpick 2). No `.tla` file changed; both branches give `Max(Wall(d), LastEnd(d))`.
2. **The limit's parentheses are still incomplete** (REVIEW12 nitpick 3). They omit a line completed by the repair of 1.8, and a step 6 failure. They also name only "its own log", although after a folder change there and back some of the install's lines live only in a `.from-` own-id copy. The main clause ("any log in the folder") covers all of these.
3. **"The control it used" when the action used no control** (REVIEW12 nitpick 4). Unchanged.
4. **Discard principle against create-task inputs** (REVIEW12 nitpick 5). Unchanged; the list after the colon resolves it.
5. **HARNESS layer 3: "The fake folder is also made to fail an edit at 1.12 step 2, 3 or 5".** Step 3 is the stamp limit, not a folder failure. It can only be reached by planting a line with `c` = 2^53 − 1 and `l` at or above the clock; the sentence should say so.
6. **Section 11, `_3dev` row.** It lists "T2, T2b, T4, T5, T6"; the `.cfg` also has `PlainExact` (T4b), which can fail there. The table understates.
7. **HARNESS excludes S3 more widely than SPEC** (REVIEW12 nitpick 6). Unchanged and harmless.

---

## Mutation coverage

Configs: the shipped small ones, plus mine in `cfgs/` (the base model passes all four):
- `tA`: 2 installs (skew 0, 2), 1 task, time 0–2, 1 start, 1 done-change; 103,195 states.
- `tB`: as `tA` with 2 tasks, time 0–1, no done-change; 9,378 states.
- `tD`: 2 installs (skew 0, 2), 1 task, time 0–1, 1 start, 2 done-changes; 180,306 states.
- `tJ1`: 1 install, jumps, 1 task, time 0–1, 2 starts; 5,241 states.

All four of my configs carry the full property list of `_untick` (jump config without the no-jump invariants).

| Planted bug | Config | Result |
|---|---|---|
| sa stamp computed from every field except the one being written | Store | caught, StampFresh |
| sb a line whose `l` is ahead of the reader's clock is not applied | Store, clones | caught, CacheIsFold |
| sd foreign lines are not read until the install has made an edit | Store, clones | caught, Converges |
| mP1 blue destination test ignores what is already on the next day | Move, 3days | caught, BlueExact |
| mP2 offers made when the next day is over, not this one | Move, 3days | caught, OfferComplete |
| mP3 only the longest task of the day is offered | Move, 3days | caught, OfferComplete |
| uP1 offer when the field's value is at least the slot's `after` | Undo | caught, UndoFresh |
| uP2 Undo re-stamps the task's other fields | Undo | **survives** (minor 5) |
| uP3 the `place` offer tests the stamp of `len` | Undo | caught, OfferedAfterChange |
| tP1 a task already ticked can be ticked again (new `done` time) | tA, tD, _untick, _twotasks | survives (no T row; in the product a tick on a done task is an un-tick, 3.4) |
| tP2 a local tick ends the timer but writes no segment | tA, _untick, _twotasks | caught, Exact |
| tP3 rule 3 skipped when the other run starts at the same clock value as this one | tA, _jumpsR / tB | caught, OneTimer / pass (the two clocks never read the same there) |
| tP4 a correction of under two units writes no segment | tA, _untick, _twotasks / tJ1 | caught, Exact / pass (T4 not claimed with jumps) |
| tP6 rule 3 ends at now when the other run is on the same task | tA, tB / _jumpsR | caught, EndsAsRuled / pass (T2b not claimed with jumps) |
| tP7 `E` ignores segments written by a plain Stop | tJ1, _jumpsR, _jumpsD / _untick | caught, NoOverlap / pass (equivalent without jumps) |
| tP9 a start does not raise the stamp counter, so the next "off" reuses the start's stamp | tA, tB, tJ1, _untick, _twotasks, _jumpsR | survives (stamps are a counter in the timer model and values are delivered in order; fresh stamps are S3's job, caught in the store model by `StampFresh`) |
| tP10 rule 3 fires only for a run on another task | tA, tB, _jumpsR | caught, OneTimer |
| tP11 rule 1 ends at least one unit after the timer's start | tA, tD, _ticks / _jumpsD | caught, EndsAsRuled / pass (T2b not claimed with jumps) |

In total 18 planted bugs, all different from those in REVIEW3–12 (the completion of the "`E` ignores segments written by …" family with plain Stop is new). One survivor touches a guarantee row (uP2, minor 5). The other two survivors change nothing a row speaks about.

---

## REVIEW12.md status

| # | Status | Reason |
|---|---|---|
| Blocker 1: T6 false after the limit on lost own lines | Fixed | The limit now says a lost `run` write "can outrank its later ones on other installs, so that two timers keep running" and disclaims "S3 and the timer guarantees T1–T7 … for that install, nor T6 for the installs that read its lines". The new paragraph under the T table repeats it for every row. HARNESS layer 4 excludes S3 and T1–T7 for the install and T6 for the whole run. The REVIEW12 scenario and its pinned-`L` variant are inside. Leftovers: minors 1 and 2 here. |
| Minor 1: a commit can re-target the Undo control | Fixed | 0.7: an Undo control "counts as still shown only if it offers the same change as before the commit (the same slot `stamp`)". In the REVIEW12 scenario the commit refills the slot with a new stamp, so the tap is not carried out; one line, the task shows 60. I checked the other Undo lines (`place`, `deleted`): a commit never writes those fields, so their slot stamps cannot change. |
| Minor 2: HARNESS drives no navigation and no stopped edits for 0.7 | Fixed, with a new gap | Layer 3 now generates navigation, opening and closing of task view, panel and note, and edits that stop at 1.12 step 2, 3 or 5. The four rules REVIEW12 listed are now driven. What the generator needs and SPEC does not give: minor 4. Wording of "step 3": nitpick 5. |
| Nitpick 1: stale sentence in section 11 | Fixed | Now "among the configs run before the change is `_jumpsS` alone; `_jumpsS` was run again, and `_jumpsD` was first run, on the changed model". |
| Nitpick 2: dead conditional in `Switch` | Not fixed | No `.tla` file changed (nitpick 1). |
| Nitpick 3: the limit's parenthesis omits two ways | Not fixed | Text unchanged (nitpick 2). |
| Nitpick 4: "the control it used" without a control | Not fixed | Text unchanged (nitpick 3). |
| Nitpick 5: discard principle against create-task inputs | Not fixed | Text unchanged (nitpick 4). |
| Nitpick 6: HARNESS excludes S3 more widely than SPEC | Not fixed | Unchanged and harmless (nitpick 7). |

Verdict: 0 blockers, 0 majors, 5 minors, 7 nitpicks
