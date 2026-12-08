# Waypoint spec: nineteenth adversarial review

1 blocker, 0 majors, 3 minors, 12 nitpicks (9 carried over unchanged, 3 new).

- The blocker is the sentence added to row U2 this round ("An Undo on offer can be taken"). It is false in SPEC.md in three concrete scenarios, one of them with no fault at all.
- REVIEW18's minors 1 and 2 are fixed. Minor 3 is only partly fixed: the new invariant `UndoLive` does not catch an Undo that is enabled and does nothing.
- I found no scenario that breaks any other guarantee row (S, M, T, U1, U3, U4) outside its stated exceptions and known limits.

Nothing in `/home/user/erga-spec/` was modified and no trace files were left there. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review19/`:
- `/tmp/claude-0/s/749414063744/scratchpad/review19/base/`: copies of the models and configs, rerun outputs `out-<config>.txt`, and the round 13–15 timer configs (`tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS`)
- `/tmp/claude-0/s/749414063744/scratchpad/review19/m/<name>/`: one folder per mutant with its TLC output
- `/tmp/claude-0/s/749414063744/scratchpad/review19/mU.out`, `/tmp/claude-0/s/749414063744/scratchpad/review19/mSM.out`, `/tmp/claude-0/s/749414063744/scratchpad/review19/mT.out`: mutation summaries
- `/tmp/claude-0/s/749414063744/scratchpad/review19/probe/`: the strengthened `UndoLive` and `OfferComplete` probes
- `/tmp/claude-0/s/749414063744/scratchpad/review19/scripts/`: `mut.py`, `mU.py`, `mSM.py`, `mT.py`
- `/tmp/claude-0/s/749414063744/scratchpad/review19/runsh/`: a copy of `run.sh` run on a failing and a passing config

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
| WaypointUndo_2tasks | 160,000, pass, with `UndoLive`. Reproduced. |
| WaypointUndo | 10,440, pass, with `UndoLive`. Reproduced. |
| WaypointTimer_untick | 51,059, pass. Reproduced. |
| WaypointTimer_switch | 190,178, pass. Reproduced. |
| WaypointTimer_ticks | 1,305,239, pass. Reproduced. |
| WaypointTimer_twotasks | 29,915, pass. Reproduced. |
| WaypointTimer_jumpsS | 3,743,211, pass. Reproduced. |
| WaypointTimer_jumpsR | 34,209, pass. Reproduced. |
| WaypointTimer_jumpsD | 613,341, pass. Reproduced. |
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Constants, skew, `Jumps`, constraints and property lists in each `.cfg` match the table rows. |

- Every "checked" row has its property in at least one `.cfg`. T7 (`NoDoubleCount`) is only in `_noskew`, as the table says.
- `UndoLive` is listed in both Undo configs and the state counts are unchanged, as the brief says.
- `diff SPEC.before-r18.md SPEC.md` shows exactly the changes the brief names. `diff WaypointUndo.before-r18.tla WaypointUndo.tla` shows only the new invariant.
- `run.sh` on a copy: a failing config (`WaypointMove_sourceonly`) and a passing one left no trace files and no `waypoint-tlc-*` folder under `$TMPDIR`.

---

## BLOCKER

**1. Row U2's new sentence, "An Undo on offer can be taken", is false in SPEC.md. [read]**

- Rules: row U2 (new sentence), 7.2, 7.5, 1.10, 1.12 steps 2 and 3, section 3 opening paragraph, HARNESS layer 4, `UndoLive`.
- The row's only stated exception is "(in the model: unless its write limit is reached)". "On offer" is defined by 7.2 alone ("Nothing else is tested").
- Scenario A, no fault:
  1. Tasks A and B are visible. The user deletes A (stamp s1). The slot for A's `deleted` is filled and "Deleted A · Undo" is shown.
  2. The user deletes B (stamp s2 > s1). By 7.2 both Undos are on offer.
  3. 7.5 shows "one line … for the delete on offer with the greatest slot stamp": "Deleted B · Undo". There is no control for A's Undo. It is on offer and cannot be taken.
  - The same holds for two tasks moved off one day ("only the one with the greatest slot stamp"), and for a `len` change followed by deleting the task ("only while the task is visible").
- Scenario B, one fault:
  1. The user changes `len` from 30 to 45. The offer is shown.
  2. A read pass cannot list the folder, and the app enters "Folder unavailable" mode.
  3. 1.10: "every control that would make an edit is disabled". The mode empties no slot and changes no cache entry, so 7.2 still holds. The Undo is on offer and cannot be taken.
- Scenario C:
  1. The sync tool replaces the own log behind the app.
  2. The user taps "Undo". 1.12 step 2 stops, and section 3 says "the action has no effect of any kind". The offer stays and the Undo was not taken. Step 3 (stamp limit) gives the same result.
- Other rows name such exceptions (U3: "without a failure in step 5 or 6"; T1: "that can make edits"). U2 names none.
- HARNESS layer 4 injects "the folder is unavailable" and asserts U2 "after every step". It lists exceptions for U3 only. An implementer of the harness must either get failures in scenario B or guess the exception.
- The "checked" tag is overstated in the same place. In `WaypointUndo_2tasks` two tasks are `Offered` for `place` at once and `UndoLive` requires both to be enabled; the "only the greatest slot stamp" rule of 7.5 is not in the model. The "Not in `WaypointUndo`" list in section 11 does not declare that.
- Why BLOCKER: the class definition is "a stated guarantee is false", and scenario A needs no fault. No data is lost and no two installs disagree. The fix is a rewording.
- Fix: say "An Undo that is shown (7.5) and enabled acts when its control is used, unless 1.12 stops at step 2 or 3 or fails in step 5 or 6", add 7.5 to the "Not in `WaypointUndo`" list, and give HARNESS layer 4 the same exceptions.

What I tried against the changed rules and the walk list without finding a break:

- **S3 and T1 with the 1.9 change.** A rebuild that waits for the next attempt still reads the own-id logs first, and 6.3 is evaluated in the pass that ends the mode.
- **3.10 with a partly unreadable log, a failed copy and a retry, and three legs there and back.** Every readable line reaches `F`. A cut-off copy under the own log's name is repaired at start, and the full log arrives as a `.from-` copy.
- **`F` as another spelling of the folder in use.** Every copy is skipped as identical; the only effect is a restart.
- **A `run` whose `task` is not a task id.** Rule 2 of 6.3 ends it on the owning install; rule 3 on other installs looks only at stamp and `start`. No card, running card or timer display exists for it.
- **A first run with stale app-private data.** The cache is deleted because it records another id; the old own log in the default folder is read as a foreign log; its run can never end this install's timer, because every new start gets a greater stamp.
- **T6 with ties, U1/U3/U4 across a cache deleted in the mode.** Slots stay in memory; after the rebuild the same stamps and values come back, so the same offers come back.

---

## MAJOR

None.

I looked for a main-path sentence with two readings in each changed rule (1.9, 2.4, 3.10 steps 1 and 2, 10.1, U2). Apart from the blocker, what I found are edge cases, listed under MINOR and NITPICK. A first-run walk (create, start, stop, tick, delete, edit length, join a second device through 3.10) gives one byte sequence per step.

---

## MINOR

**1. An action that is enabled and does nothing passes every Undo and Move property (REVIEW18 minor 3 only partly fixed). [TLC]**

- Rules: U2, M3, M4; `UndoLive`, `UndoRestores`, `OfferComplete`, `MoveHelps`, `BlueIsSafe`.
- `UndoLive` is `(Offered /\ ver < MaxVer) => ENABLED Undo(t, f)`. TLC counts a step that changes nothing as enabling the action. `UndoRestores` has the form `[][…]_vars`, which accepts every step that changes nothing.
- Planted bugs that pass both shipped Undo configs with the base state counts (10,440 and 160,000):
  - `uUndoLenStutter`: for `len` the Undo guard holds and the action leaves every variable unchanged.
  - `uUndoAllStutter`: Undo never changes anything.
- This is the app behaviour REVIEW18 described for `uUndoLenDead` ("the offer is shown and the tap does nothing"), written as a no-op in place of a false guard. The comment on `UndoLive` in the model says "Without this, UndoRestores would hold for an Undo that never acts"; with it, it still does.
- The Move model has the same gap. `mMoveLen2Stutter` (the Move button does nothing for a task of length 2) passes `WaypointMove` (27,000) and `WaypointMove_3days` (1,764).
  - App behaviour: the user taps a blue Move on a 2-minute task; nothing moves and the day is still over.
  - M3 ("Every offered move makes the over day less over") and M4 ("Right after a blue move, neither day is over") are false for it.
- Probe: with `ENABLED <<Undo(t, f)>>_vars` in `UndoLive` and `ENABLED <<Move(t)>>_task` in `OfferComplete`, the base models pass all four configs with unchanged counts, and both mutants fail (`UndoLive`, `OfferComplete`).
- Why MINOR and not MAJOR: for the shipped models the claims are verified, because the real `Undo` and `Move` always change a variable. The defect is that the checks cannot see this family of bugs.
- Fix: the two angle-bracket forms above.

**2. HARNESS gives the folder interface a `copy` operation; 3.10 step 2 now needs "read whole, then write". [read]**

- Rules: 3.10 step 2 (new sentence), HARNESS layer 1, STACK "What goes where".
- SPEC: "A log … that cannot be read to its end is left out, and nothing of it is written to `F` (a log is read whole before its copy is written)".
- HARNESS layer 1: the folder is passed in as "list, create, test for writing, read, append, flush, copy".
- STACK: "No rule of `SPEC.md` is implemented in an interface."
- Two readings for the implementer:
  - A: the core reads the log through `read` and writes it through create and append. The new rule is in the core and layer 4 tests it.
  - B: the core calls `copy`. What a source that fails half-way leaves in `F` is then decided by each platform's `copy` (a streaming copy leaves the partial file, which is reading B of REVIEW18 minor 2). The harness fake cannot show it.
- Result under B: the cut-off own log in `F` that the new sentence was written to exclude, differing between Windows and Android.
- Fix: remove `copy` from the interface list, or say in HARNESS that 3.10 is implemented with `read` and append only.

**3. 10.1: a first run "uses" the default folder but is not told to store its path. [read]**

- Rules: 10.1 (new sentence), 1.1, 3.10 step 1 (new parenthesis).
- Sentences: "At first run the app generates the install id (1.2) and uses the default folder (1.1)"; "A start that finds an install id and no folder path … uses the default folder too and stores its path"; "A start that finds no install id is a first run, whatever else is stored."
- Storing is named only for the second case. For a first run that finds a stale path `X` (the case the new sentence adds):
  - A: the first run replaces the stored path by the default. Every later start uses the default folder.
  - B: the first run uses the default folder and leaves `X` stored. The next start finds an id and a path, and uses `X`.
- Result: from the second start on, the two implementations work in different folders and show different tasks.
- The same gap is visible in a clean first session. 3.10 step 1 compares `F` with "the stored path". If the user picks the default folder's own path:
  - A: nothing is done.
  - B: nothing is stored yet, so the app goes on, skips every copy as identical, and restarts (view reset, undo slots emptied).
- Why MINOR: the first case needs damaged app-private storage, and the second costs only a restart.
- Fix: "At first run the app generates the install id, stores the default folder's path (replacing any stored path) and uses it".

---

## NITPICK

1. **The conditional in `Switch` is still dead** (REVIEW18 nitpick 1). Model unchanged.
2. **The limit's parentheses are still incomplete** (REVIEW18 nitpick 2). Text unchanged.
3. **"The control it used" when the action used no control** (REVIEW18 nitpick 3). Unchanged.
4. **Discard principle against create-task inputs** (REVIEW18 nitpick 4). Unchanged.
5. **HARNESS excludes S3 more widely than SPEC** (REVIEW18 nitpick 5). Unchanged and harmless.
6. **The `[assumed]` paragraph cites wording 1.7 does not have** (REVIEW18 nitpick 6). Unchanged.
7. **The first-take conjunct in `WriteWins` changes nothing for the correct model** (REVIEW18 nitpick 7). Unchanged and harmless.
8. **1.9 "run at once" for an error met inside a user action, beside 0.1's "none starts while another is in progress"** (second half of REVIEW18 nitpick 11). Unchanged.
9. **The timer model gives a local tick two stamps** (REVIEW18 nitpick 12). Model unchanged and still not declared in section 11.
10. **1.10's list of ways an attempt stops omits a cache error (new).** The list is "(the default folder cannot be created, the repair fails, the folder cannot be listed, the pass stops at an own-id log)". It is followed by "Otherwise … the mode ends before the pass's last step". A pass ended by a cache error (1.9: "a pass without its last step") is not in the list, so "Otherwise" formally applies to a pass that has no last step. The new 1.9 sentence only makes sense if the mode stays, and a careful reader takes it so.
11. **1.9 "the first read pass after the cache was deleted", in the mode (new).** The cache is deleted in the mode. The next attempt stops because the folder cannot be listed, or its pass stops at an own-id log. The pass that later does the rebuilding is not "the first read pass after". A cache error in it then means "delete and wait again" by the parenthesis, or "show 'Cannot open local data' and exit" by "the read pass that rebuilds it". It needs three faults.
12. **A deleted cache shown for up to 30 seconds (new).** With the rebuild now waiting, 1.10's "the cache is shown as it is" means an empty app under the banner. 10.7 closes a task view whose task stops being visible "after that edit or read pass". When the cache was found unreadable at a display refresh there is neither, so the text does not say when the open task view, the panel or an opened note close.

---

## Mutation coverage

Configs: the shipped small ones, and for the timer also the round 13–15 configs (`tA`, `tB`, `tD`, `tE2`: 2 installs, second clock 2 ahead; `t0N`: equal clocks; `tJ1`, `tJS`: one install with jumping clocks). The base models pass all of them. "T small" means `_untick`, `_switch`, `_twotasks`, `_ticks`, `_jumpsR`, `_jumpsD`, `tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS`.

| Planted bug | Config | Result |
|---|---|---|
| uUndoLenStutter: Undo of `len` is enabled and changes nothing | Undo, 2tasks | **survives**, base state counts (minor 1) |
| uUndoAllStutter: Undo never changes anything | Undo, 2tasks | **survives**, base state counts (minor 1) |
| uUndoSameStamp: Undo writes without a new stamp | Undo, 2tasks | caught, UndoRestores |
| uSlotOldStamp: the slot remembers the stamp before the change | Undo, 2tasks | caught, OfferedAfterChange |
| uOfferStampOnly: the offer test ignores the value | Undo, 2tasks | caught, UndoFresh |
| uOfferValueOnly: the offer test ignores the stamp | Undo, 2tasks | caught, UndoFresh |
| uExpireKeepsPlace: closing the app keeps `place` slots | Undo, 2tasks | caught, ExpireClears |
| uFillsOneWay: a move fills the slot in one direction only | Undo, 2tasks | caught, OfferedAfterChange |
| uKeepOldestBefore: a second change keeps the first change's `before` | Undo, 2tasks | caught, UndoFresh |
| uUndoLeavesSlot: Undo does not empty the slot | Undo, 2tasks | caught, UndoRestores |
| mBlueIgnoresDestLoad: blue tests the next day's budget without its load | Move, 3days | caught, BlueExact |
| mOverIgnoresDone: the offer test leaves done tasks out of the load | Move, 3days | caught, OfferComplete |
| mBlueEither: blue when either day fits | Move, 3days | caught, BlueExact |
| mMoveUnticksOthers: Move un-ticks the other tasks | Move, 3days | caught, OfferSound |
| mMoveLen2Stutter: Move does nothing for a task of length 2 | Move, 3days | **survives**, base state counts (minor 1) |
| sStampNoIncrement: `C` is reused, not `C + 1` | Store, clones | caught, StampFresh |
| sMaxLCByLOnly: `(L, C)` taken from the entry with the greatest `l`, ignoring `c` | Store / clones | caught, ClockCovers / pass (one field: equivalent) |
| sNoR2: foreign lines may be read between append and apply | Store / clones | caught, WriteWins / pass (S3 not claimed there) |
| sNoR1: an edit is allowed before the own log is applied | Store / clones | caught, WriteWins / pass (S3 not claimed there) |
| sApplyKeepsOwn: an entry is not replaced by another id's line with the same `l` | Store / clones | caught, CacheIsFold / pass (one id: equivalent) |
| sRereadReverts: an own line read again overwrites the entry | Store, clones | caught, CacheIsFold |
| sValueBeforeId: ties are broken by value before id | Store, clones | survives. `Fold` uses the same `Less`, so any total order passes. No S row fixes the order; HARNESS layer 6 golden files do. |
| tStartOnDone: a timer may start on a task known to be done | T small | caught, RunningNotDone (`_untick`, `_switch`, `_twotasks`, `_ticks`, `_jumpsD`, `tA`, `tD`, `tE2`) |
| tLearnEndsAtNow: rule 1 ends at now, not at the `done` time | T small | caught, EndsAsRuled (`_ticks`, `tA`, `tD`, `tE2`); passes the jump configs, where T2b is not claimed |
| tSeeEndsAtNow: rule 3 ends at now, not at the other `start` | T small | caught, EndsAsRuled (`_ticks`, `tA`, `tB`, `tD`, `tE2`, `t0N`) |
| tCorrectAnyM: a correction beyond the elapsed time is accepted | T small | caught, EndsAsRuled or CorrectEndsAtM (all but `_jumpsR`, `_jumpsD`, which do not list them) |
| tSwitchKeepsStart: after a switch the new run keeps the old start | T small | caught, NoOverlap (`_switch`, `_twotasks`, `_jumpsD`, `tJS`) |
| tSeeTieBothEnd: on equal stamps both installs end | T small | caught, EndsAsRuled (`_ticks`, `tA`, `tB`, `tD`, `tE2`, `t0N`) |
| tLearnThisTick: rule 1 fires on any tick read, also one already overruled | T small | caught, LearnEndsOnlyIfDone (`_ticks`, `tD`) |
| tZeroSegWritten: a zero-length segment is written | T small | caught, SegsPositive (all) |
| tSeeNoClock: reading a `run` does not raise the install's stamp counter | T small | caught, OneTimer (`_ticks`, `_jumpsR`, `tA`, `tB`, `tD`, `tE2`, `t0N`) |
| tLearnNoClock: reading a `done` value does not raise the stamp counter | T small | survives. The effect is that a later local un-tick loses; that is S2 and S3, checked in `WaypointStore` (`ClockCovers`, `StampFresh`). No T row covers it. |
| tTickEndsAtStart: a local tick ends the timer at its start | T small | caught, EndsAsRuled (`_untick`, `_switch`, `_twotasks`, `_ticks`, `tA`, `tD`, `tE2`) |
| tTickOtherEnds: ticking any task ends the running timer | T small | caught, TickEndsOnlyOwn (`_switch`, `_twotasks`, `tE2`) |
| tStartNoE: a start ignores `E` | T small | caught, NoOverlap (`_jumpsR`, `_jumpsD`, `tJ1`, `tJS`) |
| tSegWrongTask: the segment is written for the other task | T small | caught, Exact (`_switch`, `_twotasks`, `tB`, `tE2`) |

In total 36 planted bugs: 31 caught, 5 survive. Three survivors are findings (minor 1). The other two change only behaviour no row of that model covers.

Probes, not counted above: `UndoLive` with `ENABLED <<Undo(t, f)>>_vars` and `OfferComplete` with `ENABLED <<Move(t)>>_task` pass on the base models with unchanged counts and catch `uUndoLenStutter` and `mMoveLen2Stutter`.

---

## REVIEW18.md status

| # | Status | Reason |
|---|---|---|
| Minor 1: a cache error in "Folder unavailable" mode, 1.9 against 1.10 | Fixed | 1.9 now says the rebuild "is not run at once: the read pass of the next attempt (1.10) is the rebuild". That is reading C of REVIEW18, and the three readings collapse to one. Leftover wording is in nitpicks 10–12. |
| Minor 2: a source log that fails part-way through the copy | Fixed in SPEC | "left out, and nothing of it is written to `F` (a log is read whole before its copy is written)". One outcome: no file. HARNESS still offers a `copy` primitive that can undo this (minor 2 here). |
| Minor 3: no property requires that an offered Undo can be taken | Partly | `UndoLive` is shipped in both configs and catches a narrowed guard. An Undo that is enabled and changes nothing still passes with base counts (minor 1 here). The sentence added to U2 for it is false in SPEC (blocker 1). |
| Nitpick 1: dead conditional in `Switch` | Not fixed | Model unchanged (nitpick 1). |
| Nitpick 2: the limit's parentheses incomplete | Not fixed | Text unchanged (nitpick 2). |
| Nitpick 3: "the control it used" without a control | Not fixed | Text unchanged (nitpick 3). |
| Nitpick 4: discard principle against create-task inputs | Not fixed | Text unchanged (nitpick 4). |
| Nitpick 5: HARNESS excludes S3 more widely than SPEC | Not fixed | Unchanged and harmless (nitpick 5). |
| Nitpick 6: the `[assumed]` paragraph cites wording 1.7 does not have | Not fixed | Text unchanged (nitpick 6). |
| Nitpick 7: the first-take conjunct in `WriteWins` | Not fixed | Model unchanged and harmless (nitpick 7). |
| Nitpick 8: 2.4, a `run` whose `task` is not a task id | Fixed | Such a task "counts everywhere as a task that is not visible, with `done` null and `len` 0". Rule 1 of 6.3 cannot fire on a stray `done`, rule 2 ends the timer, and 6.5 has a `len`. |
| Nitpick 9: 3.10 step 1, how `F` is compared | Fixed | "its absolute path equals the stored path, compared as text". Another spelling of the same folder is another folder; the outcome is a restart with every copy skipped. |
| Nitpick 10: 10.1, a folder path and no install id | Partly | It is now a first run. Whether that first run replaces the stored path is not said (minor 3 here). |
| Nitpick 11: 1.9, an error in the 6.3 edit of the rebuilding pass; "run at once" | Partly | "its last step included" settles the first half: the app exits. The second half is unchanged (nitpick 8). |
| Nitpick 12: the timer model gives a local tick two stamps | Not fixed | Model unchanged, not declared (nitpick 9). |
| Nitpick 13: `run.sh` never removes its `-metadir` | Fixed | `trap 'rm -rf "$META"' EXIT`. On a copy, a failing and a passing run left nothing under `$TMPDIR`. |

Verdict: 1 blockers, 0 majors, 3 minors, 12 nitpicks
