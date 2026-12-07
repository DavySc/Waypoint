# Waypoint spec: tenth adversarial review

One blocker, 2 majors, 5 minors, 6 nitpicks. REVIEW9's major and minors 1, 2 and 5 are fixed as reported; minors 3 and 4 are partly fixed. The blocker is not from the round-9 fixes: it is an older hole that REVIEW9 looked for and missed (an own line that is in the log but not yet in the cache when the folder is changed). Both majors come from the new second paragraph of 0.7.

Nothing in `/home/user/erga-spec/` was modified. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review10/`: `base/` (copies and rerun outputs), `cfgs/` (my configs), `m/<name>/` (one folder per mutant with TLC output), `muts.py`, `muts.log`, `runall.log`.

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
| WaypointTimer_jumpsR (new) | 34,209, pass. Reproduced. |
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Constants and property lists in each `.cfg` match the table. |

- TLC reports version 2026.12.06, as section 11 says.
- Every "checked" row has its property in at least one `.cfg`.
- `BoundR` is used by `_jumpsR.cfg` only, as section 11 says.
- `_jumpsR` does what it was added for: REVIEW9's surviving mutant (`E` ignores segments written by 6.3) now fails `NoOverlap` there.

---

## BLOCKER

**1. A folder change can leave an own line outside the cache; the install then edits "past" it, and T3, T4 and S3 fail without any cache rebuild. [read] [TLC]**

- Rules: 1.10 ("Settings stays usable for choosing another folder"), 1.12 steps 2, 5 and 6, 3.10 step 2 and its closing paragraph, rows S3, T3, T4, the section 1 known limit on lost own lines, HARNESS layer 4.
- Root cause: 1.12 step 2 only tests the own log of the *current* folder. A line that is in the old folder's own log and was never applied is invisible to it after a folder change that could not copy that log.
- An unapplied own line exists in two cases the spec itself names:
  - the app died between step 5 and step 6 (S3 row: "when the app died between writing the line and applying it");
  - the flush failed but "the whole line did reach the file" (1.12 step 5).
- Scenario for T3 (one install, no clone, no clock jump, no cache rebuild):
  1. Install A works in folder F1 (a network share). A timer runs on task X since 9:00.
  2. At 9:30 the user taps Stop. The line (segment g1 = [9:00, 9:30) by A, `run = null`) is appended and flushed. The app dies before step 6.
  3. The app starts again while the share is down. The repair cannot open the own log, so 1.10 applies. The cache is shown as it is: the timer still runs.
  4. The user chooses a local folder F2 in Settings. 3.10 step 2: "if the current folder cannot be listed, nothing is copied". Step 3: restart, cache kept.
  5. In F2 the own log is new and empty, so step 2 of 1.12 passes. At 10:00 the user taps Stop: segment g2 = [9:00, 10:00) by A.
  6. The share comes back and the user changes the folder back to F1. `F1/<A>.log` has different bytes, so F2's own log is copied as `<A>.from-<now>-0.log`. After the restart the read pass applies the old line from `F1/<A>.log` and the copy.
  7. A now has g1 = [9:00, 9:30) and g2 = [9:00, 10:00), both `by` A. They overlap, on every install, for good.
- What is false:
  - T3 "One install's segments never overlap (except after the known limit on lost own lines)". That limit requires "and its cache is then rebuilt"; here no rebuild happens.
  - T4 "an install never records time its timer did not run": A has 90 minutes recorded for a timer that ran 60. T4's only exception is the cache-rebuild limit.
  - S3, in the sense the model checks it (`WriteWins`): with a title edit instead of a Stop, the old own line is applied in step 6 and is not what the install shows.
  - 3.10: "Lines that were in a log left out are still in this install's cache". Not for a line written and not yet applied.
  - 1.12 step 2: "An edit is only ever made by an install that has applied every line of its own log."
- TLC: the store model with rule R1 switched off and R2 kept (an edit made while an own line is unapplied, which is what step 5 above is) violates `WriteWins` (mutant `sF`). Section 11 itself says S3 "fails without 1.12 step 2".
- HARNESS layer 4 injects every ingredient (death after the flush, folder unavailable, folder change with unreadable logs) and asserts S3, T3 and T4 except "for an install whose cache was rebuilt while …". The simulator would fail.
- Why BLOCKER: stated guarantees are false outside their stated exceptions. The practical weight is small: measured minutes are not inflated (6.4 takes the union), and for a field edit the newer value is the one that stays. I was unsure between BLOCKER and MINOR and took the more severe, as REVIEW8 did for the same family.
- Fix options: widen the section 1 limit and the HARNESS exclusion to "or it made an edit after a folder change that left its own log out while a line in it was not applied", and correct the 3.10 sentence; or refuse the folder change when the current own log cannot be carried over and the cache is not caught up with it.

---

## MAJOR

**1. 0.7 does not say what an untouched field commits, or what a field shows after the value changes underneath it. [read]**

- Rules: 0.7 second paragraph, 1.12 step 1, 3.3, 3.8, 3.9, 10.7.
- Sentences: "A field makes its action once, when it is committed: … when a field that edits an existing value … loses focus or the user closes its view." and "A field … starts out showing it". Nothing says a field follows a read pass, and nothing limits a commit to a field the user typed in.
- Scenario: the task view of X is open on the PC; the title field shows "Call Ann", the length field "30". On the phone the user renames X to "Call Ann and Bob" and sets the length to 45. The PC runs a read pass. The user closes the task view on the PC without typing.
  - Reading A (literal: closing the view commits its fields; a field holds what it started out showing): the PC writes `title = "Call Ann"` and `len = 30`. Step 1 does not drop them, since the cache now holds other values. The phone's two edits are reverted. The title has no Undo.
  - Reading B (only a field with typed, uncommitted content commits; suggested by "what was typed and not committed"): nothing is written.
  - Reading C (the field is redrawn from the cache at every refresh): nothing is written, but typed text is wiped by any read pass.
- The same happens with focus alone: click into the length field, a read pass changes `len`, click elsewhere.
- Under reading A, closing a task view also writes a line whenever the raw `len` is invalid (field shows "0", cache holds another value).
- Why MAJOR: the three readings give different logs and one of them silently undoes another device's edit, on a normal two-device path (view left open on one device, edit on the other).

**2. "Loses focus" is not defined, so the order and number of edits differ between implementers. [read]**

- Rules: 0.7 second paragraph, 3.4, 3.5, 6.1, 7.3, 10.7; STACK ("No rule of `SPEC.md` is implemented in an interface").
- Sentence: "when a field that edits an existing value (title, step title, length, budget) loses focus or the user closes its view".
- Not said: whether a tap on a control that is not a field (Start, the tick control, Delete, Undo, an icon) takes the focus away; whether the app going to the background or its window being deactivated does; whether leaving Settings by a "go to" control counts as closing its view.
- Scenario 1: the length field shows "30"; the user types "45" and taps Start in the task view.
  - Reading A (any tap elsewhere moves the focus): two lines, `len = 45` then the `run` write.
  - Reading B (a button tap leaves the focus in the field, the default in Compose and for a custom-drawn Win32 control): one line, the `run` write; `len = 45` follows when the view is closed. Until then the running card shows "N left" from 30.
- Scenario 2: same, but the user taps Delete. Reading A: `len = 45`, then `deleted = true`. Reading B: `deleted = true` only; the app closes the view and the typed text is discarded.
- Scenario 3: same, but the user taps "Changed from … · Undo". Reading A: the new `len` is committed first and Undo takes that back. Reading B: Undo acts on the older change and the typed value is committed afterwards. The final `len` differs.
- Scenario 4: the user types a title and switches to another app; the system later kills Waypoint. With a focus loss on deactivation the title was written; without it, it is discarded.
- Why MAJOR and not MINOR: I was unsure. The end state is often the same, but the logs differ byte for byte for "type, then tap a control", which is a main path on a phone, and scenarios 2 to 4 differ in visible state. I took the more severe.

---

## MINOR

1. **A second `E` bug survives every shipped config; the T3 row says more than `_jumpsR` checks. [TLC]**
   - Mutant `tK`: `E` of 6.1 leaves out segments written by rule 1 of 6.3 (a tick from another device).
   - It changes what T3 speaks about: timer on t1 ended by a remote tick, clock set back, new timer on t2 starts inside the earlier segment.
   - It passes `_untick`, `_switch`, `_twotasks`, `_ticks`, `_jumpsS` and `_jumpsR` (all run). It cannot fail in the big configs: `_jumps1` and `_jumpsU` have one install, `_jumps2` and `_jumps3` have one start per install, the others have no jumps.
   - My config `tJD` catches it: 2 installs, 2 tasks, jumps, time 0, 2 starts, 1 done-change, the second install publishes no run; 613,341 states, base passes, mutant fails `NoOverlap`.
   - The T3 row says "for a timer ended by 6.3, in `_jumpsR`". The section 11 row says "rule 3 of 6.3", which is what is true. `_jumpsR` has no done-changes.

2. **T4b has no exception for a cache rebuild, in SPEC or in HARNESS. [read]**
   - The section 6 limit says "A segment whose line is gone is no longer counted, so T4 does not hold for it". The T4 row points at the limit. The T4b row does not.
   - HARNESS layer 4 excludes "S3, T3 and T4" after such a rebuild and asserts T4b after every step.
   - Scenario (REVIEW9 minor 4, one row down): X times a task for 10 minutes and stops; the segment line is damaged on disk; the cache is deleted and rebuilt. Use was purely local, recorded time is 0, the timer ran 10 minutes. T4b is asserted and fails.

3. **The create inputs are "emptied by" Enter, against "no effect of any kind". [read]**
   - 0.7: "The inputs that create a task or a step are committed by Enter only and are emptied by it." Section 3: "If 1.12 stops without writing, the action has no effect of any kind", with two exceptions that are "for a write dropped by 1.12 step 1 only".
   - Scenario: the sync tool has touched the own log; the user types "Buy milk" and presses Enter; 1.12 stops at step 2.
     - Reading A (0.7): the input is emptied; the text is gone and no task exists.
     - Reading B (section 3): the text stays, and a second Enter after the repair creates the task.
   - Same question for text that cleans to empty (3.2 "do nothing"), and for an editing field: "After a commit, a field … shows that value again" wipes the typed value when the edit stopped at step 2 or 3.

4. **0.7 and the drag of 3.6 are rules that only an interface can implement; STACK and HARNESS say there are none. [read]**
   - STACK: "No rule of `SPEC.md` is implemented in an interface." HARNESS: "The harness runs on the core alone", and layer 6 fails the build if a rule number is named by no check.
   - Dropped characters, Enter, focus loss, closing a view and discarding typed text happen in the two native interfaces. No layer tests them, and "Not covered" lists only layout and visual design.
   - Majors 1 and 2 sit exactly where no check would notice a difference between Windows and Android.

5. **A digit typed into a full number field. [read]**
   - Sentence: "any other character typed or pasted is dropped, and so is every digit after the fourth".
   - Scenario: a budget field shows "1000"; the user puts the cursor at the start and types "2".
     - Reading A (the content is cut to its first four digits): "2100", committed as 1440.
     - Reading B (a full field takes no more input, the usual length limit of an edit control): "1000", committed as 1000.
   - A careful reader takes A. A length-limited control gives B.

---

## NITPICK

1. **`_jumpsR.cfg` against section 11.** The config lists `LearnEndsAtWinner` and `TickEndsOnlyOwn`, which cannot fail with no done-changes, and `CorrectEndsAtM`, which the text names for four other configs only. The row says "2 starts each"; `BoundR` gives the second install one.
2. **Section 3 against 8.5 after a step 6 failure.** "Use N" fails in step 6; the rebuild applies `len = N`. Section 3 says the opened note stays as it was; 8.5 says it closes when 8.4 gives no note. 8.5 must win.
3. **Section 6 limit on a rebuild.** Its examples are rule 1 and rule 2. A cut-off foreign log that still holds a run but not the later `run = null` ends the timer by rule 3; a lost own `run` line makes the timer vanish with no segment. The main clause covers both; the list does not.
4. **Raw invalid `len`.** Committing the untouched length field writes `len = 0` and shows "Changed from no length · Undo" for a change the user did not make. Determinate under reading A of major 1, but odd.
5. **1.10 "Every 30 seconds".** Not said from when: entering the mode, or the last periodic pass.
6. **Create input and day navigation.** Text typed in a part's input and not yet entered: not said whether it stays when the user goes to the next day.

---

## Mutation coverage

Configs: the shipped small configs, plus mine in `cfgs/`:
- `tA`: 2 installs (skew 0, 2), 1 task, time 0–2, 1 start, 1 done-change, all properties; 103,195 states.
- `tB`: 2 installs (skew 0, 2), 2 tasks, time 0–1, 1 start, no done-change; 9,378 states.
- `tJ1`: 1 install, jumps, 1 task, time 0–1, 2 starts; 5,241 states.
- `tS2`: 2 installs, no skew, 2 tasks, time 0–1, 2 starts, `BoundR`, with `NoDoubleCount`; 5,500 states.
- `tJD`: described under minor 1; 613,341 states.

| Planted bug | Config | Result |
|---|---|---|
| sA stamp is `(w, C + 1)` instead of `(L, C + 1)` when the clock is behind | Store, clones | caught, StampFresh |
| sB merge compares the value before the install id | Store, clones | survives (equivalent for S1–S4: any total order converges; the golden files of HARNESS layer 6 are what pin it) |
| sC `C` not increased when the greatest entry is from another id | Store, clones | caught, StampFresh |
| sD a torn own line is never marked as read | Store, clones | caught, Converges |
| sE a foreign line with `(l, c)` below the cache's greatest is skipped | Store / clones | caught, CacheIsFold / pass (one field) |
| sF R1 off, R2 kept (REVIEW3 `s_noR1`; rerun as evidence for the blocker) | Store | caught, WriteWins |
| mA offered only if the day is still over after the move | Move, 3days | caught, OfferComplete |
| mB blue if either day fits | Move, 3days | caught, BlueExact |
| mC not offered if longer than the next day's budget | Move / 3days | pass (equivalent at that size) / caught, OfferComplete |
| uA `len` offer ignores `after` | Undo | caught, UndoFresh |
| uB expiry empties only slots on offer | Undo | survives (equivalent: a slot off offer never comes back) |
| uC Undo empties every slot of the task | Undo | survives (no U row says an offer for another field stays; 7.3 only) |
| uD Undo of `place` writes a place on the right day, not `before` itself | Undo | caught, UndoRestores |
| uE a remote write of the same value refreshes the slot's stamp | Undo | caught, UndoFresh |
| tR9 `E` ignores segments written by 6.3 (REVIEW9 `t3`, to verify the fix) | _untick, _switch, _twotasks, tA, tB / _jumpsR | pass / caught, NoOverlap |
| tA id tie-break of rule 3 reversed | tA, tB, tS2 / _jumpsR | caught, EndsAsRuled / pass (no EndsAsRuled in jump configs) |
| tB a tick dated before the timer's start does not end it | tA, _ticks | caught, RunningNotDone |
| tC start one unit after the last end when the clock equals it | _untick, _switch, _twotasks | caught, Exact |
| tD rule 3 fires only for a run on the same task | tB, tS2 | caught, OneTimer |
| tE a switch books the old timer's segment on the new task | _switch, _twotasks, tS2 | caught, Exact |
| tF Stop with the clock behind the start writes the interval reversed | _jumpsR, tJ1 | caught, NoOverlap |
| tG rule 3 fires on the stamp of an "off" value | tA, tB, tS2 | caught, EndsAsRuled |
| tH a correction equal to the elapsed time is refused (same as REVIEW9 `t4`) | all small | survives (no T row requires a correction to be accepted) |
| tI a local tick after an earlier un-tick ends the timer at its start | _untick | caught, EndsAsRuled |
| tJ `run = null` after rule 1 gets a stamp not above the tick's | all small, _ticks | survives (stamps are a counter here; the T rows do not speak of it; `StampFresh` in the store model does) |
| tK `E` ignores segments written by rule 1 | all shipped small, _jumpsR, _ticks, _jumpsS / tJD | **survives** / caught, NoOverlap (minor 1) |
| tL rule 3 with the other start in this device's future ends at own start | tA, tB | caught, EndsAsRuled |
| tM rule 3 skipped when the other run started earlier | _jumpsR, tA, tB, tS2 | caught, OneTimer |

In total 28 planted bugs, 25 of them not in REVIEW3–9 (`sF`, `tR9` and `tH` are repeats, run on purpose). One survivor (`tK`) changes behaviour a guarantee row speaks about.

---

## REVIEW9.md status

| # | Status | Reason |
|---|---|---|
| Major 1: no rule says when a typed change becomes an edit | Fixed as reported | 0.7: "Typing in a field makes no edit"; commit by Enter, focus loss or closing the view; create inputs by Enter; 6.5 by "Save". REVIEW9's two readings are gone. The new text opens majors 1 and 2 and minors 3 and 5 here. |
| Minor 1: 1.10 attempt, three cases | Fixed | (a) "An attempt stops at its first step that fails … nothing after that step is done". (b) "the folder cannot be listed" is in that list, so the mode stays. (c) The entry list now has "the repair of 1.8, or 1.12 step 5". |
| Minor 2: scope of the two exceptions | Fixed | Section 3: "for a write dropped by 1.12 step 1 only"; steps 2, 3, 5 and 6 leave the slot and the note. Leftover: nitpick 2. |
| Minor 3: `E` bug survives | Partly | `_jumpsR` catches REVIEW9's mutant (rerun). The rule 1 variant still survives every shipped config, and the T3 row says "ended by 6.3": minor 1. |
| Minor 4: HARNESS exclusion for a damaged own line | Partly | The exclusion and the section 1 limit now name damaged, shrunk and replaced logs, and T4 is excluded. T4b is not (minor 2), and the exclusion still requires a rebuild (blocker 1). |
| Minor 5: drop targets | Fixed | 3.6 gives two ways; the task view has a "To-do" control and a day-and-part control (10.7 lists them), so every placement can be reached whatever the canvas shows. Drag is left to the canvas in so many words. |

Verdict: 1 blockers, 2 majors, 5 minors, 6 nitpicks
