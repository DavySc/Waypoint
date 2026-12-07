# Waypoint spec: eighth adversarial review

One blocker, no major, 7 minors, 10 nitpicks. All of REVIEW7's major and minor findings are fixed. The blocker is narrow (it needs a folder round trip, a cache rebuild and an unreadable file at the same time), but it makes T3 literally false and silently loses a user's latest edit, and the spec does not declare it.

Nothing in `/home/user/erga-spec/` was modified. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review8/`: `base/` (copies and outputs of the reruns), `cfgs/` (my configs), `m/<name>/` (one folder per mutant with TLC output), `wipe/` (a Store variant with cache deletion and a `.from` copy), `m1.py`–`m3.py`.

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
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Constants and property lists in each `.cfg` match the table. |

- TLC reports version 2026.12.06, as section 11 says.
- Every "checked" row has its property in at least one `.cfg`.
- The state counts of the big timer configs come from a model file older than the shipped one (section 11 says so: the `Switch` line). I could not confirm them.

---

## BLOCKER

**1. Lines an install made can sit outside its own log; a cache rebuild that misses that file breaks T3 and loses the user's latest edit. [read] [TLC]**

- Rules: 3.10 step 2 (`.from-` copy), 1.7 ("A log that cannot be opened or read during a pass is left for the next pass; if it is the own log, the pass stops"), 1.9, 1.12 steps 2 and 3, 6.1 (`E`), rows S3 and T3, HARNESS layer 4.
- Root cause: 1.12 step 2 protects only `<install id>.log`. After a folder change A → B → A, the edits made in B are in `A/<id>.from-<now>-0.log`, and A's own log is the older, shorter file. The pass stops for an unreadable own log, but not for an unreadable own-id copy.
- Scenario for T3 ("one install's segments never overlap, also with clocks that jump"):
  1. Install X works in folder P. The user changes the folder to Q; `P/X.log` is copied.
  2. In Q the user times task T: segment g1 = [1,000,000, 1,600,000] by X goes into `Q/X.log`.
  3. The user changes back to P. `P/X.log` has different bytes, so `Q/X.log` is copied as `P/X.from-<now>-0.log`. The own log is again `P/X.log`, without g1. The cache is kept.
  4. A cache transaction fails (1.9), and the rebuild pass cannot open the `.from` copy (the sync tool or a scanner holds it). 1.7 leaves it for the next pass. The cache has no segment by X.
  5. The clock has been set back to 1,200,000. The user starts a timer on T: `E` = 0, so `run.start` = 1,200,000. Stop at 1,500,000 writes g2 = [1,200,000, 1,500,000] by X.
  6. The next pass reads the copy. g1 and g2 overlap, on every install, for good.
- Scenario for the lost edit (no jump of the own clock):
  1. Device Z's clock is a day ahead and its line pins `L` = F on install X, with `C` = 0.
  2. In Q the user sets T's `len` to 60: stamp (F, 1, X).
  3. Round trip and rebuild as in steps 3–4 above; Z's log is readable, so `L` = F and `C` = 0 again.
  4. The user sets `len` to 45: stamp (F, 1, X), the same stamp. It is applied and shown.
  5. The next pass reads the copy. 1.5 compares value bytes: "60" > "45". The install shows 60. The user's latest edit is replaced by their own older one, on a single uncloned install.
- S3's formal property (`WriteWins`) holds, because the edit does win at the moment it is applied. The plain-language row ("is what that install shows … also when another device's clock is ahead") and the remark in step 2 ("has applied every line of its own log") are what break.
- TLC, on a copy of `WaypointStore` with two added actions (`Wipe`: delete the cache; `Detach`: an install's lines move to a second file nobody writes):
  - `Wipe` alone: all properties pass (2,928,196 states).
  - `Detach` alone: pass.
  - Both: "no stamp is issued twice by one id" fails in 7 steps, and "an applied own edit is not replaced by an own line with a lower or equal stamp" fails in 9.
- No known limit covers it. The clone limit is about two devices. The rebuild limit in section 6 speaks only of 6.3 ending a timer.
- HARNESS layer 4 injects exactly these faults (folder change, cache deleted, a log unreadable for a while, clocks ahead or jumping) and asserts S3 and T3 after every step, so the simulator would fail.
- Variants with the same root: the own log is left out at a folder change because it could not be read, or the own log vanishes; a later rebuild then starts stamps and `E` again below earlier own lines that other installs still hold.
- Why BLOCKER: T3 is false as stated and an edit is lost without the spec saying so. I was unsure between BLOCKER and MINOR and took the more severe, as instructed. The practical weight is small: four conditions must coincide, and overlapping segments do not change measured minutes (6.4 takes the union).
- Fix options: treat every unreadable log whose name starts with the install id like the own log in 1.7 (stop the pass, 1.10); or declare the limit in sections 1 and 6 and exclude it in HARNESS.

---

## MAJOR

None found.

- I looked for "checked" claims with no property, and for main-path gaps like REVIEW7's major.
- The day name, part headings, the 6.5 field and the Settings folder line are now defined.
- No surviving mutant touches a guarantee row.

---

## MINOR

1. **An own log that is missing at a periodic read pass has two readings. [read]**
   - Sentences: 1.7 "A log that is no longer in the folder is ignored" and, new this round, "A log that cannot be opened … if it is the own log, the pass stops there and 1.10 applies". 1.12 step 2 says "a missing own log has length 0".
   - Reading A: it is ignored. The next user action fails step 2, has no effect, and the repair recreates the file.
   - Reading B: a file that does not exist cannot be opened, so the app shows "Folder unavailable" and disables controls for up to 30 seconds.
   - Different visible behaviour for the same event.

2. **6.3 in the pass that ends "Folder unavailable". [read]**
   - 1.10 says "no read pass runs" and, three sentences later, "Every 30 seconds the app tries the startup steps 'repair' and 'read pass'". 6.3 says "In 'Folder unavailable' mode no read pass runs, so 6.3 is not evaluated". 1.8 says 6.3 is the last step of the read pass itself.
   - Reading A: the recovering pass evaluates 6.3 with its own "now". Reading B: the mode ends only "when both succeed", so 6.3 waits for the next pass, up to 30 seconds later, and a user tap can come first.
   - The segment end (rule 2) and the stamp of the line differ; under B a Stop tap in between ends the timer at now instead of at the `done` time.
   - "Succeed" is also undefined for a pass that left a foreign log unread.

3. **3.10 when the current folder cannot be listed. [read]**
   - 1.10 keeps Settings usable "for choosing another folder", so this is the case 3.10 exists for in that mode. Step 2 says "Copy every log of the current folder" and has a rule only for a single unreadable log.
   - Reading A: nothing is copied and the change goes through. Reading B: "Cannot use this folder". Reading C: stop and ask.
   - Under A the install's history exists only in its cache from then on, which ties into blocker 1.
   - Also still open: a same-name file in `F` that cannot be read for the byte comparison.
   - Carried from REVIEW7 nitpick 6; raised because it is the main use of 3.10 in that mode.

4. **Number entry is undefined. [read]**
   - 6.5: "if the field holds an integer `m`". 3.3 and 3.9: "integer minutes". 0.6 defines "integer" only for JSON values.
   - "05", "+5", " 5", "5.0", "٥" and an empty field are accepted by one parser and refused by another. In 6.5 one writes a line and the other does not.
   - How Settings and the task view show a budget or a length in their fields is also not said: "480", or "8 h" by 0.4.

5. **8.5 "closes after either tap" against section 3 "no effect of any kind". [read]**
   - On a grey note (`kept = U`) "Keep" writes `kept = N`, which 1.12 step 1 drops.
   - Reading A (8.5): the note closes. Reading B (section 3 intro, whose only exception is 7.3): nothing happens and the note stays open.
   - Reachable by opening a grey note and tapping Keep.

6. **To-do view: headings and empty groups. [read]**
   - 10.2 now says the four day parts are always shown under named headings "also when a part has no task". For the To-do view it says only "4.1", and 4.1 says "in groups High, Medium, Low, No priority".
   - Not said: whether those four words are shown as headings, and whether an empty group is shown.
   - This is the To-do half of REVIEW7 major 1. MINOR because nothing depends on an empty group (a drop goes "onto the To-do list", not onto a group).

7. **Controls the product needs are named nowhere. [read]**
   - No rule gives a control to open the To-do view or Settings, to return to the Day view, to close the task view, the panel or the note, or says where the create-task input of 3.2 is outside a day part.
   - Section 10 says it fixes the content, and the rule book says to stop and ask where something is not covered.
   - MINOR and not MAJOR: logs do not differ, and the design canvas will show them; but the set of controls is content, not styling.

---

## NITPICK

1. **M2 row.** It says the 9999-12-31 condition is "not in the model". The model has it: `task[t].day < MaxDay` in `Movable` and `OfferComplete`.
2. **S1 "the cache can be deleted at any time — checked".** The model has no action that deletes a cache, and section 11 does not list this as left out. With such an action added, everything passes (my `wipe/w1`), so the claim is true but unchecked as shipped.
3. **Section 11.** `_twotasks.cfg` also lists `CorrectEndsAtM` and `LearnEndsAtWinner`; the text names three configs for the first. Harmless understatement.
4. **Default folder creation is not retried.** 1.10 retries only "repair" and "read pass". If creating `logs` failed at start, the mode lasts until the app is restarted.
5. **"First run" is still undefined.** A crash after storing the install id and before storing the folder path leaves a start that is neither. The folder creation half of REVIEW7 nitpick 1 is fixed.
6. **Section 9 "nothing else happens".** At midnight the offers of 5.3 also vanish for the day that is now in the past, and the panel closes.
7. **8.5 "Keep N'".** Not said whether N' follows a `len` that changes while the note is open. The opened note while 10.4 hides the note on a running card is also not covered.
8. **HARNESS interfaces.** The core has to make the app exit (1.9, 1.13) and restart (3.10 step 3); none of the four interfaces carries that.
9. **1.12 step 2 inside 6.3.** A failed step 2 starts a read pass inside the last step of a read pass, against 0.1 "none starts while another is in progress".
10. **Old nitpicks still open.** `DoneTimes` compares two fields set together; "each action is one edit" against 3.10 and "Still working"; the snooze can attach to a later run with the same start; each folder switch leaves a full `.from` copy that is never removed.

---

## Mutation coverage

Configs: shipped small configs, plus mine:
- `tA`: 2 installs (skew 0, 2), 1 task, time 0–2, 1 start, 1 done-change, all properties; 103,195 states.
- `tB`: 2 installs (skew 0, 2), 2 tasks, time 0–1, 1 start, no done-change; 9,378 states.
- `tJ`: 1 install, jumps, 2 tasks, time 0–2, 2 starts, 1 done-change; 1,375,683 states.

| Planted bug | Config | Result |
|---|---|---|
| sD reading a line marks earlier unread lines of that file as read without applying them | Store, clones | caught, CacheIsFold |
| sJ a foreign line older than the clock state is skipped | Store / clones | caught, CacheIsFold / pass (equivalent: one key) |
| sT a line with the own install id found in another file is not applied | Store / clones | pass (no shared id) / caught, CacheIsFold |
| mE only tasks not longer than the overage are offered | Move, 3days | caught, OfferComplete |
| mJ offers are made on the day before an over day | Move, 3days | caught, OfferComplete |
| md Move skips an over next day (REVIEW7 survivor) | Move / 3days | pass / caught, OfferSound |
| uO a `len` change fills the slot only when the value goes up | Undo | caught, OfferedAfterChange |
| uV offer when the field's stamp is at least the slot's stamp | Undo | caught, UndoFresh |
| tc un-ticking another task ends the timer (REVIEW7 survivor) | _untick, _switch, _ticks / _twotasks | pass / caught, TickEndsOnlyOwn |
| tA2 on a switch the old timer's segment is booked on the new task | _switch, _twotasks / tJ | caught, Exact / pass (T4 not claimed with jumps) |
| tA16 rule 3 only for a run on the same task | tA / tB | pass (one task) / caught, OneTimer |
| tA19 starting a timer on the task already timed restarts it | _switch, _twotasks, _untick, tJ | survives (no T row speaks about it; 6.1 only) |
| tA10 a learned un-tick also ends the timer | tA / _ticks | pass (one done-change) / caught, LearnEndsOnlyIfDone |
| tB2 a correction to 0 minutes is refused | _untick, _switch, _twotasks, tA | caught, CorrectEndsAtM |
| tB14 another install's "off" value with a greater stamp ends the timer | tA, tB | caught, EndsAsRuled |
| tC2 Stop does nothing until the timer has run one unit | _untick, _switch, _twotasks, tA | survives (no T row requires Stop to end the timer; 6.2 only) |
| tC4 the entered minutes are taken off the end, not counted from the start | _untick, _switch, _twotasks, _ticks, tA | caught, CorrectEndsAtM |
| tD1 rule 3 writes the segment but leaves `run` on | tA, tB | caught, NoOverlap |
| tD2 a local tick in the timer's first unit leaves the timer on | _untick, _switch, _twotasks, tA | caught, RunningNotDone |
| tD3 start looks only at ticks from other installs | _untick, _switch, _twotasks, tA | caught, RunningNotDone |

In total 20 planted bugs, 18 of them new. No survivor changes behaviour a guarantee row speaks about. `tA16` is caught only with two installs and two tasks; among the shipped configs that is the big ones (`WaypointTimer`, `_skewB`, `_noskew`, `_switch2`), which list `OneTimer`.

---

## REVIEW7.md status

| # | Status | Reason |
|---|---|---|
| Major 1 day name and part headings | Fixed | 10.2 gives the two day texts, the four headings (shown also when empty), the 6.5 label and "Save", and the Settings folder line. The To-do view has the same gap in small: minor 6. |
| Minor 1 "now" and queue place of the 6.3 edit | Fixed | 1.8: last step of the read pass, same "now", before any waiting action. Residual in the pass that ends 1.10 mode: minor 2. |
| Minor 2 out-of-range `m` in 6.5 | Fixed | Refused: "Otherwise nothing happens and the question stays". What "holds an integer" means is open: minor 4. |
| Minor 3 task view content | Fixed | 10.7: everything the card shows, plus the listed controls. |
| Minor 4 large timer display | Fixed | 10.4: on the running card and that task's view, nowhere else; so not shown for a run on a done task. |
| Minor 5 closing of panel and note | Fixed | 5.3 and 8.5 have closing rules. A dropped "Keep" contradicts section 3: minor 5. |
| Minor 6 control characters | Fixed | 0.3 replaces them by a space before cleaning. |
| Minor 7 0.4 against counts | Fixed | 0.4 is limited to minutes; counts are plain digits. |
| Minor 8 "lands on the next day" thinly checked | Fixed | `_3days` now has budgets 1, 1, 2; mutant `md` is caught by `OfferSound`. |
| Minor 9 un-tick half of `TickEndsOnlyOwn` | Fixed | `_twotasks` catches mutant `tc`. |
| Minor 10 visibility not declared | Fixed | The "Not in the model" line names it. |
| Minor 11 HARNESS S4 and T6 after lost lines | Fixed | Layer 4 asserts them only in runs where no fault destroyed a line. S3 and T3 need an exclusion or a rule change: blocker 1. |

REVIEW7 nitpicks, briefly: 2 (section 11 "same"), 3 (folder interface), 4 (step properties in layer 2), 5 ("a log is missing"), 7 (own log unreadable mid-pass) are fixed. 1 is partly fixed (nitpick 5). 6 is partly fixed (`<now>` in decimal, paragraph shortened; the rest is minor 3 and nitpick 10). 8 is not fixed (nitpick 10).

Verdict: 1 blockers, 0 majors, 7 minors, 10 nitpicks
