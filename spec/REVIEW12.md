# Waypoint spec: twelfth adversarial review

One blocker, no majors, 2 minors, 6 nitpicks. REVIEW11's blocker is fixed as reported: the limit on lost own lines now covers every way a line can be missing. But the limit's list of guarantees that stop holding (S3, T3, T4, T4b) is one short: T6 also fails after it, and neither the T6 row nor HARNESS says so. Four of REVIEW11's six minors are fixed and two are partly fixed.

Nothing in `/home/user/erga-spec/` was modified. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review12/`: `base/` (copies and rerun outputs), `cfgs/` (my configs), `m/<name>/` (one folder per mutant with TLC output), `muts.py`, `muts2.py`, `muts3.py` with their `.log` files, and `t6sim.py` (the blocker scenario replayed by the rules of 1.5, 1.11, 1.12 step 3 and 6.1–6.3).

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
| WaypointTimer_jumpsR | 34,209, pass. Reproduced with the shortened PROPERTIES list. |
| WaypointTimer_jumpsD | 613,341, pass. Reproduced. |
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Constants and property lists in each `.cfg` match the table. |

- TLC reports version 2026.12.06, as section 11 says.
- Every "checked" row has its property in at least one `.cfg`.
- `LearnEndsAtWinner`, `TickEndsOnlyOwn` and `CorrectEndsAtM` are listed in exactly the four configs section 11 names.
- The `_jumpsD` row now says "T6 cannot fail here", which is correct.
- One sentence of section 11 is stale (nitpick 1).

---

## BLOCKER

**1. T6 is false after the known limit on lost own lines, and nothing says so. [read, replayed in `t6sim.py`]**

- Rules: 1.5, 1.12 step 3, 6.1, 6.3 rule 3; row T6; the section 1 limit on lost own lines; HARNESS layer 4.
- What the limit says: after it, "S3, T3, T4 and T4b do not hold for it". The S3, T3, T4 and T4b rows point to it. The T6 row has no exception and is tagged "checked, also with clocks that jump".
- Why T6 is affected: rule 3 of 6.3 compares stamps of `run` entries. When an install loses its own Stop line, other installs hold a `run = null` for it that it does not hold itself. If its next `run` write gets a lower stamp than the lost one, the others keep seeing `null`, so nobody's rule 3 fires.
- Scenario (clocks agree at first):
  1. 9:00, A starts a timer on X: stamp (9:00, 0, A). It syncs to B.
  2. A's device goes offline. 9:10, B starts a timer on Z: stamp (9:10, 0, B). This is allowed; A will end its own when it reads this.
  3. 9:30, the user taps Stop on A. Line X1 (segment, `run = null`, stamp (9:30, 0, A)) is flushed; the app dies before step 6.
  4. A comes back online. X1 reaches B, so B holds A's `run = null` at (9:30, 0, A). B's timer runs on, since rule 3 needs a non-null run.
  5. X1 is damaged on A's disk (or A's log is shrunk). A's clock is set back 15 minutes.
  6. A starts at clock 9:16. X1 is skipped. The cache says A's timer still runs. A reads B's run; (9:10) > (9:00), so rule 3 ends A's timer with a line stamped (9:16, 0, A).
  7. A's clock 9:20: the user starts a timer on Y. `L` is 9:16, so the stamp is (9:20, 0, A).
  8. Everything syncs. On B, A's `run` writes are 9:00 on, 9:30 null, 9:16 null, 9:20 on; the 9:30 null wins, so rule 3 does not fire and B's timer runs. On A, its own run stamp (9:20) is greater than B's (9:10), so A's timer runs.
  9. Each install has read every line the other can deliver and both can make edits. Two timers run until someone acts.
- The replay in `t6sim.py` ends with A seeing its own run on Y at (9:20, 0, A) and B seeing A's run as `null` at (9:30, 0, A), with B's own run still on.
- Variant without a clock change: every install's `L` is pinned by a far-future line (the section 1 limit on a future clock), A loses a Start and a later Stop from its log and its cache is rebuilt. A's next stamp `(L, C+1)` can fall below the lost Stop's.
- Side effect: if X1 later comes back to A, A's own `run` becomes `null` and its timer on Y disappears with no segment. That part is already covered by "an older edit of its own can replace a newer one" and the T4 pointer.
- HARNESS layer 4 injects every ingredient (death after the flush, damaged lines, clock jumps, late sync) and asserts T6 after every step. Its exclusion for lost own lines lists only S3, T3, T4 and T4b, so the simulator can fail.
- Why BLOCKER: a stated guarantee is false outside every stated exception, in the same family as the blockers of reviews 10 and 11. It needs three faults together and the practical weight is small. I was unsure between BLOCKER and MINOR and took the more severe.
- Fix, in the accepted style: add T6 to the limit's sentence, add "(except after the known limit on lost own lines)" to the T6 row, and add T6 to the HARNESS exclusion.

---

## MAJOR

None.

- I walked the new 0.7 through its main paths: edit then close, edit then another control, Enter, Save, two budgets in a row, typing then changing day, a commit that stops at step 2, a commit that fails at step 5 or 6, a view closed by the app, entry into "Folder unavailable". Each has one outcome.
- The limit on lost own lines now covers every way a line can be missing. I enumerated them:
  - never applied and still readable: 1.12 step 2 forbids the edit;
  - never applied and unreadable: the second case of the limit;
  - applied, then the cache rebuilt without it: the first case;
  - a cache transaction rolled back: `pos` rolls back with it, so the line is read again.

---

## MINOR

1. **A commit can re-target the Undo control the user tapped. [read]**
   - Sentences: 0.7 "The other action is then carried out only if … the control it used is still shown and enabled after the commit"; 7.1 (a `len` write refills the slot); 7.2 "any other write that wins the field … takes the offer away"; 10.7 (the task view shows the `len` line of 7.5).
   - Scenario: `len` is 30. The user sets 45 and presses Enter; the task view shows "Changed from 30 min · Undo". The user types "60" in the length field and, without Enter, taps Undo. The commit writes `len = 60`, and the line now reads "Changed from 45 min · Undo".
     - Reading A (an Undo control is still shown, so the tap is carried out): Undo writes `len = 45`. Two lines; the task shows 45.
     - Reading B (the offer that was tapped is gone, a different one took its place): nothing more happens. One line; the task shows 60.
   - This is what is left of REVIEW11 minor 4. Only the `len` Undo line can be re-targeted this way; 5.6 and 8.5 already say what their taps do.

2. **HARNESS: the 0.7 rules that need navigation or a fault are driven by no layer. [read]**
   - HARNESS layer 3 now generates "field events (0.7: a change of a field's content, Enter, "Save", each followed by any other action)" and claims "Covers … fields (0.7)". "Not covered" still says the 0.7 rules "are tested there".
   - The generator's actions are "section 3, 5.6, 6, 7.3, 8.5". It has no opening or closing of a task view, no change of day or view (10.2, 10.7), and no faults. Layer 4 has the faults but asserts only the guarantee tables.
   - So these rules are compared against nothing:
     - the create-step input being discarded when the user closes the view;
     - a create-task input keeping its content across a day change and creating on the day then shown;
     - a field staying dirty and the other action not being carried out when the commit stops at 1.12 step 2 or 3;
     - all dirty fields being discarded, and fields being disabled, in "Folder unavailable".
   - These are the sentences added in this round. This is what is left of REVIEW11 minor 6.

---

## NITPICK

1. **Section 11, stale sentence.** The changed `Switch` line "can differ only when a clock has gone back and two tasks exist, which among the configs is `_jumpsS` alone". `_jumpsD` also has two tasks and jumping clocks. No harm: it was run on the current model.
2. **The conditional in `Switch` is dead. [TLC]** When `e > run[d].s`, `e` equals `Wall(d)`, so both branches give `Max(Wall(d), LastEnd(d))`. Mutant `t11` (branch removed) passes `_jumpsS`, `_switch` and `_twotasks` with identical state counts.
3. **The limit's parenthesis omits two ways a line is "written and not yet applied".** It names death between steps 5 and 6 and a step 5 failure with the whole line in the file. It omits a line left without its final `\n` and completed by the repair of 1.8, and a step 6 failure whose rebuild could not read the own log. The main clause covers both.
4. **"The control it used" when the action used no control.** 0.7 lists "going to another view or day, closing a view" as other actions; a back gesture uses no control. A careful reader carries it out.
5. **Discard principle against create-task inputs.** 0.7 says a dirty field is discarded "when what it belongs to stops being shown", and two paragraphs earlier that a create-task input "keeps its content while another day or view is shown". The list after the colon resolves it.
6. **HARNESS excludes S3 more widely than SPEC.** It excludes S3 after any rebuild with unreadable lines; the S3 row excludes it only for lost own lines. S3 as checked (`WriteWins`, at the moment of applying) still holds after a rebuild that lost only foreign lines, so the wider exclusion is harmless.

---

## Mutation coverage

Configs: the shipped small ones, plus mine in `cfgs/` (the base model passes all six):
- `tA`: 2 installs (skew 0, 2), 1 task, time 0–2, 1 start, 1 done-change; 103,195 states.
- `tB`: as `tA` with 2 tasks, time 0–1, no done-change; 9,378 states.
- `tC`: as `tB` with 1 done-change; 264,966 states (base run only).
- `tD`: 2 installs (skew 0, 2), 1 task, time 0–1, 1 start, 2 done-changes; 180,306 states.
- `tE`: 2 installs (skew 2, 0), 1 task, time 0–1, 2 starts; 574,815 states.
- `tJ1`: 1 install, jumps, 1 task, time 0–1, 2 starts; 5,241 states.

| Planted bug | Config | Result |
|---|---|---|
| sA merge compares `(l, c)` only, no id or value tie-break | Store, clones | caught, CacheIsFold |
| sB R1 checks only the last own line | Store / clones | caught, WriteWins / pass (S3 not claimed there) |
| sC stamp is `(wall, C + 1)` instead of `(wall, 0)` | Store, clones | survives (still fresh; only bytes differ, pinned by golden files) |
| sD stamp taken from the written field's entry, not the whole cache | Store / clones | caught, StampFresh / pass (one key) |
| sE R2 relaxed for foreign lines on other fields | Store | survives (S3 is per field; same class as REVIEW11 `sX`) |
| sF R1 ignores unprocessed torn own lines | Store, clones | survives (no S row; repair is not in the model) |
| sG value tie-break reversed | Store, clones | survives (equivalent by symmetry; direction pinned by golden files) |
| mA Move also sets a start time | Move, 3days | caught, OfferSound |
| mB offers also on a day that fits exactly | Move, 3days | caught, OfferSound |
| mC load skips tasks with a start time | Move, 3days | caught, LoadCountsAll |
| mD blue tests the source day twice | Move, 3days | caught, BlueExact |
| mE Move skips a day when it can | Move / 3days | pass / caught, OfferSound (as the table says: only with three days) |
| mF done tasks are offered | Move, 3days | caught, OfferSound |
| uA Undo keeps the old stamp | Undo | survives (the model assumes Undo's write wins; that is S3's job) |
| uB offer tests the stamp only, not the value | Undo | caught, UndoFresh |
| uC same-day `place` write leaves the slot instead of emptying it | Undo | survives (equivalent: a stale slot can never match again) |
| uD every `place` change fills the slot | Undo | caught, OfferedAfterChange |
| uE Undo restores both fields of the task | Undo | caught, UndoRestores |
| uF closing the app resets the `len` stamp | Undo | survives (not a product behaviour; no U row) |
| uG a remote write of the same value keeps the offer | Undo | caught, UndoFresh |
| t1 rule 3 has no tie-break on equal stamps | tA, tB, _jumpsR | caught, OneTimer |
| t2 switch allowed onto a done task | _switch, _twotasks / _jumpsS | caught, RunningNotDone / pass (no done-change) |
| t3 a local tick ends the timer at its start | _untick, _twotasks / _jumpsD | caught, EndsAsRuled / pass (not claimed with jumps) |
| t4 correction may exceed now | _untick, _switch, tA | caught, EndsAsRuled |
| t5 end not clamped to the start | _ticks, tA, tB / _jumpsR | caught, EndsAsRuled / pass (no segment results) |
| t6 seeing a run does not raise the reader's stamp counter | tA, tB, tE, _jumpsR | caught, OneTimer |
| t7 any delivered tick ends the timer, winner or not | _ticks, tD / tA | caught, LearnEndsOnlyIfDone / pass (one done-change) |
| t8 `done` carries true time, not the device clock | _ticks, tA, _untick, _jumpsD | caught, DoneTimes |
| t9 a start reuses the last stamp | tA, tB, tE, _jumpsR / _untick | caught, OneTimer / pass (one install) |
| t10 learning a tick does not raise the stamp counter | _ticks, tA, tD, _jumpsD | survives (run stamps are still ordered; the lost property is S2/S3, the store model's) |
| t11 `Switch` without its conditional | _jumpsS, _switch, _twotasks | survives (equivalent, nitpick 2) |
| t12 a skipped run value is applied as the next one | tE, _jumpsR / tA, tB | caught, OneTimer / pass (one start each) |
| t13 rule 3 ends at most one unit after the start | tA, tB, tE / _jumpsR | caught, EndsAsRuled / pass (not claimed with jumps) |
| t14 start allowed on a task ticked on another device | tA, tD, _ticks, _jumpsD / _untick | caught, RunningNotDone / pass (one install) |
| t15 a new timer starts at the last segment's end, not at now | _untick / tE, tJ1, _jumpsR | caught, Exact / pass (too little time, or T4 not claimed with jumps) |
| t16 a correction counts as plain local use | _untick, tA | caught, PlainExact |

In total 36 planted bugs. No survivor changes behaviour that an S, M, T or U row speaks about. The blocker is not a model bug: the timer model has no lost lines, as section 11 declares.

---

## REVIEW11.md status

| # | Status | Reason |
|---|---|---|
| Blocker 1: an unapplied own line lost without a folder change | Fixed as reported; one row missing | The limit now says "when that line could then no longer be read from its own log (the line was damaged, or the log was lost, shrunk, replaced or left out at a folder change)". HARNESS layer 4 and the last paragraph of 3.10 agree. Scenarios A and B of REVIEW11 are inside it. The list of guarantees that stop holding omits T6: blocker 1 here. |
| Minor 1: order of repair and read pass against the other action; field outliving its view | Fixed | The other action "is not carried out at all" after a stop at step 2 or 3, so the view stays open and no second field can become dirty. |
| Minor 2: which field a dirty create input is after navigation | Fixed | Create-task inputs "belong to their place on the screen, not to the day shown" and Enter creates "on the day shown at that moment". The create-step input belongs to the open task view and is discarded when the user closes it. |
| Minor 3: a non-digit typed into a number field | Fixed | "input that leaves the content as it was (a character a number field drops) does not make it dirty". |
| Minor 4: the other action when the commit removed its control | Partly | A control that is gone or disabled is now covered. A control that stays but now refers to something else is not: minor 1. |
| Minor 5: a dirty step-title field whose step disappears | Fixed | The discard list has "its step is no longer a visible step of that task". |
| Minor 6: HARNESS does not drive 0.7 | Partly | Layer 3 now generates content changes, Enter and Save. Navigation, view closing and the fault-triggered rules are still driven by nothing: minor 2. |

REVIEW11 nitpicks 1 to 4 are fixed (`_jumpsD` row, `_jumpsR.cfg`, "filled or emptied", "fields included"). Nitpicks 5 (four-digit correction field) and 6 (`.from-` copies pile up) are unchanged.

Verdict: 1 blockers, 0 majors, 2 minors, 6 nitpicks
