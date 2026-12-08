# Waypoint spec: twenty-third adversarial review

0 blockers, 0 majors, 2 minors, 16 nitpicks (13 carried over, 3 new).

- REVIEW22's four minors are fixed. The fix for its minor 2 (0.7, input that leaves a field unchanged) opens both minors below.
- I found no scenario that breaks a guarantee row (S, M, T, U) outside its stated exceptions.
- No planted bug that touches a guarantee row survived.

Nothing in `/home/user/erga-spec/` was modified and no trace files were left there. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review23/`:
- `/tmp/claude-0/s/749414063744/scratchpad/review23/base/`: copies of the models and configs, rerun outputs `out-<config>.txt`, `summary.txt`, and the reviewer timer configs `tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS` from earlier rounds
- `/tmp/claude-0/s/749414063744/scratchpad/review23/m/<name>/`: one folder per mutant with its TLC output
- `/tmp/claude-0/s/749414063744/scratchpad/review23/m1.out`, `/tmp/claude-0/s/749414063744/scratchpad/review23/m2.out`, `/tmp/claude-0/s/749414063744/scratchpad/review23/m3.out`: mutation summaries
- `/tmp/claude-0/s/749414063744/scratchpad/review23/scripts/`: `mut.py`, `m1.py`, `m2.py`, `m3.py`

## Reproduction of section 11

| Row | Result |
|---|---|
| WaypointStore | 1,307,648 distinct, pass. Reproduced. |
| WaypointStore_clones | 152,580, pass. Reproduced. |
| WaypointStore_careless | `WriteWins` (S3) violated. Reproduced. |
| WaypointStore_wallclock | `WriteWins` (S3) violated. Reproduced. |
| WaypointMove | 27,000, pass. Reproduced. |
| WaypointMove_zero (new) | 1,764, pass. Reproduced. |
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

- Every "checked" row has its property in at least one `.cfg`. T7 (`NoDoubleCount`) is only in `_noskew`, as the table says.
- `WaypointMove_zero.cfg` uses `MCBudget0 == <<1, 0, 1>>` with `MaxDay = 2`. The budget-0 day is both a source (day 1) and a next day (for day 0), as the row says. Blue moves exist in it (day 1 to day 2), so M4 is not vacuous there.
- The diffs against the `*.before-r22.*` files show exactly the changes the brief names. There is no `WaypointMove.before-r22.tla`; the only model change is the added constant `MCBudget0`.

---

## BLOCKER

None.

What I tried against the changed rules without finding a break:

- **Row U2, new wording.**
  - A completed Undo gets a stamp above every cache entry, so it wins locally; it writes `before` and empties the slot.
  - The step-1 drop needs `before` = `after`. That is reachable only for `len` (raw value invalid, user sets 0). The row then holds trivially.
  - Steps 2, 3, 5 and 6 are now outside the row.
- **Row U1, new exception.** I walked a failed step 5 with the whole line in the file, a failed step 6 for an ordinary edit, for an Undo, and for a same-day `place` write that should have emptied the slot. In each the stale slot's stamp differs from the cache entry after the line is applied, so no offer. The offer returns only when that line is lost, which the row excludes.
- **0.1, step move that had to wait.** One outcome each for:
  - s gone;
  - the moved step gone;
  - both visible but reordered;
  - the step already directly before s;
  - "at the end" with a foreign step appended during the wait.
- **0.7, "the test of 0.1, made once".** One outcome each for a dirty title followed by:
  - a tick that became an un-tick;
  - an Undo whose slot the commit refills;
  - a step move;
  - Enter in the 6.5 field;
  - a keystroke a number field drops.
- **3.8 "before step s" / "at the end".** Remove-and-insert is unambiguous, and "the place it already has" is well defined in this notation.
- **M rows with a zero budget.** `WaypointMove_zero` catches three zero-budget bugs that the other two configs pass (see the mutation table).
- **S and T rows.** Text and models are unchanged. I re-walked T1 with a rule-1 edit that stops at 1.12 step 2, and S3 with a failed step 5 followed by the attempt's pass; nothing outside the declared limits.

---

## MAJOR

None.

- Every "checked" cell has its property in a config, and each property I targeted can fail (see the mutation table).
- The one clause the U2 cell covers without a model action (an Undo dropped at step 1) is declared in section 11; see nitpick 15.

---

## MINOR

**1. "Input in another field" is not defined: caret keys, selection, copy and a click into the field have two readings. [read]**

- Rule: 0.7, the sentence changed in this round.
- Sentence: "a dirty field that edits an existing value is committed immediately before any other user action: using any other control, input in another field (also input that leaves that field's content as it was), going to another view or day, closing the task view, the panel or a note."
- Before round 22 the trigger was "changing the content of another field", which was testable. "Input" is used nowhere else as a defined term. 0.7's only examples are "typing, pasting, deleting" and "a character a number field drops".
- Scenario:
  1. The task view is open. The title field is dirty ("Buy oat milk").
  2. The user clicks into the length field (showing "30") and presses the Left arrow, or selects the text, or presses Ctrl+C.
  3. The app closes, or another device deletes the task. 0.7 discards dirty fields in both cases.
- Reading 1: a key press in the field is input, and it "leaves that field's content as it was". The title is committed in step 2. One line is in the log.
- Reading 2: input means an attempt to change the content (typing, pasting, deleting). No commit; the title is discarded in step 3. No line.
- Without step 3 both readings still differ:
  - the commit is "a user action of its own (its own 'now')", so the line's `l` is the time of the arrow key under reading 1 and of the next real action under reading 2;
  - a read pass that falls between the two sees different states.
- The click itself has the same two readings. A careful reader takes it as not input, but nothing in SPEC says so.
- Why MINOR and not MAJOR: the plain main path (click, then type a digit) commits under both readings, with the same stamp for a harness that feeds the same events. The readings split only on keys that change nothing.
- Fix: say what counts, for example "an attempt to change another field's content (typing, pasting, deleting), also one that leaves its content as it was; moving the caret, selecting and copying do not count".

**2. STACK and HARNESS still speak of "a change of a field's content", so the input that 0.7 now makes commit is neither reported nor generated. [read]**

- Rules: 0.7 (new clause), STACK "What goes where", HARNESS layer 3 and "Not covered".
- STACK: "For fields (0.7) an interface reports each change of a field's content, Enter, and every other user action".
- HARNESS layer 3: "field events (0.7: a change of a field's content, Enter, "Save", each followed by any other action)".
- HARNESS "Not covered": "the text now in a field, Enter, a tap, a drop and its target".
- Scenario:
  1. The title field is dirty.
  2. The user puts the caret in the empty create-step input and presses Backspace, or pastes over a selection the text it already holds.
  3. The app closes.
- SPEC: step 2 is "input that leaves that field's content as it was", so the title is committed. One line.
- An interface built from STACK: the content did not change, so nothing is reported. The core never learns of the input. No line.
- For a number field the case happens to work, because the core filters: the interface reports the raw text "30x" as a change. For text fields and create inputs it does not.
- Layer 3's generator has no such event, so the new clause is compared by no layer. Layer 6's script would still pass, since 0.7 is named by other checks.
- Why MINOR: the same narrow sequence as REVIEW22 minor 2, whose fix reached SPEC only.
- Fix: STACK "reports every input in a field (also one that leaves its content as it was)"; HARNESS layer 3 adds "input that leaves a field unchanged" to the field events.

---

## NITPICK

1. **The conditional in `Switch` is still dead** (REVIEW22 nitpick 1). Model unchanged. When `e > run[d].s`, `e` equals `Wall(d)`, so both branches give the same start. `tSwitchCondDropped` again passes with identical counts (190,178 and 29,915; `tJS` 898,314).
2. **The limit's parentheses are still incomplete** (REVIEW22 nitpick 2). Text unchanged. Row U1 now says "could later not be read", which still includes an own log that is unreadable for a while; the limit lists only damaged, lost, shrunk, replaced and left out.
3. **"The control it used" when the action used no control** (REVIEW22 nitpick 3). STACK is fixed ("a control, a tap on a card or a note, a drop, Enter"). 0.1 and 0.7 still say "the control it used" for drops, taps on a card and Enter.
4. **Discard principle against create-task inputs** (REVIEW22 nitpick 4). Unchanged.
5. **HARNESS excludes S3 more widely than SPEC** (REVIEW22 nitpick 5). Unchanged and harmless.
6. **The `[assumed]` paragraph cites wording 1.7 does not have** (REVIEW22 nitpick 6). Unchanged.
7. **The first-take conjunct in `WriteWins` changes nothing for the correct model** (REVIEW22 nitpick 7). Unchanged and harmless.
8. **1.9 "run at once" inside a user action** (REVIEW22 nitpick 8). Unchanged.
9. **A deleted cache shown for up to 30 seconds** (REVIEW22 nitpick 9). Unchanged.
10. **1.9 "the first read pass that reads a log"** (REVIEW22 nitpick 10). Unchanged.
11. **1.10 "is ended by a cache error" against the last step** (REVIEW22 nitpick 11). Unchanged.
12. **0.1 "had to wait" has no stated boundary** (REVIEW22 nitpick 12). SPEC unchanged. A Move button that was blue when tapped and is outlined at its turn is still carried out; M4 is safe only through "at the moment of the move".
13. **10.1 does not order "generates the install id" and "stores the path"** (REVIEW22 nitpick 13). Unchanged.
14. **0.1's step-move clause has no "at the end" case (new).**
    - Sentence: "a step move only if the step and the step it was dropped before are still visible steps of the task".
    - A move given as "at the end" (3.8) has no step it was dropped before.
    - A careful reader tests the moved step only, and the move then lands after any step that arrived during the wait. Half a sentence would say so.
15. **Row U2 now names the Undo that step 1 drops, and its cell still says "checked" (new).**
    - Section 11 correctly lists "an Undo whose write is dropped (7.3)" as not in `WaypointUndo`.
    - The model cannot reach it: `Local` requires `v # val`, so no slot has `before` = `after`.
    - The declaration is right, so this is not a finding against the check. Row U3's cell shows the pattern to copy ("checked, except …").
16. **U3 keeps the wording that U2 lost (new).**
    - U3 still says "its edit went through 1.12 without a failure in step 5 or 6"; HARNESS has "U3 not for an edit that failed in 1.12 step 5 or 6".
    - REVIEW22 showed the row is safe, because an action stopped at step 2 or 3 does not "change `len`".
    - The two neighbouring rows now state the same condition in two ways.

---

## Mutation coverage

Configs: the shipped small ones. "T small" means `_untick`, `_switch`, `_twotasks`, `_jumpsR`, `_jumpsD` and the reviewer configs `tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS`. The base models pass all of them.

| Planted bug | Config | Result |
|---|---|---|
| mMoveTicksMoved: Move also ticks the moved task | Move, 3days, zero | caught, OfferSound |
| mLoadZeroOnZeroBudgetDay: a day with budget 0 has load 0 ("no budget set") | Move, 3days / zero | pass / caught, BlueExact |
| mBlueDstZeroBudgetOK: blue ignores the next day when its budget is 0 | Move, 3days / zero | pass / caught, BlueExact |
| mBlueSrcZeroBudgetNever: never blue on a day whose own budget is 0 | Move, 3days / zero | pass / caught, BlueExact |
| mNotOfferedWithFixedSibling: no offer when another task on the day has a start time | Move, 3days, zero | caught, OfferComplete |
| mZeroLenOffered: tasks without a length are offered | Move, 3days, zero | caught, OfferSound |
| uUndoLenUsesPlaceSlot: Undo of `len` takes `before` from the task's `place` slot | Undo, 2tasks | caught, UndoRestores |
| uOfferAcceptsGreaterVal: the offer test accepts a cache value above `after` (same-stamp write from a clone) | Undo, 2tasks | caught, UndoFresh |
| uSlotVerStaleOnThirdWrite: from the third write on, the slot stores the old stamp | Undo / 2tasks | caught, OfferedAfterChange / pass (two writes per field) |
| uUndoLenResetsPlaceVal: Undo of `len` also resets `place` | Undo, 2tasks | caught, UndoRestores |
| uLocalAfterTieKeepsSlot: a change made after a same-stamp foreign write keeps the old slot | Undo, 2tasks | caught, OfferedAfterChange |
| sMaxLCOwnOnly: `(L, C)` is taken from entries with the own id only | clones / Store | pass (one id: equivalent) / caught, ClockCovers |
| sTakeOwnMarksEarlier: reading own line i marks all earlier own lines as read without applying them | clones, Store | caught, CacheIsFold |
| sApplyForeignNeedsNewerL: with equal `l`, a line from a smaller id never replaces an entry | clones / Store | pass (one id: equivalent) / caught, CacheIsFold |
| sStampCNotReset: the stamp is `(w, C + 1)` where 1.12 step 3 says `(w, 0)` | clones, Store | survives (167,636 and 1,472,704 states). The stamp is still fresh; no S row fixes `c`. It changes log bytes only, which layer 6's golden files and layer 3 would have to pin. |
| tStartWhileRunning: a start on another task overwrites the run without ending it | T small | caught, Exact (`_switch`, `_twotasks`). Passes the one-task configs (equivalent) and the jump configs, where T4 is not claimed. |
| tStopSwapsWhenStartInFuture: a stop with `run.start` ahead of the clock writes the segment `[now, start)` | T small | caught, NoOverlap (`_jumpsR`, `_jumpsD`, `tJ1`, `tJS`). Passes without jumps, as it should. |
| tSeeTieReversed: on equal stamps the install with the greater id ends | T small | caught, EndsAsRuled (`tA`, `tB`, `tD`, `tE2`, `t0N`) |
| tLearnIgnoresTickBeforeStart: rule 1 is skipped when the `done` time is before the run's `start` | T small | caught, RunningNotDone (`_jumpsD`, `tA`, `tD`, `tE2`) |
| tSwitchOldEndsAtStart: a switch ends the old timer at its start, recording nothing | T small | caught, EndsAsRuled (`_switch`, `_twotasks`) |
| tLearnEndNotPublished: a timer ended by rule 1 does not write `run = null` | T small | caught, RunPublished (`_jumpsD`, `tA`, `tD`, `tE2`) |
| tSwitchCondDropped (REVIEW22, rerun for nitpick 1): the conditional in `Switch` replaced by its ELSE branch | `_switch`, `_twotasks`, `tJS` | passes with identical state counts; equivalent |

- In total 22 planted bugs: 20 caught, 1 survives (no guarantee row covers it), 1 equivalent.
- The three zero-budget mutants pass `WaypointMove` and `_3days` and are caught only by the new `_zero` config. The new row does real work.
- None repeats a bug from the REVIEW15–22 tables except the marked rerun; I did not compare against the tables of REVIEW3–14.

---

## REVIEW22.md status

| # | Status | Reason |
|---|---|---|
| Minor 1: U2's condition for an Undo stopped at step 2 or 3 | Fixed | Row U2 now says "written and applied (steps 5 and 6 of 1.12 succeeded), or whose write step 1 dropped". HARNESS layer 4 names steps 2, 3, 5 and 6. Residues: nitpicks 15 and 16. |
| Minor 2: input in another field that leaves its content unchanged | Fixed in SPEC | 0.7 now says such input commits; the scenario of REVIEW22 has one outcome. The new word "input" is undefined (minor 1), and STACK and HARNESS were not brought along (minor 2). |
| Minor 3: no Move config with a budget of 0 | Fixed | `WaypointMove_zero` (1,764 states, pass) with budgets 1, 0, 1. Three zero-budget mutants are caught only there. |
| Minor 4: a step move that had to wait | Fixed | 3.8 gives the place as "before step s" or "at the end"; 0.1 drops the move when the step or s is no longer visible; STACK says what is reported. Residue: nitpick 14. |
| Nitpick 1: dead conditional in `Switch` | Not fixed | Model unchanged; confirmed again by TLC. |
| Nitpick 2: the limit's parentheses | Not fixed | Text unchanged. |
| Nitpick 3: "the control it used" without a control | Partly | STACK now lists a tap on a card or a note, a drop and Enter. SPEC 0.1 and 0.7 keep the wording. |
| Nitpick 4: discard principle against create-task inputs | Not fixed | Text unchanged. |
| Nitpick 5: HARNESS excludes S3 more widely | Not fixed | Unchanged and harmless. |
| Nitpick 6: the `[assumed]` paragraph cites wording 1.7 does not have | Not fixed | Text unchanged. |
| Nitpick 7: the first-take conjunct in `WriteWins` | Not fixed | Model unchanged and harmless. |
| Nitpick 8: 1.9 "run at once" inside a user action | Not fixed | Text unchanged. |
| Nitpick 9: a deleted cache shown for up to 30 seconds | Not fixed | Text unchanged. |
| Nitpick 10: 1.9 "the first read pass that reads a log" | Not fixed | Text unchanged. |
| Nitpick 11: 1.10 "is ended by a cache error" against the last step | Not fixed | Text unchanged. |
| Nitpick 12: 0.1 "had to wait" has no boundary | Not fixed | SPEC unchanged; the blue-to-outlined Move bullet stands. |
| Nitpick 13: 10.1 order of id and path | Not fixed | Text unchanged. |
| Nitpick 14: U1's exception narrower than the limit | Fixed | The row now names "step 5 or 6" and "its line, once in the log, could later not be read". |
| Nitpick 15: 10.2's redundant last sentence | Fixed | Sentence removed; 0.7's general sentence covers it. |
| Nitpick 16: two tests for the action after a commit | Fixed | 0.7: "This is the test of 0.1, made once." |

Verdict: 0 blockers, 0 majors, 2 minors, 16 nitpicks
