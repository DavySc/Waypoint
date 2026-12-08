# Waypoint spec: twentieth adversarial review

1 blocker, 0 majors, 4 minors, 12 nitpicks (9 carried over unchanged, 3 new).

- The blocker is again the last sentence of row U2. The round-19 rewording fixed the three scenarios REVIEW19 gave, but the sentence is still false: rule 0.7 itself says a shown, enabled Undo control that is used is "not carried out at all" in a case the row does not except. No data is lost; the fix is one clause.
- REVIEW19's blocker scenarios and its minors 1, 2 and 3 are fixed.
- I found no scenario that breaks any other guarantee row (S, M, T, U1, U3, U4) outside its stated exceptions and known limits.

Nothing in `/home/user/erga-spec/` was modified and no trace files were left there. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review20/`:
- `/tmp/claude-0/s/749414063744/scratchpad/review20/base/`: copies of the models and configs, rerun outputs `out-<config>.txt`, and the round 13–15 reviewer timer configs (`tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS`)
- `/tmp/claude-0/s/749414063744/scratchpad/review20/m/<name>/`: one folder per mutant with its TLC output
- `/tmp/claude-0/s/749414063744/scratchpad/review20/mUSM.out`, `mT.out`, `mT2.out`, `mR.out`, `mFix.out`, `mS3.out`, `mS4.out` in the same folder: mutation summaries
- `/tmp/claude-0/s/749414063744/scratchpad/review20/probe/`: the Undo model with a `Regress` step (minor 4)
- `/tmp/claude-0/s/749414063744/scratchpad/review20/scripts/`: the mutation scripts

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
| WaypointUndo_2tasks | 160,000, pass. Reproduced. |
| WaypointUndo | 10,440, pass. Reproduced. |
| WaypointTimer_untick | 51,059, pass. Reproduced. |
| WaypointTimer_switch | 190,178, pass. Reproduced. |
| WaypointTimer_ticks | 1,305,239, pass. Reproduced. |
| WaypointTimer_twotasks | 29,915, pass. Reproduced. |
| WaypointTimer_jumpsS | 3,743,211, pass. Reproduced. |
| WaypointTimer_jumpsR | 34,209, pass. Reproduced. |
| WaypointTimer_jumpsD | 613,341, pass. Reproduced. |
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Constants, skew, `Jumps`, constraints and property lists in each `.cfg` match the table rows. |

- Every "checked" row has its property in at least one `.cfg`. T7 (`NoDoubleCount`) is only in `_noskew`, as the table says.
- `diff SPEC.before-r19.md SPEC.md` and `diff HARNESS.before-r19.md HARNESS.md` show exactly the changes the brief names.
- The two model diffs are the two `ENABLED <<…>>` forms only, and the state counts are unchanged.

---

## BLOCKER

**1. Row U2's last sentence is still false: rule 0.7 makes a shown, enabled, used Undo control do nothing. [read]**

- Rules: row U2 (last sentence), 0.7 (commit before another action), 7.1, 7.5, 10.7, HARNESS layer 4.
- The row: "An Undo whose control is shown (7.5) and enabled acts when the control is used, unless its edit stops at step 2 or 3 of 1.12 or fails in step 5 or 6."
- 0.7: "a dirty field that edits an existing value is committed immediately before any other user action: using any other control … The other action is then carried out only if the commit did not stop at step 2 or 3 of 1.12 and the control it used is still shown and enabled after the commit; otherwise it is not carried out at all … An "Undo" control (7.5) counts as still shown only if it offers the same change as before the commit (the same slot `stamp`)."
- Scenario A, no fault:
  1. Task X has `len` 30 and its task view is open. The user enters 45 in the length field and presses Enter. The slot is `{before 30, after 45, stamp s1}`, and the task view shows "Changed from 30 min · Undo" (10.7 puts the `len` line of 7.5 in the task view).
  2. The user types "50" in the length field. The field is dirty.
  3. The user taps "Undo". The control is shown and enabled.
  4. 0.7 commits the field first: `len = 50`, and the slot becomes `{before 45, after 50, stamp s2}`.
  5. The control no longer "offers the same change", so the Undo "is not carried out at all".
  - The Undo made no edit, so "its edit" did not stop or fail. The row says it acts.
- Scenario B, one fault:
  1. Any Undo is shown and any field that edits an existing value is dirty (for example the title in the task view).
  2. The own log is replaced behind the app, and the user taps "Undo".
  3. The commit stops at 1.12 step 2, and 0.7 says the Undo is not carried out.
  - The edit that stopped is the commit's, not the Undo's. The row's exception names only the Undo's own edit.
  - A commit that fails in step 5 gives the same result: the app enters "Folder unavailable" and the Undo is not carried out.
- Scenario C: the tap waits for a read pass that takes the offer away. See minor 1; under its reading B the row is false again.
- HARNESS layer 4 carries the same exception list ("not when its edit stops at 1.12 step 2 or 3 or fails in step 5 or 6"). A simulator that drives fields, as layer 3 does, reports a failure on a correct core in scenario A.
- The "checked" cell is honest about 7.5. Section 11's "Not in `WaypointUndo`" list does not name 0.7, which is where the row breaks.
- Why BLOCKER: the class definition is "a stated guarantee is false", and scenario A needs no fault. No data is lost and no two installs disagree.
- Fix: add "or the commit of 0.7 before it stops the action" to the row and to HARNESS layer 4, and name 0.7 in the "Not in `WaypointUndo`" list.

What I tried against the changed rules and the walk list without finding a break:

- **10.1 with stale app-private data.** The first run replaces the stored path, the cache is deleted for recording another id, and the old own log is read as a foreign log. Its `run` cannot end a new timer, because every new start gets a greater stamp.
- **1.9 and 1.10 with a cache error inside an attempt.** The cache is deleted, the mode stays, and the next attempt's pass rebuilds; own-id logs are still read first, so S3 and T1 hold.
- **3.10 there and back with a cut-off copy.** Every readable line reaches the folder in use. The full own log arrives as a `.from-` copy, an own-id log read before any edit.
- **U1, U3 and U4 with failed steps 5 and 6.** A slot is never filled or emptied by a failed edit, and the rebuilt cache carries a different stamp, so no wrong offer appears.
- **M4 with a dirty field.** Opening the panel closes the task view, which commits first, so no existing-value field is dirty while a Move button is shown.
- **T6 and T1 when the 6.3 edit stops at step 2.** The repair and a new pass follow, and 6.3 is evaluated again.

---

## MAJOR

None.

- Every "checked" cell has its property in a config and can fail (see the mutation table).
- The main-path walk (first run, create, place, start, switch, stop, tick, delete, edit length, undo, move, folder change) gives one byte sequence per step, apart from the random ids.

---

## MINOR

**1. A user action that waited for a read pass: what it does when the pass changed what its control means is not said. [read]**

- Rules: 0.1 ("none starts while another is in progress"), 1.8 ("before any user action that was waiting"), 7.2, 7.3, 3.4, 10.7, 8.5, row U2.
- 5.6 covers Move ("acts only if the task is still offered at that moment"), 6.5 covers Save ("at that moment"), and 0.7 covers the action after a commit. No rule covers the action after a read pass.
- Case Undo: the user taps "Undo" for `len` while a pass is running. The pass applies another install's write to `len`, so by 7.2 the offer is gone when the action starts.
  - Reading A (7.3 as written; U2: "acts when the control is used"): one edit writes `before` over the newer foreign value.
  - Reading B (the control is no longer shown): nothing is written. Row U2's last sentence is then false, since no step of 1.12 stopped.
  - The two logs differ by one line, and the two installs show different lengths until the next change.
- Case tick: the user taps the tick control of an un-ticked task, and the pass brings `done` = T from another device.
  - Reading A (the action is "tick"): `done = now` replaces T.
  - Reading B (the tap is read against the state at that moment): it is an un-tick, `done = null`. The task ends up not done on every device.
- The same question applies to Delete on a task the pass made invisible, to "Use N" on a note the pass closed, and to the step controls of a task view the pass closed.
- Why MINOR: it needs a tap inside the short time a pass runs, together with a conflicting line.
- Fix: one sentence in 0.1 or 1.8, modelled on 0.7. For example: "an action that waited is carried out only if its control is still shown and enabled after the pass, and means what it means then; an Undo control only if it offers the same slot stamp".

**2. 7.5: "if several are on offer for that day" does not say what the To-do list does. [read]**

- Sentence: "`place`, only while the task is visible: a line at the top of the day (or To-do list) the task left, "Moved <title> to … · Undo"; if several are on offer for that day, only the one with the greatest slot stamp."
- Scenario: the user drags two tasks from the To-do list onto days. Both offers belong to the To-do list.
  - Reading A: "that day" stands for "the day (or To-do list)", so one line is shown, for the later move.
  - Reading B: the limit is for a day, and the To-do list is not a day, so two lines and two Undo controls are shown.
- Which controls exist is in scope, and dragging To-do tasks onto days is ordinary use.
- Why MINOR and not MAJOR: a careful reader takes A, because the parenthesis two lines earlier already pairs the day with the To-do list.
- Fix: "for that day or for the To-do list".

**3. HARNESS forbids the only direct way to do what 1.9 requires for an unreadable cache. [read]**

- Rules: 1.9 ("If the cache is missing, unreadable, … the cache is deleted"), HARNESS layer 1, STACK "Parts".
- HARNESS: the four interfaces are time, folder, random bytes and app-private storage "(install id, folder path, snooze, lock)". The cache is opened by the core "through SQLite, at a path it is given", and "A build check fails if the core calls any file, clock, random or platform API other than through SQLite."
- A cache that records another id, or whose transaction failed, can be emptied with SQL. A cache file that SQLite cannot read cannot. No interface has a "delete the cache" operation, and the layer-1 list of results handed to the app shell names only exit and restart.
- Two outcomes for an implementer who does not stop and ask:
  - A: the delete cannot be done, which 1.9 treats as "a cache error … while the cache is deleted": the app shows "Cannot open local data" and exits, at every start.
  - B: the file is removed some other way (a fifth interface operation, or SQLite's VFS), and the pass rebuilds it.
- Result: with a damaged cache file, one app never starts again and the other repairs itself. 1.9 means B.
- Fix: add "delete the cache file" to the app-private-storage interface, or to the results returned to the shell.

**4. Two Undo mutants pass only because the model has no step in which a field goes back to an earlier entry. [TLC]**

- Rules: 7.1 (a same-day `place` write "empties the slot"), 7.4 ("all are emptied"), U1, U4, 1.9, and the section 1 limits on lines that can no longer be read.
- Survivors, both shipped configs, base state counts:
  - `uSameDayKeepsSlot`: a `place` write within a day leaves the old slot.
  - `uExpireOnlyOffered`: closing the app or a date change empties only the slots on offer.
- REVIEW6 and REVIEW12 listed the same two as equivalent ("a stale slot can never match again"). That holds in the model only. In the app a cache rebuilt while a later line cannot be read puts the field back on the earlier entry.
- Scenario for U4, on the second mutant:
  1. The user changes `len` from 30 to 45 (stamp s1).
  2. Another install's `len` = 60 (stamp s2) arrives. The offer is gone and the slot stays.
  3. Midnight passes. The mutant keeps the slot.
  4. That install's log vanishes from the folder, and a failed cache transaction causes a rebuild. `len` is 45 with stamp s1 again.
  5. Undo is on offer after the date changed. U4 is false for the mutant.
  - HARNESS layer 4 injects both faults.
- Probe (`probe/`): I added a step `Regress` (the field holds the slot's write again) and an invariant `OfferIsFresh` (an offer exists only for a change that filled the slot since the last `Expire`).
  - The base model passes both configs.
  - `uExpireOnlyOffered` fails in both. Trace: `Local`, `Remote`, `Expire`, `Regress`.
  - `uSameDayKeepsSlot` fails in `WaypointUndo`. `_2tasks` has no same-day pair of values.
- Section 11's "Not in `WaypointUndo`" list does not declare the missing step.
- Why MINOR: two faults are needed, and the shipped rules themselves are correct.
- Fix: ship the `Regress` step and the invariant, or declare it in section 11.

---

## NITPICK

1. **The conditional in `Switch` is still dead** (REVIEW19 nitpick 1). Model unchanged.
2. **The limit's parentheses are still incomplete** (REVIEW19 nitpick 2). Text unchanged.
3. **"The control it used" when the action used no control** (REVIEW19 nitpick 3). Unchanged.
4. **Discard principle against create-task inputs** (REVIEW19 nitpick 4). Unchanged.
5. **HARNESS excludes S3 more widely than SPEC** (REVIEW19 nitpick 5). Unchanged and harmless.
6. **The `[assumed]` paragraph cites wording 1.7 does not have** (REVIEW19 nitpick 6). Unchanged.
7. **The first-take conjunct in `WriteWins` changes nothing for the correct model** (REVIEW19 nitpick 7). Unchanged and harmless.
8. **1.9 "run at once" for an error met inside a user action, beside 0.1's "none starts while another is in progress"** (REVIEW19 nitpick 8). Unchanged.
9. **A deleted cache shown for up to 30 seconds** (REVIEW19 nitpick 12). Unchanged: when the cache is found unreadable at a display refresh, the text does not say when an open task view, panel or note closes.
10. **1.9 "the first read pass that reads a log" (new wording).** It does not say whether a pass "reads a log" when the own log is empty and there is no other log, or when the pass stops at an own log it could not read. The answer decides only whether a second cache error exits the app or deletes the cache again.
11. **1.10 "is ended by a cache error" against the last step (new wording).** The mode "ends before the pass's last step". A cache error met by the 6.3 edit in that step is, by 1.9, met by the edit, and the rebuild runs "as soon as that pass has ended". A careful reader keeps the mode ended. A reader of the new parenthesis alone can take the attempt as failed and keep the banner for 30 more seconds.
12. **10.1 puts "generates the install id" and "stores the path" nowhere in the order of 1.8.** If the id is generated before the lock of 1.13 is taken, two processes started together at first run can leave one running under an id that is not the stored one.

---

## Mutation coverage

Configs: the shipped small ones, and for the timer also the reviewer configs `tA`, `tB`, `tD`, `tE2` (2 installs, second clock 2 ahead), `t0N` (equal clocks), `tJ1`, `tJS` (one install, jumping clocks). The base models pass all of them. "T small" means `_untick`, `_switch`, `_twotasks`, `_ticks`, `_jumpsR`, `_jumpsD` and those seven.

| Planted bug | Config | Result |
|---|---|---|
| uUndoLenStutter: Undo of `len` is enabled and changes nothing (REVIEW19 minor 1) | Undo, 2tasks | caught, UndoLive (both) |
| uUndoOnlySlotCleared: Undo empties the slot and writes nothing | Undo, 2tasks | caught, UndoRestores |
| uSecondKeepsStamp: a second change keeps the first change's stamp in the slot | Undo, 2tasks | caught, OfferedAfterChange |
| uRevertEmpties: changing back to the slot's `before` empties the slot | Undo, 2tasks | caught, OfferedAfterChange |
| uRemoteSameValNoStamp: a foreign write of the same value keeps the old stamp | Undo, 2tasks | caught, UndoFresh |
| uUndoClearsOtherFieldSlot: Undo also empties the task's other slot | Undo, 2tasks | caught, UndoRestores |
| uSameDayFillsWhenSlotFull: one same-day change (3 to 2) fills the slot | Undo / 2tasks | caught, OfferedAfterChange / pass (two values only) |
| uSameDayKeepsSlot: a same-day `place` write leaves the slot | Undo, 2tasks | **survives**, base counts (minor 4) |
| uExpireOnlyOffered: close or date change empties only slots on offer | Undo, 2tasks | **survives**, base counts (minor 4) |
| mMoveLen2Stutter: Move does nothing for a task of length 2 (REVIEW19 minor 1) | Move, 3days | caught, OfferComplete (both) |
| mOverLE: a day that fits exactly counts as over | Move, 3days | caught, OfferSound |
| mMoveSkipsOverDay: Move skips a next day that is over | Move / 3days | pass / caught, OfferSound |
| mBlueStrictDst: blue needs the next day to keep free time | Move, 3days | caught, BlueExact |
| mMoveFromLastDay: tasks on the last day are offered | Move, 3days | caught: TLC stops with an evaluation error in BlueExact |
| mMovableLenGt1: tasks of length 1 are not offered | Move, 3days | caught, OfferComplete |
| mToggleClearsFixed: ticking a task clears its start time | Move, 3days | survives. No M row speaks about ticking. |
| mSetMinZeroClearsFixed (folder `mSetMinZeroToTodo`): setting the length to 0 clears the start time | Move, 3days | survives. No M row speaks about editing a length. |
| sWallEqResetsC: with the clock equal to `L` the stamp is `(L, 0)` | clones, Store | caught, StampFresh |
| sApplyStampOnly: the merge ignores the value on equal stamps | clones / Store | caught, CacheIsFold / pass (no shared id: equivalent) |
| sOwnDoneLastOnly: "caught up" tests only the last own line | clones / Store | pass (S3 not claimed) / caught, WriteWins |
| sCResetForeign: `C + 1` restarts at 1 when the greatest entry is another install's | clones / Store | pass (one id: equivalent) / caught, StampFresh |
| sR2OwnDoneOfSource: a clone's lines may be read between append and apply | clones / Store | survives / equivalent. S3 is not claimed between clones. |
| sTornNotSkipped: the read position does not move past a damaged line | clones, Store | caught, Converges |
| tEFromAllDevices: `E` counts every install's segments | T small | caught, Exact, in `tA` only. Shipped `WaypointTimer` (not rerun) contains every behaviour of `tA`. |
| tCorrectFromNow: a correction ends at now − m | T small | caught, CorrectEndsAtM (`_untick`, `_switch`, `_twotasks`, `_ticks` and others) |
| tSeeTieNoneEnds: on equal stamps neither timer ends | T small | caught, OneTimer (`_ticks`, `_jumpsR`, `tA`, `tB`, `tD`, `tE2`, `t0N`) |
| tSwitchOntoDone: a switch onto a task known to be done is allowed | T small | caught, RunningNotDone (`_switch`, `_twotasks`, `_jumpsD`) |
| tSwitchNoSeg: a switch writes no segment for the old timer | T small | caught, EndsAsRuled (`_switch`, `_twotasks`) |
| tSeeEndsWhenOff: rule 3 also fires on another install's `run = null` | T small | caught, EndsAsRuled (`_ticks`, `tA`, `tB`, `t0N`) |
| tEndNoClamp: the end is not capped at now | T small | caught, SegsInPast (`_ticks`, `tA`, `tB`, `tD`, `tE2`) |
| tTickNoEnd: a local tick does not end the timer | T small | caught, RunningNotDone (`_untick`, `_switch`, `_twotasks`, `_ticks`, `_jumpsD` and others) |
| tLastEndIgnoresSwitchSeg: `E` ignores segments written by a switch | T small, `_jumpsS` | caught, NoOverlap (`tJS`, `_jumpsS`) |
| tLearnEndsWhenIdleTask: rule 1 ends the timer when any task becomes done | T small | caught, LearnEndsOnlyIfDone (`_jumpsD`), EndsAsRuled (`tE2`) |
| tSwitchStartsAtNow: after a switch the new run ignores `E` | T small, `_jumpsS` | caught, NoOverlap (`tJS`, `_jumpsS`) |
| tStartStampIgnoresDoneStamps: a tick of a task not being timed does not advance the stamp counter | T small | caught: TLC stops in `Winner` (two `done` values with one stamp) in `_untick`, `_twotasks`, `_ticks`, `tD` |
| tSeeStampNotBumped: the `run = null` written by rule 3 gets a stamp that is not above the run it read | T small | survives. An install's `run` values are delivered by position in the timer model, so a reused stamp is invisible there; it is S2 and step 3 of 1.12, checked by `StampFresh` in `WaypointStore`. Same class as REVIEW16 `tStopStampReuse`. No T row covers it. |

- In total 36 planted bugs: 30 caught, 6 survive.
- Two survivors are a finding (minor 4). The other four change only behaviour that no row of that model covers.
- Extra run: `sOwnDoneLastOnly` on a reviewer config with 3 lines per install and one field is caught by WriteWins. The base model passes that config with 16,017,316 states.

---

## REVIEW19.md status

| # | Status | Reason |
|---|---|---|
| Blocker 1: U2 "An Undo on offer can be taken" | Partly | Scenarios A, B and C of REVIEW19 are covered ("shown (7.5) and enabled", steps 2, 3, 5 and 6), HARNESS layer 4 has the exceptions, and section 11 names 7.5. The reworded sentence is false in a new no-fault scenario (blocker 1 here). |
| Minor 1: an enabled action that does nothing passes | Fixed | `ENABLED <<Undo(t, f)>>_vars` and `ENABLED <<Move(t)>>_task` are shipped with unchanged state counts. `uUndoLenStutter` and `mMoveLen2Stutter` are now caught by `UndoLive` and `OfferComplete`. |
| Minor 2: HARNESS `copy` in the folder interface | Fixed | The list is now "list, create, test for writing, read, append, flush", and the copy of 3.10 is "made by the core with read, create, append and flush". |
| Minor 3: 10.1, a first run does not store the path | Fixed | "stores the path of the default folder (1.1) in place of any stored path". Both REVIEW19 cases now have one outcome. |
| Nitpick 1: dead conditional in `Switch` | Not fixed | Model unchanged (nitpick 1). |
| Nitpick 2: the limit's parentheses incomplete | Not fixed | Text unchanged (nitpick 2). |
| Nitpick 3: "the control it used" without a control | Not fixed | Text unchanged (nitpick 3). |
| Nitpick 4: discard principle against create-task inputs | Not fixed | Text unchanged (nitpick 4). |
| Nitpick 5: HARNESS excludes S3 more widely than SPEC | Not fixed | Unchanged and harmless (nitpick 5). |
| Nitpick 6: the `[assumed]` paragraph cites wording 1.7 does not have | Not fixed | Text unchanged (nitpick 6). |
| Nitpick 7: the first-take conjunct in `WriteWins` | Not fixed | Model unchanged and harmless (nitpick 7). |
| Nitpick 8: 1.9 "run at once" inside a user action | Not fixed | Text unchanged (nitpick 8). |
| Nitpick 9: the timer model gives a local tick two stamps | Fixed | Declared in section 11: "a local tick stamps `done` and then `run`, where the app's edit has one stamp for both". |
| Nitpick 10: 1.10's list of ways an attempt stops omits a cache error | Fixed | "or is ended by a cache error, 1.9". One residue: nitpick 11. |
| Nitpick 11: 1.9 "the first read pass after the cache was deleted", in the mode | Fixed | "the first read pass that reads a log after the cache was deleted or found missing". An attempt that stops before reading is no longer the rebuild. One residue: nitpick 10. |
| Nitpick 12: a deleted cache shown for up to 30 seconds | Not fixed | Text unchanged (nitpick 9). |

Verdict: 1 blockers, 0 majors, 4 minors, 12 nitpicks
