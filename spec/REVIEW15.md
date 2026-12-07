# Waypoint spec: fifteenth adversarial review

No blockers, no majors, 3 minors, 9 nitpicks. All four REVIEW14 minors are fixed. Two of the new minors are leftovers of the new 10.2 sentences; the third is a gap in the Undo model that no earlier round planted a bug for. I found no guarantee row (S, M, T, U) that a scenario breaks outside its stated exceptions, assumptions and known limits.

Nothing in `/home/user/erga-spec/` was modified. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review15/`: `base/` (copies and rerun outputs `out-<config>.txt`), `cfgs/` (extra timer configs), `m/<name>/` (one folder per mutant with TLC output), `scripts/` (`run.sh`, `baseall.sh`, `mut.py`, `m1.py`, `m2.py`), and `m1.out`, `m2.out` (mutation summaries).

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
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Constants, skew, `Jumps` and property lists in each `.cfg` match the table rows. |

- TLC reports version 2026.12.06, as section 11 says.
- Every "checked" row has its property in at least one `.cfg`.
- All `.tla` and `.cfg` files are byte-identical to the round 14 copies.

---

## BLOCKER

None.

What I tried against the changed rules:

- **Restore of app-private storage (second `[assumed]` paragraph).** I walked four layouts:
  - Own log in a shared folder outside app storage: the startup pass re-reads everything from the older `pos`, the resume test passes on the unchanged prefix, and S1–S3 hold in the reworded form.
  - Own log in the default folder, so it rolls back too: inside the limit on lost own lines.
  - Folder path rolled back to an earlier folder, then changed forward again: the newer own log arrives as a `.from-` copy and is read as an own-id log; stamp reuse is inside the same limit.
  - A foreign log unreadable at the first pass after the restore: a timer can be ended by a tick that a later line had undone. This is the section 6 limit on a rebuild, which the paragraph extends to a restore.
- **REVIEW14 minor 1 scenario** (restore to Monday after reading a line with `l` = Wednesday noon, foreign log gone). S1 and S2, read as the paragraph says, are true.
- **10.2.** I walked every pair of {task view, panel, note} with each opening and closing order, with a dirty edit field and a dirty create-step input. All pairs have one outcome except the two cases in minors 1 and 2.

---

## MAJOR

None.

---

## MINOR

**1. Opening a task view while another task view is open is not defined. [read]**

- Rules: 10.2 (new sentences), 0.7, 10.7; HARNESS layer 3.
- Sentence: "Opening a task view closes the panel and an opened note." For notes the same paragraph says "any other opened note, so at most one note is open". Nothing equivalent is said for task views.
- The case can arise by SPEC's own text: "it also closes the task view, unless the note was tapped in that task view" means a card outside the task view can be tapped while the task view is open.
- Readings, with X's task view open and the user opening Y's from Y's card:
  - Reading A: Y's replaces X's. X's closes, a note opened in it closes, and a dirty create-step input is discarded.
  - Reading B: Y's opens on top of X's. Closing Y's shows X's again, with its dirty create-step input kept.
- Same gap for tapping X's own card again: nothing happens (input kept), or close and reopen (input discarded).
- Scenario that reaches the log: X's task view is open, the user types "buy milk" in the create-step input, opens Y's task view, closes it, and presses Enter in the input if it is still there. Under B a step is written on X; under A nothing is written.
- Why MINOR: "the task view" is singular throughout, and 0.7 says "the open task view", so a careful reader takes A. It is a leftover of the REVIEW14 minor 2 fix.

**2. Tapping a note that is already open is not defined. [read]**

- Rules: 8.4, 8.5, 10.2.
- Sentences: "Tapping the note opens it" and "N is the `U` shown when the note was opened" (8.5). 8.4 calls the note text tappable with no exception for an open note. 10.2: "Opening a note closes the panel and any other opened note", so the same note is left alone.
- Readings:
  - Reading A: nothing happens; N stays.
  - Reading B: the note is opened again; N becomes the current `U`.
  - Reading C: the tap closes it.
- Scenario: the note on X is open with "Use 45 min". A read pass brings a new sample; the card now shows "· usually 50 min". The user taps the note text, then "Use".
  - A writes `len = 45`.
  - B writes `len = 50`.
  - C shows no "Use" control.
- Why MINOR: an edge case. A and B give different log lines only when `U` changed while the note was open, but C differs from both visibly at once.

**3. A user write of the same value is not in the Undo model, and section 11 does not say so. [TLC]**

- Rules: 7.1 ("If the edit wrote nothing for the field, the slot is left as it is"), 1.12 step 1, row U1, section 11 "Not in `WaypointUndo`".
- The model's `Local` has the guard `v # val[t][f]`, so a same-value action never happens in it.
- Mutant `uSameVal` removes the guard, so a same-value write goes through and fills the slot. It passes `WaypointUndo` (15,138 states against 10,440).
- Behaviour of the bug:
  1. The user changes a length from 30 to 45. The card shows "Changed from 30 min · Undo".
  2. The user commits 45 again.
  3. SPEC: the write is dropped, the slot stays, and Undo still offers 30.
  4. Mutant: a new line is written, the slot becomes `{before: 45, after: 45}`, the card shows "Changed from 45 min · Undo", and the way back to 30 is gone.
- U1 says Undo is on offer "only for the user's own latest change of that field". The offer here is for a write that changed nothing.
- `UndoFresh` cannot see it, because `last` is set by the same `Local` action.
- The "Not in `WaypointUndo`" list names five things and not this one.
- Why MINOR and not NITPICK: I was unsure, since a lenient reading of U1 ("latest write") is still satisfied. I took the more severe class because the 7.1 sentence decides what an Undo offer shows and nothing checks it. Fix: add it to the list, or add a same-value action to the model with a property that it leaves `slot` unchanged.

---

## NITPICK

1. **The conditional in `Switch` is still dead** (REVIEW14 nitpick 1). The model is unchanged.
2. **The limit's parentheses are still incomplete** (REVIEW14 nitpick 2). Text unchanged; the main clause covers the omitted ways.
3. **"The control it used" when the action used no control** (REVIEW14 nitpick 3). Unchanged.
4. **Discard principle against create-task inputs** (REVIEW14 nitpick 4). Unchanged.
5. **HARNESS excludes S3 more widely than SPEC** (REVIEW14 nitpick 5). Unchanged and harmless.
6. **The new paragraph cites wording that 1.7 does not have.** It says: wherever the book says "until the cache is rebuilt" or "is rebuilt" "(1.7, the known limits here and in section 6)". The 1.7 sentence is "Nothing ever takes a line out of the cache except deleting the whole cache (1.9)". The intent is clear.
7. **0.7 still says "closing a view".** It also says "a view the user wanted to close stays open". By the new 10.2 definition the views are the Day view, the To-do view and Settings, none of which can be closed; the task view, panel and note are not views. A reader resolves it.
8. **"Does nothing" against the commit of 0.7.** 10.2: "A control that would go to the view or day already shown does nothing." 0.7 commits a dirty edit field "immediately before any other user action: using any other control". Read together, the commit happens and the control's own action is empty. One clause would stop an early return before the commit.
9. **Tapping the day total while the panel is open.** 5.3 says the tap "opens the panel"; whether it then does nothing or closes the panel is not said.

---

## Mutation coverage

Configs: the shipped small ones, the round 13 and 14 configs (`tA`, `tB`, `tD`, `tJ1`, `tJS`), and one of mine, `tE2` (2 installs, second clock 2 ahead, 2 tasks, time 0–1, 1 start each, 1 done-change; 264,966 states). The base model passes all of them.

| Planted bug | Config | Result |
|---|---|---|
| sOwnIdSkip a line with the reader's own install id found in another file is skipped | Store / clones | pass (no shared id) / caught, CacheIsFold |
| sSameValSkip a line whose value equals the cached value is not stored | Store, clones | caught, CacheIsFold |
| sGeq merge stores the new line when it is not smaller, instead of greater | Store, clones | passes; equivalent (equal means identical) |
| sWallEq counter restarts at 0 when the clock equals `L` | Store, clones | caught, StampFresh |
| mAnyOver offers made when any day is over, not the task's day | Move, 3days | caught, OfferSound |
| mDstDouble blue destination test subtracts the length twice | Move, 3days | caught, BlueExact |
| mOfferFits a task longer than the overrun is not offered | Move, 3days | caught, OfferComplete |
| mToggleStart ticking a task clears its start time | Move, 3days | survives (no M row speaks about ticking) |
| uUndoFills Undo fills the slot with the reverse change (a redo) | Undo | caught, UndoFresh |
| uBeforeChain a new change while an offer stands keeps the older `before` | Undo | caught, UndoFresh |
| uSameVal a same-value write goes through and fills the slot | Undo | **survives** (minor 3) |
| uUndoStale Undo allowed whenever the slot is not empty, on offer or not | Undo | caught, TLC stops with an evaluation error in UndoRestores |
| uTieFills a same-stamp write from a clone updates the slot's `after` | Undo | caught, UndoFresh |
| tSeeCk rule 3 compares the other run with this install's latest stamp of any kind, not its `run` entry's | tE2 / tA, tB, _jumpsR | caught, OneTimer / pass (stamps cannot differ there) |
| tEPerTask `E` counts only segments of the task being started | tJS, _jumpsS, _jumpsD / tJ1, _twotasks | caught, NoOverlap / pass (one task, or no jumps) |
| tTickZero a local tick at the timer's start moment does not end the timer | _untick, _twotasks, tA | caught, RunningNotDone |
| tTickOther ticking any task ends the timer | _twotasks, tE2 / _untick | caught, TickEndsOnlyOwn / pass (one task) |
| tSwitchSame starting the task already timed ends and restarts the timer | _untick, _twotasks, tA, tJ1 | survives (no T row; 6.1 only; recorded time is unchanged) |
| tCorr0Keeps a correction to 0 minutes does nothing | _untick, _twotasks, tA, tB | survives (no T row requires a correction to end the timer; same class as REVIEW9 `t4`) |
| tSeeEndKeeps rule 3 skipped when the other run did not start after this one | tA, tB, _jumpsR | caught, OneTimer |
| tLearnAtOwnClock rule 1 converts the `done` time to this device's clock | tA, tD, _ticks | caught, EndsAsRuled |

In total 21 planted bugs, all new.

- `uSameVal` is the one survivor that touches a guarantee row.
- `tSeeCk` passes every shipped small config. The shipped `WaypointTimer`, `_skewB` and `_noskew` configs are `tE2` with larger bounds, so they cover it; I did not rerun them.
- `tCorr0Keeps` survives because the mutant step is a stuttering step, which `CorrectEndsAtM` (`[][…]_vars`) does not constrain.

---

## REVIEW14.md status

| # | Status | Reason |
|---|---|---|
| Minor 1: cache rollback named in one limit only; S1, S2, 1.7 false after a restore | Fixed | The new `[assumed]` paragraph makes a restore an assumption and gives one reading rule for S1, S2, 1.7 and the limits. In the round 14 scenario S1 and S2 are now true as read. HARNESS already says the simulator does not roll a cache back. Leftover: nitpick 6. |
| Minor 2: task view against an open panel or note | Fixed, with a leftover | 10.2 defines the views and says what opening a task view, the panel and a note each close. The round 14 scenario has one outcome: the note is closed. Leftover: a second task view (minor 1 here). |
| Minor 3: which day the Day view shows on coming back | Fixed | "The Day view keeps the day it last showed while another view is shown, and shows it again when the user comes back." The "Call Ana" scenario now gives `place.day` = Tuesday only. |
| Minor 4: more than one note open | Fixed, with a leftover | "Opening a note closes the panel and any other opened note, so at most one note is open." Leftover: tapping the note that is already open (minor 2 here). |
| Nitpick 1: dead conditional in `Switch` | Not fixed | Model unchanged. |
| Nitpick 2: the limit's parentheses incomplete | Not fixed | Text unchanged. |
| Nitpick 3: "the control it used" without a control | Not fixed | Text unchanged. |
| Nitpick 4: discard principle against create-task inputs | Not fixed | Text unchanged. |
| Nitpick 5: HARNESS excludes S3 more widely than SPEC | Not fixed | Unchanged and harmless. |
| Nitpick 6: "another day or another view" at the edges | Fixed | "A control that would go to the view or day already shown does nothing, as do 'previous day' on 1970-01-01 and 'next day' on 9999-12-31." See nitpick 8 for a wording remainder. |
| Nitpick 7: restored app data in two places | Fixed | The first paragraph now says "restored onto another device"; the second covers "onto the same device". |

Verdict: 0 blockers, 0 majors, 3 minors, 9 nitpicks
