# Waypoint spec: ninth adversarial review

No blocker, one major, 5 minors, 9 nitpicks. REVIEW8's blocker and all seven of its minors are fixed as reported; three of the fixes left a smaller gap behind, listed below. The major is new: 0.7 introduced number fields, but no rule says when a typed change to a title, length or budget becomes an edit, so two literal implementers write different log lines for the most common action.

Nothing in `/home/user/erga-spec/` was modified. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review9/`: `base/` (copies and outputs of the reruns), `cfgs/` (my configs), `m/<name>/` (one folder per mutant with TLC output), `muts.py`, `muts3.py`.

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
- The models and `.cfg` files are unchanged since REVIEW8 (file dates).

---

## BLOCKER

None found.

- I tried to rebuild REVIEW8's blocker against the new rules. With an unreadable own-id log the pass now stops and the app is in "Folder unavailable", so no edit can be made. With an absent one, the case is the new known limit, and S3 and T3 point at it.
- I looked for a way to lose own lines without a cache rebuild (shrunk or replaced own log, folder round trip, missing own log at a periodic pass). In each the cache keeps the lines, so stamps and `E` do not go back.

---

## MAJOR

**1. No rule says when a typed change becomes an edit. [read]**

- Rules: 0.7 (new), 3.2, 3.3, 3.8, 3.9, 7.1, 10.2, 10.7.
- 0.7 says "an action that needs the value then does nothing", so an action separate from typing exists. Only 6.5 names it (a "Save" control). For the length, the budgets, the task title and a step title no control or moment is given.
- Scenario: a task has `len` 30. The user opens the task view, clears the length field and types "45".
  - Reading A (the edit is made each time the field's content changes, the default idiom in Compose): empty field, nothing; "4" writes `len = 4`; "45" writes `len = 45`. Two lines in the log. The card shows "Changed from 4 min · Undo".
  - Reading B (the edit is made on Enter or when the field loses focus): one line. The card shows "Changed from 30 min · Undo".
- The same holds for a title ("B", "Bu", "Buy" as three lines against one) and for a budget (seven-element array rewritten per keystroke).
- The logs differ byte for byte and the Undo text differs, on the main path of the product.
- Why MAJOR and not MINOR: I was unsure, and took the more severe because it changes log files for every title and length edit. REVIEW3 left "input details" to the canvas, but the moment of commit is not a matter of looks.
- 3.2 has the same gap in small (what submits the create-task input), with less room for two readings.

---

## MINOR

1. **1.10 "attempt" leaves three cases open. [read]**
   - Sentences: "Every 30 seconds the app makes an attempt: the startup steps of 1.8 from 'create the default folder' on." and "If the repair succeeded and the pass did not stop at an own-id log, the mode ends before the pass's last step".
   - Case a, the repair fails in an attempt (the parenthesis names it: a folder that can be read but not written).
     - Reading A: the attempt stops there; no read pass; the screen stays frozen.
     - Reading B: all steps are tried, so the read pass runs and the screen follows other devices every 30 seconds. "If the repair succeeded and the pass …" suggests the pass can run after a failed repair.
     - Under B a read pass can run while the own log ends in a line that lacks only its `\n` (1.12 step 5, short write). Foreign lines are applied first, the repair later completes the own line, and it is applied after them. That is the order S3's row says fails ("with a read pass inside 1.12").
   - Case b, the repair succeeds and the pass cannot list the folder. By the quoted condition the mode ends and 6.3 is evaluated; by the first sentence of 1.10 the mode is entered. Not said which.
   - Case c, the repair's own append or flush of `\n` fails (disk full). The entry list has "an append or flush to the own log fails (1.12)", which is the edit, not the repair. At startup a literal implementer shows no banner; every action then stops at 1.12 step 2 without any effect or message.

2. **Scope of the two exceptions in section 3. [read]**
   - Section 3: "If 1.12 stops without writing, the action has no effect of any kind (the two exceptions are in 7.3 and 8.5)". 7.3: "it empties the slot, also when 1.12 step 1 drops the write". 8.5: "closes after either tap, also when 1.12 step 1 drops the write".
   - Reading A: the slot is emptied and the note closes on every tap, also when 1.12 stops at step 2 or 3 or fails at step 5.
   - Reading B: only a step 1 drop is excepted; after a step 2 stop the Undo offer and the open note stay.
   - Scenario: the own log was deleted by the sync tool; the user taps Undo. Step 2 stops. Under A the offer is gone and nothing was undone; under B a second tap works.

3. **A plausible `E` bug survives every shipped config. [TLC]**
   - Mutant `t3`: `E` of 6.1 counts only segments written by a user action, not those written by 6.3 (an implementation that keeps `E` in a variable updated on Stop).
   - It changes what T3 speaks about: after a timer is ended by rule 3, the clock goes back and a new timer starts inside the earlier segment.
   - It passes `_untick`, `_switch`, `_twotasks`, `_ticks`, `_jumpsS` (run). It cannot fail in `_jumps1`, `_jumpsU` (one install, no 6.3 end) or `_jumps2`, `_jumps3` (one start per install), nor without jumps.
   - A config of my own catches it: 2 installs, jumps to 0 or 1, 2 starts, time frozen, second install starts once; 3,568 states, base passes, mutant fails `NoOverlap` in 8 steps.
   - The T3 row is honest that `max(now, E)` is checked in one-install configs only, so this is a coverage gap, not a false claim.

4. **HARNESS layer 4 does not exclude a damaged own line followed by a cache deletion. [read]**
   - Layer 4 injects "lines are damaged on disk" and "the cache is deleted", and asserts T3 and T4 after every step.
   - Its exclusions are "T4 not after a cache rebuild with a log missing" and "S3 and T3 not for an install whose cache was rebuilt after lines it made were lost from the folder".
   - Scenario for T4: install X times a task for 10 minutes and stops. The segment line is damaged in X's log. The cache is deleted and rebuilt. Recorded time is 0, time taken off is 0, the timer ran 10 minutes. No log is missing, so the assertion runs and fails.
   - Scenario for T3: same, then the clock is set back and a new timer starts inside the old segment, which other installs still hold.
   - SPEC's third known limit names two causes in its parenthesis ("its own log was lost, or was left out at a folder change"); damage, and a shrunk or replaced own log, are further causes. A careful reader takes the main clause to cover them; the simulator's exclusion list is what needs the words.

5. **3.6 names drop targets that 10.2 does not put on one screen. [read]**
   - 10.2 (new): "There are controls to go to the Day view, the To-do view and Settings", and the Day view is "one day".
   - 3.6 drops a task "onto the To-do list" or "onto part `p` of day `D`".
   - Reading A: the To-do list is visible beside the day, so both drops work. Reading B: the views replace each other, so a To-do task can never be put on a day, and a task can leave a day only through the panel.
   - Whether the list is beside the day is layout, and the canvas may settle it; but which drops exist is behaviour, and the rule book does not say.

---

## NITPICK

1. **0.7 details.** Not said: whether a pasted "12a" is refused or filtered to "12"; whether the 6.5 field starts empty (the sentence on prefilled fields covers lengths and budgets only); a correction above 9999 minutes cannot be typed.
2. **Section 11.** `_twotasks.cfg` also lists `CorrectEndsAtM`; the text names three configs. Open since REVIEW8.
3. **U3 row.** It names `deleted`; the model has `place` and `len` only. The "Not in `WaypointUndo`" list does not mention it.
4. **S1 "can be deleted at any time".** Three known limits say a rebuild can lose lines for good. The row reads as if deletion were harmless.
5. **"First run" is still undefined** for a crash between storing the install id and storing the folder path.
6. **HARNESS against SPEC.** Layer 4 says "a cache rebuild with a log missing"; SPEC's limit says "missing from the folder or cannot be read".
7. **10.4 with `run.start` ahead of the clock.** The large display counts down from more than `len`, while text 2 clamps elapsed minutes to 0 and shows "N left" with N = `len`.
8. **10.2 navigation.** Not said what the previous-day and next-day controls do at 1970-01-01 and 9999-12-31, or what happens to an open panel or task view when the day is changed.
9. **1.7.** A log listed and then gone before it is opened is both "in the folder and cannot be opened" (the mode, if own-id) and "no longer in the folder" (ignored).

---

## Mutation coverage

Configs: shipped small configs, plus mine:
- `tA`: 2 installs (skew 0, 2), 1 task, time 0–2, 1 start, 1 done-change, all properties; 103,195 states.
- `tB`: 2 installs (skew 0, 2), 2 tasks, time 0–1, 1 start, no done-change; 9,378 states.
- `tJc`: 2 installs, jumps to 0 or 1, 1 task, time 0, 2 starts, second install publishes one run value; 3,568 states.
- Two larger jump configs (`tJ2`, `tJ0`) did not finish in 15 and 25 minutes for the base model and are not used as evidence.

| Planted bug | Config | Result |
|---|---|---|
| s1 an own line with the same `l` as the cached own entry is taken for a duplicate | Store, clones | caught, CacheIsFold |
| s2 counter test reversed (`c + 1` when the clock leads, 0 when `L` leads) | Store, clones | caught, StampFresh |
| s3 `(L, C)` taken only from entries written by other ids | Store, clones | caught, StampFresh |
| s4 reading a foreign log stops at its first damaged line | Store, clones | caught, Converges |
| m1 a task's length is capped at the day's budget in the load | Move / 3days | pass (equivalent: no length above a budget) / caught, LoadCountsAll |
| m2 the only task of a day is not offered | Move / 3days | pass (equivalent: one task cannot exceed a budget) / caught, OfferComplete |
| m3 blue source test leaves done tasks out of the load | Move, 3days | caught, BlueExact |
| m4 blue source test uses the next day's budget | Move, 3days | caught, BlueExact |
| u1 Undo back to the To-do list empties the slot and writes nothing | Undo | caught, UndoRestores |
| u2 a stale slot is not overwritten by a new change | Undo | caught, OfferedAfterChange |
| u3 a manual change back to the slot's `before` is taken for an Undo | Undo | caught, OfferedAfterChange |
| t1 a switch publishes the new run under the old task | _switch, _twotasks, _jumpsS | caught, RunPublished |
| t2 a tick dated before the timer's start ends the timer at now | tA, _ticks | caught, EndsAsRuled |
| t3 `E` ignores segments written by 6.3 | _untick, _switch, _twotasks, _ticks, _jumpsS, tA / tJc | **survives** / caught, NoOverlap (minor 3) |
| t4 a correction equal to the whole elapsed time is refused | _untick, _switch, _twotasks, tA | survives (no T row requires a correction to be accepted; 6.5 only) |
| t5 a tick dated in this device's future is ignored | tA, _ticks | caught, RunningNotDone |
| t6 the end is not clamped to the start | tA, tB, _ticks | caught, SegsPositive |

In total 17 planted bugs, all different from those in REVIEW3–8. One survivor (`t3`) changes behaviour a guarantee row speaks about. `t4` survives because `CorrectEndsAtM` is conditioned on the model's own `Correct` action, so a narrower guard cannot fail it.

---

## REVIEW8.md status

| # | Status | Reason |
|---|---|---|
| Blocker: own lines outside the own log, rebuild breaks T3 and loses an edit | Fixed | 1.7 stops the pass at an unreadable own-id log and 1.10 blocks edits. The absent-log case is a declared limit; S3 and T3 point at it; HARNESS excludes it. Residue: wording for damaged lines (minor 4). |
| Minor 1 missing own log at a periodic pass | Fixed | 1.7: "ignored, the own log included". 1.12 step 2 then recreates it. |
| Minor 2 6.3 in the pass that ends the mode | Fixed | 1.10: the mode ends before the pass's last step, so 6.3 runs in that pass; a foreign log left unread does not matter. New open cases in the rewritten text: minor 1. |
| Minor 3 3.10 with an unlistable current folder | Fixed | Step 2: nothing is copied; an unreadable same-name file in `F` counts as different. |
| Minor 4 number entry | Fixed | 0.7 defines digits, length, empty field and the prefilled text. It exposes the missing commit moment: major 1. |
| Minor 5 8.5 against section 3 | Fixed | Section 3 names the two exceptions; 8.5 covers the step 1 drop. Scope for other stops: minor 2. |
| Minor 6 To-do headings and empty groups | Fixed | 4.1 gives the four headings and hides an empty group. |
| Minor 7 controls named nowhere | Fixed | 10.2 lists navigation and close controls and the create-task inputs. Drop targets across views: minor 5. |

REVIEW8 nitpicks, briefly: 1 (M2 row), 2 (S1 deletion noted in section 11), 4 (default folder retried), 6 (section 9), 7 (8.5 N' and running card), 8 (HARNESS exit and restart), 9 (repair after the current pass) are fixed. 3 and 5 are open (nitpicks 2 and 5 here). 10 was not rechecked.

Verdict: 0 blockers, 1 majors, 5 minors, 9 nitpicks
