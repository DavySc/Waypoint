# Waypoint spec: twenty-fourth adversarial review

0 blockers, 0 majors, 2 minors, 15 nitpicks (13 carried over, 2 new).

- REVIEW23's two minors are fixed as written. The fix for minor 1 (the definition of "input" in 0.7) opens both minors below.
- I found no scenario that breaks a guarantee row (S, M, T, U) outside its stated exceptions.
- No planted bug that touches a guarantee row survived in the shipped configs.
- Minor 2 rests on Android platform behaviour that I could not run here; treat it as needing a check on a device.

Nothing in `/home/user/erga-spec/` was modified and no trace files were left there. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review24/`:
- `/tmp/claude-0/s/749414063744/scratchpad/review24/base/`: copies of the models and configs, rerun outputs `out-<config>.txt`, `summary.txt`, and the reviewer configs `tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS`, `S3ops` from earlier rounds
- `/tmp/claude-0/s/749414063744/scratchpad/review24/m/<name>/`: one folder per mutant with its TLC output
- `/tmp/claude-0/s/749414063744/scratchpad/review24/m1.out` to `/tmp/claude-0/s/749414063744/scratchpad/review24/m5.out`: mutation summaries
- `/tmp/claude-0/s/749414063744/scratchpad/review24/scripts/`: `mut.py`, `m1.py` to `m6.py`

## Reproduction of section 11

| Row | Result |
|---|---|
| WaypointStore | 1,307,648 distinct, pass. Reproduced. |
| WaypointStore_clones | 152,580, pass. Reproduced. |
| WaypointStore_careless | `WriteWins` (S3) violated. Reproduced. |
| WaypointStore_wallclock | `WriteWins` (S3) violated. Reproduced. |
| WaypointMove | 27,000, pass. Reproduced. |
| WaypointMove_zero | 1,764, pass. Reproduced. |
| WaypointMove_3days | 1,764, pass. Reproduced. |
| WaypointMove_sourceonly | `BlueIsSafe` (M4) violated. Reproduced. |
| WaypointUndo | 10,440, pass. Reproduced. |
| WaypointUndo_2tasks | 160,000, pass. Reproduced. |
| WaypointTimer_untick | 51,059, pass. Reproduced. |
| WaypointTimer_switch | 190,178, pass. Reproduced. |
| WaypointTimer_twotasks | 29,915, pass. Reproduced. |
| WaypointTimer_ticks | 1,305,239, pass. Reproduced. |
| WaypointTimer_jumpsS | 3,743,211, pass. Reproduced. |
| WaypointTimer_jumpsR | 34,209, pass. Reproduced. |
| WaypointTimer_jumpsD | 613,341, pass. Reproduced. |
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Devices, tasks, `MaxT`, `MaxStarts`, `MaxDone`, skew, `Jumps` and the property lists in each `.cfg` match the table rows. |

- The four models and all configs are byte-identical to the round 23 copies, as the brief says.
- Every "checked" row has its property in at least one `.cfg`. T7 (`NoDoubleCount`) is only in `_noskew`, as the table says. The three small-config-only properties are in the configs section 11 names.
- TLC reports version 2026.12.06, as section 11 says.
- `diff` against the `*.before-r23.md` files shows exactly the changes the brief lists and nothing else.

---

## BLOCKER

None.

What I tried against the changed rules without finding a break:

- **Row U3, new wording.** Each of these fills the slot and is on offer right after an edit that was written and applied; the stamp is above every cache entry, so the write wins locally:
  - a length change (3.3, and "Use N" of 8.5);
  - a delete (3.5, also with the timer rule);
  - a move to another day or to or from the To-do list (3.6 and 5.6).
  
  A raw value that is not allowed (a `len` of "abc", a broken `place`) gives `before` = the effective value and stays inside the row. Creating a task and same-day `place` writes empty the slot, as the row says.
- **Row U2 and its new cell.** The step-1 drop still needs `before` = `after`, reachable only through an invalid raw value; the row holds trivially there, and the cell now says the model cannot reach it.
- **0.1, step move "at the end".** One outcome each for:
  - the moved step gone;
  - s gone;
  - a foreign step appended during the wait;
  - the task no longer visible;
  - the move having become "the place it already has".
- **0.7, input as the "other action".** One outcome each for a dirty title followed by:
  - a digit in the length field;
  - a dropped character in a full number field;
  - Backspace in an empty create input;
  - a paste of the same text;
  - Enter in a non-dirty field (fields are controls by 1.10, so "using any other control" covers it);
  - a commit that stops at 1.12 step 2 (the typed character is not entered);
  - a commit that fails at step 5 (fields are disabled).
- **0.7, what is no longer a user action.** A click into a field, arrow keys, selecting and Ctrl+C now commit nothing. "Cannot use this folder" (3.10, "until the user's next action") stays through them and goes away with the first typed digit.
- **S, M and T rows.** Text and models are unchanged; the reruns pass.

---

## MAJOR

None.

- Every "checked" cell has its property in a config, and each property I targeted can fail (see the mutation table).
- The U2 cell now declares the one clause it does not check; the U3 cell declares creating a task. Section 11 declares `deleted` and failed steps of 1.12 as outside `WaypointUndo`.

---

## MINOR

**1. "Input" is now a closed list of three verbs, but "dirty" is set by any change of content. [read]**

- Rule: 0.7, the sentences added this round, against 0.7's second paragraph.
- Sentence A (new): "Input in a field is typing, pasting or deleting in it (cutting is deleting), also when that leaves the field's content as it was".
- Sentence B (old): "A field is dirty from the moment the user changes its content".
- Sentence C (old): "So at most one field that edits an existing value is dirty at a time."
- 0.7 itself calls the field "an ordinary text field". Such a field changes content in ways that are not typing, pasting or deleting:
  - the field's own undo or redo (Ctrl+Z);
  - selected text dragged and dropped onto it;
  - a word replaced by the keyboard's suggestion, autofill or dictation on Android.
- Scenario:
  1. The task view is open. The title field is dirty ("Buy oat milk").
  2. The user selects "oat" in the title and drags it into the length field, or presses Ctrl+Z in a length field that was edited earlier.
  3. Another device deletes the task, or the app closes; 0.7 discards dirty fields.
- Reading 1: the fields accept exactly the three verbs, so step 2 changes nothing. No line.
- Reading 2: step 2 changes the length field's content, so by B it is dirty; by A it is not input, so the title is not committed. Two fields that edit existing values are dirty, against C, and 0.7 gives no order for committing them at the next action.
- Reading 3: any change of content is input. The title is committed in step 2: one line.
- Smaller cases of the same kind, each with a "commit now" and a "no commit" reading:
  - a key that enters no character (Shift alone, a dead key, a composing keystroke of an input method): is it "typing"?
  - a paste with an empty clipboard;
  - a cut with nothing selected.
- Why MINOR and not MAJOR: plain typing, pasting and deleting have one reading, and the split needs a second field touched by an unusual gesture while another is dirty.
- Fix: define input by its effect, for example "anything the user does in a field that changes or would change its content: a key that enters a character, pasting, deleting, cutting, the field's own undo or redo, text dropped on it or put in by the keyboard". Or state that fields offer no way to change content other than the three named.

**2. 0.7 now makes input that changes nothing commit, and the Android interface STACK names cannot reliably see such input or tell it from caret movement. [read; platform behaviour not run here]**

- Rules: 0.7 (new: "deleting in an empty field, pasting the text already there" are input; "moving the caret, selecting and copying are not input"), STACK "What goes where" (new: "an interface reports each input in a field … also input that leaves the content as it was"), STACK "Open points", HARNESS "Not covered".
- STACK's Android interface is Kotlin with Jetpack Compose. A Compose text field reports through one callback, which fires when the text, the selection or the composition changes:
  - Backspace in an empty field changes none of them, so the callback does not fire. Android's key-event documentation says a soft keyboard need not send key events at all.
  - A paste of the same text over a selection changes only the selection. The callback sees the same thing as when the user collapses the selection with a tap, which 0.7 says is not input.
- The Windows interface is custom-drawn and handles keys and paste itself, so it sees all of these.
- Scenario:
  1. The same gestures on both devices: the title field is dirty; the user puts the caret in the empty create-step input and presses Backspace on the soft keyboard.
  2. Another device's delete of the task arrives.
- Windows: the Backspace is reported, the title is committed in step 1, one line is in the log.
- Android, built from STACK with the standard callback: nothing is reported, the title is discarded in step 2, no line.
- An Android interface that forwards every callback as input errs the other way: it commits on caret movement, which 0.7 now forbids.
- No layer would notice. HARNESS "Not covered" excludes "that each interface reports what the user did (each input in a field …)", and the core is correct in both builds.
- STACK's "Open points for the building session" lists Android folder access and not this.
- Why MINOR: the same narrow sequence as REVIEW22 minor 2 and REVIEW23 minor 2. I chose MINOR over NITPICK because the result is a difference in the logs between the two shipped apps, and because the rule may not be implementable as written on one of them. My confidence in the platform claim is moderate: with the common Google keyboard a key event for Backspace in an empty field does arrive in practice, but nothing guarantees it.
- Fix: either add an open point to STACK ("Android: detecting input that changes nothing, and telling a paste of the same text from a selection change, needs an own input connection and clipboard handling; verify"), or drop the no-change cases that an interface cannot see from 0.7.

---

## NITPICK

1. **The conditional in `Switch` is still dead** (REVIEW23 nitpick 1). Model unchanged. `tSwitchCondDropped` passes again with identical counts (190,178, 29,915; `tJS` 898,314).
2. **The limit's parentheses are still incomplete** (REVIEW23 nitpick 2). Text unchanged.
3. **"The control it used" when the action used no control** (REVIEW23 nitpick 3). 0.1 and 0.7 unchanged. The new text makes it slightly worse: "input in another field" is now an "other user action", and its "control" is the field.
4. **Discard principle against create-task inputs** (REVIEW23 nitpick 4). Unchanged.
5. **HARNESS excludes S3 more widely than SPEC** (REVIEW23 nitpick 5). Unchanged and harmless.
6. **The `[assumed]` paragraph cites wording 1.7 does not have** (REVIEW23 nitpick 6). Unchanged.
7. **The first-take conjunct in `WriteWins`** (REVIEW23 nitpick 7). Model unchanged and harmless.
8. **1.9 "run at once" inside a user action** (REVIEW23 nitpick 8). Unchanged.
9. **A deleted cache shown for up to 30 seconds** (REVIEW23 nitpick 9). Unchanged.
10. **1.9 "the first read pass that reads a log"** (REVIEW23 nitpick 10). Unchanged.
11. **1.10 "is ended by a cache error" against the last step** (REVIEW23 nitpick 11). Unchanged.
12. **0.1 "had to wait" has no stated boundary** (REVIEW23 nitpick 12). Unchanged.
13. **10.1 does not order "generates the install id" and "stores the path"** (REVIEW23 nitpick 13). Unchanged.
14. **The definition of input sits in the middle of the commit rule (new).**
    - "That commit is a user action of its own" now follows three inserted sentences about input and the caret; its antecedent is four sentences back.
    - "input that leaves the content as it was (a character a number field drops)" is used in 0.7's second paragraph, before the third paragraph defines input, and the example is given twice.
    - A careful reader resolves both. Moving the definition to the start of 0.7 would remove the detour.
15. **0.1 does not say what content a waiting input acts on (new; the rule is older, the round made input a user action).**
    - A non-dirty title field shows "A". A read pass that is running brings "B". The user types "x" during the pass.
    - 0.1 carries the input out after the pass, and 0.7 says a non-dirty field "shows that value as it is at every refresh".
    - SPEC alone allows "Ax" (the text the user typed into) and "Bx" (the value at the action's turn).
    - STACK settles it for the build ("with the text now in the field", so "Ax"). SPEC could say the same in half a sentence.

---

## Mutation coverage

Configs: the shipped small ones. "T small" means `_untick`, `_switch`, `_twotasks`, `_jumpsR`, `_jumpsD` and the reviewer configs `tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS`. The base models pass all of them; `S3ops` (WaypointStore with 3 lines and 1 key) passes with 16,017,316 states.

| Planted bug | Config | Result |
|---|---|---|
| mMoveLandsFixed: Move gives the moved task a start time | Move, 3days, zero | caught, OfferSound |
| mOverFromUndoneOnly: "over" is computed from tasks that are not done | Move, 3days, zero | caught, OfferComplete |
| mOnlyLargestOffered: only the longest task of the day is offered | Move, 3days, zero | caught, OfferComplete |
| mBlueDstUsesSrcBudget: blue tests the next day against the source day's budget | Move, 3days, zero | caught, BlueExact |
| mBlueSrcIgnoresOthersOnDay: blue does not test the source day | Move, 3days, zero | caught, BlueExact |
| mMoveOfferedOnLastDayToTodo: a task on the last day is offered and lands on the To-do list | Move, 3days, zero | caught: TLC stops with an evaluation error in BlueExact (budget of a day that does not exist) |
| uChainedBeforeKept: a change made while an offer stands keeps the older `before` | Undo, 2tasks | caught, UndoFresh |
| uWithinDayKeepsSlot: a `place` change within a day leaves the slot instead of emptying it | Undo, 2tasks | passes with identical state counts; equivalent (the kept slot has an old stamp and can never be on offer; section 11 declares the rebuild case as outside the model) |
| uUndoSameStamp: Undo writes with the stamp already in the cache | Undo, 2tasks | caught, UndoRestores |
| uToDayAGivesNoSlot: a move to day A or the To-do list fills no slot | Undo, 2tasks | caught, OfferedAfterChange |
| uExpireKeepsUnoffered: closing the app empties only the slots on offer | Undo, 2tasks | passes with identical state counts; equivalent for the same reason |
| uUndoPlaceEmptiesLenSlotToo: Undo empties every slot of the task | Undo, 2tasks | caught, UndoRestores |
| sEditMarksReadNoApply: writing a second line with value 2 marks it read without applying it (a variant of a REVIEW22 bug; repeated by oversight) | clones, Store | caught, CacheIsFold |
| sStampIgnoresForeignL: `L` counts only when the greatest entry is the install's own | clones / Store | pass (one id: equivalent) / caught, StampFresh |
| sApplyTieSmallerValue: on a full stamp tie the stored value is kept | clones / Store | caught, CacheIsFold / pass (no ties without a shared id) |
| sR2OnlyGreaterId: reads between append and apply are barred only for logs of a greater device | clones / Store | pass (S3 is not claimed there) / caught, WriteWins |
| sMaxLCByLOnly: `(L, C)` is taken from an entry with the greatest `l`, whatever its `c` | clones / Store | pass (one key: equivalent) / caught, ClockCovers |
| sR1LastLineOnly: the R1 guard alone asks for the last own line only (REVIEW22 changed `OwnDone` for R1 and R2 together) | clones, Store / `S3ops` | passes with identical state counts / caught, WriteWins. Equivalent at the shipped size: an edit needs fewer than 2 lines in the log. In the app the two tests are the same (`pos` = length). |
| tStartLastEndSameTaskOnly: `E` of 6.1 counts only segments of the task being started | T small | caught, NoOverlap (`_jumpsD`, `tJS`). Passes the one-task and no-jump configs, as it should. |
| tStopStampNotFresh: a stop writes `run` off with the stamp of the start | T small | survives everywhere. The timer model delivers one install's `run` values in written order, so the stamp of an "off" value decides nothing in it. Section 6's limits declare this. Stamp freshness is S3 and `StampFresh` in `WaypointStore`. Same class as REVIEW13 `tP9`. Not a finding. |
| tSeeNoClockMerge: reading another run does not raise this install's stamp counter | T small | caught, OneTimer (`_jumpsR`, `tA`, `tB`, `tD`, `tE2`, `t0N`) |
| tSeeIdleSkipsSeen: an idle install that reads one run value marks all later ones as read | T small | caught, OneTimer (`_jumpsR` only; needs two starts on the other install) |
| tCorrectFromNow: a correction with m > 0 ends at now | T small | caught, CorrectEndsAtM (`_untick`, `_switch`, `_twotasks`, `tA`, `t0N`, `tJ1`, `tJS`) |
| tLearnEndsOnUntickToo: any `done` value read for the timed task ends the timer | T small, `_ticks` | caught, LearnEndsOnlyIfDone (`_ticks`, `tD`) |
| tLearnOtherTaskEnds: a tick read for any task ends the timer | T small | caught, LearnEndsOnlyIfDone (`_jumpsD`), EndsAsRuled (`tE2`) |
| tSwitchToDoneTask: a switch may go to a task known to be done | T small | caught, RunningNotDone (`_switch`, `_twotasks`, `_jumpsD`) |
| tSeeEndsAtOwnStartPlus: rule 3 ends at the later of the other run's start and now | T small, `_ticks` | caught, EndsAsRuled (`_ticks`, `tA`, `tB`, `tD`, `tE2`, `t0N`) |
| tSegOnlyForRule3: a segment is written only for a rule-3 end, also with zero length | T small | caught, Exact and SegsPositive (all but `_jumpsD`, `tJ1`, `tJS`, where neither is claimed or reachable) |
| tSwitchNewStartBeforeEnd: a switch starts the new run at now, ignoring `E` and the old end | T small, `_jumpsS` | caught, NoOverlap (`_jumpsS`, `tJS`) |
| tSwitchCondDropped (REVIEW22, rerun for nitpick 1) | `_switch`, `_twotasks`, `tJS` | passes with identical state counts; equivalent |

- In total 30 planted bugs: 25 caught, 1 survives (no guarantee row is checked through it in this model; declared), 4 equivalent.
- Every caught timer bug is caught by at least one shipped config.
- Apart from the two marked rows, none repeats a bug from the REVIEW15–23 tables as far as I compared; I did not compare line by line against REVIEW3–14.

---

## REVIEW23.md status

| # | Status | Reason |
|---|---|---|
| Minor 1: "input in another field" undefined (caret keys, selection, copy, click) | Fixed | 0.7 now defines input as typing, pasting or deleting and says that putting the caret in a field, moving it, selecting and copying "are not input and are not user actions". The REVIEW23 scenario has one outcome: no commit. Residue: minors 1 and 2 above. |
| Minor 2: STACK and HARNESS still said "a change of a field's content" | Fixed | STACK: "reports each input in a field (typing, pasting, deleting; also input that leaves the content as it was) with the text now in the field". HARNESS layer 3 and "Not covered" say the same. Residue: minor 2 above. |
| Nitpick 1: dead conditional in `Switch` | Not fixed | Model unchanged; confirmed again by TLC. |
| Nitpick 2: the limit's parentheses | Not fixed | Text unchanged. |
| Nitpick 3: "the control it used" without a control | Not fixed | SPEC 0.1 and 0.7 keep the wording. |
| Nitpick 4: discard principle against create-task inputs | Not fixed | Text unchanged. |
| Nitpick 5: HARNESS excludes S3 more widely | Not fixed | Unchanged and harmless. |
| Nitpick 6: the `[assumed]` paragraph cites wording 1.7 does not have | Not fixed | Text unchanged. |
| Nitpick 7: the first-take conjunct in `WriteWins` | Not fixed | Model unchanged and harmless. |
| Nitpick 8: 1.9 "run at once" inside a user action | Not fixed | Text unchanged. |
| Nitpick 9: a deleted cache shown for up to 30 seconds | Not fixed | Text unchanged. |
| Nitpick 10: 1.9 "the first read pass that reads a log" | Not fixed | Text unchanged. |
| Nitpick 11: 1.10 "is ended by a cache error" against the last step | Not fixed | Text unchanged. |
| Nitpick 12: 0.1 "had to wait" has no boundary | Not fixed | Text unchanged. |
| Nitpick 13: 10.1 order of id and path | Not fixed | Text unchanged. |
| Nitpick 14: 0.1's step-move clause had no "at the end" case | Fixed | "the step it was dropped before, if it was not dropped at the end". A move to the end is tested on the moved step only. |
| Nitpick 15: U2's cell said "checked" for the Undo that step 1 drops | Fixed | "checked, except an Undo whose write step 1 dropped, which the model cannot reach". |
| Nitpick 16: U3 kept the wording U2 lost | Fixed | U3: "its edit was written and applied (steps 5 and 6 of 1.12 succeeded)"; HARNESS layer 4 says the same. |

Verdict: 0 blockers, 0 majors, 2 minors, 15 nitpicks
