# Waypoint spec: twenty-first adversarial review

0 blockers, 0 majors, 3 minors, 15 nitpicks (11 carried over unchanged, 4 new).

- REVIEW20's blocker is fixed: the false sentence is gone from row U2 and from HARNESS layer 4. REVIEW20's four minors are fixed (minor 4 by declaration).
- The three new minors all come from the round-20 fixes: the new 0.1 sentence, the new "Enter does nothing" clause, and the removal of the U2 exception text from HARNESS.
- I found no scenario that breaks a guarantee row (S, M, T, U) outside its stated exceptions on a single fault. The closest is minor 3 (U2 and U1 after a failed step 6 plus a lost line).

Nothing in `/home/user/erga-spec/` was modified and no trace files were left there. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review21/`:
- `/tmp/claude-0/s/749414063744/scratchpad/review21/base/`: copies of the models and configs, rerun outputs `out-<config>.txt`, and the reviewer timer configs `tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS` from rounds 13–15
- `/tmp/claude-0/s/749414063744/scratchpad/review21/m/<name>/`: one folder per mutant with its TLC output
- `/tmp/claude-0/s/749414063744/scratchpad/review21/m1.out` and `/tmp/claude-0/s/749414063744/scratchpad/review21/m2.out`: mutation summaries
- `/tmp/claude-0/s/749414063744/scratchpad/review21/probe/live/`: `UndoLive` without the write-limit guard (nitpick 12)
- `/tmp/claude-0/s/749414063744/scratchpad/review21/scripts/`: the mutation scripts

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
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Devices, tasks, `MaxT`, `MaxStarts`, `MaxDone`, skew, `Jumps` and the property lists in each `.cfg` match the table rows. |

- Every "checked" row has its property in at least one `.cfg`. T7 (`NoDoubleCount`) is only in `_noskew`, as the table says.
- `diff SPEC.before-r20.md SPEC.md` and `diff HARNESS.before-r20.md HARNESS.md` show exactly the changes the brief names. No model or cfg file differs from round 20.

---

## BLOCKER

None.

What I tried against the changed rules without finding a break:

- **Row U2 as shortened.** An Undo whose edit goes through 1.12 writes `before` with a fresh stamp and empties the slot, also when step 1 drops the write. A single failed step 6 is repaired by the rebuild that runs at once. A break needs a second fault (minor 3).
- **0.1 against every R20 minor-1 case.** Undo after a pass took the offer away, tick after a foreign `done`, Delete on a task made invisible, "Use N" on a closed note, and step controls of a closed task view all now have one outcome: not carried out.
- **0.1 against T1 and T6.** A Start tap that waited for a pass which brought `done` finds no Start control; a Stop tap after rule 3 ended the timer finds a Start control. Neither is carried out.
- **10.1 with two processes at first run.** The second process cannot take the lock and exits before it generates an id.
- **3.10 message.** Every failure path shows the text, and one rule says how long.
- **7.5 with two moves off the To-do list.** One line, the later move.

---

## MAJOR

None.

- Every "checked" cell has its property in a config, and each property can fail (see the mutation table).
- The main-path walk (first run, create, place, start, switch, stop, tick, delete, edit length, undo, move, folder change) gives one byte sequence per step, apart from the random ids.

---

## MINOR

**1. Two new "does nothing" cases do not say whether the commit of 0.7 before them is made. [read]**

- Rules: 0.1 (new sentence), 0.7 ("Enter in it does nothing", new), 0.7 (commit before any other user action), 10.2 last sentence.
- 10.2 says for its own cases: "'Does nothing' here leaves the commit of 0.7 before the action as it is." "Here" limits that to 10.2. The two clauses added in round 20 have no such sentence.
- Case A, 0.1: "otherwise it is not carried out at all".
  1. The task view of X is open on device A. X is not done. The title field is dirty ("Buy oat milk").
  2. A read pass starts. The user taps the tick control in the task view.
  3. The pass applies another device's `done = T` for X. The tick control is now an un-tick control, so the tap is not carried out.
  - Reading 1: the commit is "a user action of its own" and takes its turn first; the title line is written, then the tap is dropped.
  - Reading 2: the tap is tested "when its turn comes" and is "not carried out at all", so there is no action for a commit to come "immediately before"; nothing is written and the field stays dirty.
  - If the app then closes, or another device deletes X, 0.7 discards the dirty field. The logs differ by the title line.
- Case B, 0.7: "the field of 6.5 instead by its 'Save' control (Enter in it does nothing)".
  1. The 6.5 field holds "5" (dirty; 0.7 says other actions leave it alone). The user then edits the title of the task in the task view (dirty).
  2. The user puts the cursor back in the 6.5 field and presses Enter.
  - Reading 1: Enter in another field is another user action, so the title is committed first (one line), and Enter then does nothing.
  - Reading 2: "does nothing" means nothing at all; the title stays dirty.
- Why MINOR: both need a dirty field plus a narrow sequence, and under reading 2 the commit is usually made by the next action anyway.
- Fix: move 10.2's sentence into 0.7 so it covers every action that "does nothing" or "is not carried out", and say in 0.1 whether the test comes before or after the commit.

**2. The new 0.1 rule is carried by no HARNESS layer and by no STACK interface description. [read]**

- Rules: 0.1 (new sentence); HARNESS layer 3 generator list and "Not covered"; STACK "What goes where".
- STACK: "No rule of `SPEC.md` is implemented in an interface." So the core must decide whether a waiting action's control "is still shown and enabled … and still stands for the same action on the same item".
- STACK lists what an interface reports: field changes, Enter, "every other user action", and a drag's task and target. It does not say the interface reports what the control stood for when the user used it (tick or un-tick, the slot stamp of an Undo). Without that the core cannot apply the rule.
- HARNESS layer 3 generates "user actions", "field events … each followed by any other action", navigation and read passes, one after the other. No generated event is "an action issued against the display before a pass or another action and carried out after it". Layer 4 has none either.
- Layer 6 does not notice: rule number 0.1 is already named by checks on time and "now".
- Consequence: a core that carries out a stale tick as an un-tick, or a stale Undo with a new stamp (the two R20 minor-1 readings), passes layers 2–4. Layer 5 (Mull) can only flag code that exists; a core that never implemented the rule has nothing to mutate.
- Why MINOR: the SPEC rule itself is clear; the gap is in the plan that is supposed to hold the implementation to it.
- Fix: one generator event in layer 3 ("an action chosen before a read pass or another action and delivered after it"), and one clause in STACK on what an interface reports with a tap.

**3. Rows U2 and U1 name no exception for a failed step 6, while 1.12 step 6 deliberately leaves the slot alone; HARNESS layer 4 lost its only U2 exception text. [read]**

- Rules: row U2, row U1, 1.12 step 6 ("no undo slot is filled or emptied"), section 3 opening paragraph, 7.3, the known limit on lost own lines (names S3 and T1–T7 only), section 11 "Not in `WaypointUndo`", HARNESS layer 4.
- Scenario for U2, two faults:
  1. The user changes `len` from 30 to 45 (stamp s1). The slot is `{30, 45, s1}`.
  2. The user taps "Undo". Steps 1–5 succeed: the line `len = 30` (stamp s3) is in the own log.
  3. Step 6 fails. By rule the slot is not emptied. The cache is deleted and the rebuild runs at once.
  4. The Undo line cannot be read in that pass (the own log was replaced by an older copy, or the line is damaged, or the read fails after the s1 line: `pos` advances line by line, the pass stops and the mode starts).
  5. The cache holds `len` = 45 with stamp s1. The slot matches. Undo is on offer.
  - Row U2 says Undo "restores exactly the value before that change … and is then no longer on offer". Neither holds.
- Scenario for U1, the same two faults on an ordinary edit: 30 to 45 (s1), then 45 to 50 (s2) fails in step 6 and its line is then lost. The offer "Changed from 30 min" is back, for a change that is not "the user's own latest change of that field".
- U3 has the exception in the row ("without a failure in step 5 or 6"). U1 and U2 have none, and the known limit excludes only S3 and the timer rows.
- Section 11 declares "a slot that 7.1 or 7.4 failed to empty could then be on offer again". That describes a wrong implementation. Here the correct one keeps the slot, by 1.12 step 6.
- HARNESS layer 4 injects "a cache transaction fails", damaged lines, and replaced and unreadable logs, and asserts U1 and U2 "after every step". Its exception list has U3 only; round 20 removed the U2 clause together with the sentence it belonged to. So the simulator reports failures on a correct core in the scenarios above.
- A simpler case with one fault: an Undo tap whose append fails (step 5) leaves the value and the offer as they were. SPEC calls that action "not done", but HARNESS no longer says that U2 is asserted only for an Undo whose edit was applied.
- Why MINOR and not BLOCKER: I was unsure. The row is literally false in step 5 of the scenario, but only after two faults in the same Undo, the state heals at the next successful pass unless the line is gone for good, and that case is the documented limit on lost own lines with one row missing from its list. A blocker in earlier rounds needed no fault.
- Fix: in U1 and U2 add "for an edit that was applied (1.12 step 6, or the rebuild read its line)"; add U1 and U2 to the rows the lost-own-lines limit excludes; repeat both in HARNESS layer 4.

---

## NITPICK

1. **The conditional in `Switch` is still dead** (REVIEW20 nitpick 1). Model unchanged.
2. **The limit's parentheses are still incomplete** (REVIEW20 nitpick 2). Text unchanged.
3. **"The control it used" when the action used no control** (REVIEW20 nitpick 3). Unchanged in 0.7, and the same phrase is now also in 0.1. By 10.7's own list a card's controls are "the tick control, the timer control, the 'Undo' control"; a tap on a card, on the text of a note, on the day total, Enter in a field and a drop use none of them. A careful reader extends the rule to them.
4. **Discard principle against create-task inputs** (REVIEW20 nitpick 4). Unchanged.
5. **HARNESS excludes S3 more widely than SPEC** (REVIEW20 nitpick 5). Unchanged and harmless.
6. **The `[assumed]` paragraph cites wording 1.7 does not have** (REVIEW20 nitpick 6). Unchanged.
7. **The first-take conjunct in `WriteWins` changes nothing for the correct model** (REVIEW20 nitpick 7). Unchanged and harmless.
8. **1.9 "run at once" for an error met inside a user action, beside 0.1's "none starts while another is in progress"** (REVIEW20 nitpick 8). Unchanged.
9. **A deleted cache shown for up to 30 seconds** (REVIEW20 nitpick 9). Unchanged.
10. **1.9 "the first read pass that reads a log"** (REVIEW20 nitpick 10). Unchanged.
11. **1.10 "is ended by a cache error" against the last step** (REVIEW20 nitpick 11). Unchanged.
12. **Row U2's "checked" cell overstates `UndoLive` and omits 0.1 (new). [TLC]**
    - The cell says the model checks "that every Undo on offer in it can be taken". `UndoLive` has the guard `ver[t][f] < MaxVer`; round 19's "up to the model's write limit" was dropped from the cell.
    - Without the guard the invariant fails in `WaypointUndo` (two `Remote` writes, then `Local`: offered and not enabled).
    - The cell lists "7.5, 0.7, 1.10 and 1.12" as what decides in the app. The new 0.1 sentence names the Undo control and is not listed.
    - The model comment above `UndoLive` still calls it "U2, second part"; the row has no second part any more.
13. **0.1 "had to wait" has no stated boundary (new).**
    - A tap that arrives after a pass has ended but before the screen shows its result did not "wait for a read pass", yet it was aimed at the old display. Literally the rule does not apply, and a tick control that became an un-tick control is then used as an un-tick, which is the case the rule was written for.
    - A Move button that was blue when tapped and is outlined when its turn comes "stands for the same action", so the move is made. M4 is safe only through its header "at the moment of the move".
14. **10.1 does not order "generates the install id" and "stores the path" (new wording).** With a stale stored path and no id, a crash between the two leaves either "id and stale path" (the next start is not a first run and uses the stale folder) or "path and no id" (a first run again, default folder). It needs damaged app-private storage and a crash in that instant.
15. **3.10: "stop: nothing is done" against "until the user's next action" (new).** While "Cannot use this folder" is shown, the user chooses the folder in use. Step 1 says nothing is done; the new sentence says the text goes at the next action. A careful reader removes it.

---

## Mutation coverage

Configs: the shipped small ones. For the timer, "T small" means `_untick`, `_switch`, `_twotasks`, `_ticks`, `_jumpsR`, `_jumpsD` and the reviewer configs `tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS`. The base models pass all of them.

| Planted bug | Config | Result |
|---|---|---|
| uUndoPlaceDayOnly: Undo of `place` restores the day but not the part | Undo / 2tasks | caught, UndoRestores / pass (two values only) |
| uNoRefillAfterRemote: a change does not refill a slot whose offer a foreign write took away | Undo, 2tasks | caught, OfferedAfterChange |
| uEveryPlaceChangeFills: a `place` change within a day fills the slot | Undo / 2tasks | caught, OfferedAfterChange / pass (no same-day pair) |
| uUndoOnlyIfBeforeSmaller: Undo of `len` acts only when `before` is the smaller value | Undo, 2tasks | caught, UndoLive |
| uRemoteTieBumpsVer: a same-stamp foreign write gets a new stamp | Undo, 2tasks | passes with fewer states. It removes the same-stamp case from the environment; it is not a bug in the app. |
| uLocalClearsOtherFieldSlot: a `len` change empties the task's `place` slot | Undo, 2tasks | survives (4,770 and 90,000 states). No U row says an offer stays; same family as REVIEW18 `uLocalClearsOtherTask`. |
| mBlueSrcStrict0: blue needs the source day to keep free time | Move, 3days | caught, BlueExact |
| mPlaceFixedOnTodo: a start time may be kept on the To-do list | Move, 3days | caught, FixedNeedsDay |
| mDstUsesSrcBudget: blue tests the next day's load against the source day's budget | Move, 3days | caught, BlueExact |
| mOfferOnlyBlue: only moves that clear the source day are offered | Move, 3days | caught, OfferComplete |
| mMoveToTodoWhenNextOver: Move puts the task on the To-do list when the next day would be far over | Move / 3days | pass (cannot happen with budgets 2 and 3) / caught, OfferSound |
| mToggleDoneClearsMin: ticking a task clears its length | Move, 3days | survives. No M row speaks about ticking. |
| sStampFromOwnLog: the stamp is taken from the last own line and the clock, not from the cache | clones, Store | caught, StampFresh |
| sApplyNeedsHigherLC: an entry is replaced only by a greater `(l, c)`, ignoring id and value | clones, Store | caught, CacheIsFold |
| sStampCFromField: with an empty cache and clock 0 the stamp is `(0, 0)` (repeat of REVIEW16 `sEmptyZero`) | clones, Store | caught, StampFresh |
| sTakeForeignNoMark: a foreign line that loses is not recorded as read | clones, Store | passes; equivalent (a line may be read again and still loses) |
| sOwnDoneIgnoresTorn: "caught up" ignores damaged own lines | clones, Store | passes; equivalent in the model (a damaged line applies nothing) |
| sR2OtherKeysOnly: between append and apply, foreign lines for other fields may be read | clones, Store | survives. S3 still holds: the pending line's own fields stay protected. |
| tESameTaskOnly: `E` counts only segments of the task being started | T small, `_jumpsS` | caught, NoOverlap (`_jumpsD`, `tJS`, `_jumpsS`) |
| tDoneAtTrueTime: a tick carries true time, not the device clock | T small | caught, DoneTimes (`_untick`, `_switch`, `_twotasks`, `_jumpsD`, `_ticks`, `tA`, `tD`, `tE2`) |
| tEndNoLowerClamp: the end is not raised to `run.start` | T small | caught, EndsAsRuled (`_ticks`, `tA`, `tB`, `tD`, `tE2`, `t0N`) |
| tStartOwnTicksOnly: Start looks only at ticks made on this install | T small | caught, RunningNotDone (`_jumpsD`, `_ticks`, `tA`, `tD`, `tE2`) |
| tLearnIgnoresUntick: rule 1 fires on any tick read, also one a later un-tick overruled | T small | caught, LearnEndsOnlyIfDone (`_ticks`, `tD`) |
| tCorrectEndsAtNowIfFull: a correction to 0 minutes ends at now | T small | caught, CorrectEndsAtM (all but `_jumpsR`, `_jumpsD`, which do not list it) |
| tSeeFiresOnStop: rule 3 fires on an equal stamp whatever the ids (same family as REVIEW19 `tSeeTieBothEnd`) | T small | caught, EndsAsRuled (`_ticks`, `tA`, `tB`, `tD`, `tE2`, `t0N`) |
| tEndKeepsRunIfNoSeg: `run = null` is written only when a segment is | `_untick`, `_twotasks`, `_jumpsR`, `_jumpsD`, `tA`, `tB`, `tD`, `t0N`, `tJ1` | caught, RunningNotDone, OneTimer (`_jumpsR`) or CorrectEndsAtM |
| tSwitchSameTask: starting a timer on the task already timed restarts it | T small | survives. Recorded time and overlap are unchanged; no T row says this start does nothing (6.1). |
| tSwitchStampReuse: a switch gives the new run the old run's stamp | T small | survives. Same class as REVIEW16 `tStopStampReuse`: stamp freshness is S2 and `StampFresh` in `WaypointStore`; T6 holds under any total order. |
| tSeeUsesLatest: when a `run` value is delivered, the install acts on that install's latest value | T small | survives. Equivalent to delivering the latest value first; the limit text in section 6 already declares re-delivery as not in the model. |
| tTickEndsAtDoneOfOther: a local tick and its `run = null` share one stamp (repeat of REVIEW18 `tTickOneStamp`) | T small | passes. Not a bug: it is what 1.12 says. |
| tStopLeavesRunOnZero: Stop is refused while no time has elapsed | T small | survives. No T row requires a stop to be accepted (same family as REVIEW18 `tCorrectKeepsRun`). |

- In total 31 planted bugs: 20 caught, 11 pass or survive.
- None of the 11 is a finding: 3 are equivalent in the model, 2 are not bugs, and 6 change only behaviour no row of that model covers.
- REVIEW20's two Undo survivors (`uSameDayKeepsSlot`, `uExpireOnlyOffered`) were not rerun: the model is unchanged, so they still survive, and section 11 now declares the missing step.

---

## REVIEW20.md status

| # | Status | Reason |
|---|---|---|
| Blocker 1: U2's last sentence | Fixed | The sentence is gone from the row and its exception from HARNESS layer 4. The cell says `UndoLive` is a check on the model only. Residues: minor 3 and nitpick 12. |
| Minor 1: an action that waited for a read pass | Fixed | New 0.1 sentence; all five REVIEW20 cases now have one outcome. Residues: minor 1 (the commit before a dropped action), minor 2 (no harness event), nitpick 13. |
| Minor 2: 7.5 and the To-do list | Fixed | "(or for the To-do list)". |
| Minor 3: HARNESS could not delete an unreadable cache | Fixed | "deleting the cache file" is now an operation of the app-private-storage interface. |
| Minor 4: two Undo mutants pass for lack of a regress step | Fixed by declaration | Section 11 names "a field going back to an earlier entry" as not in the model. The mutants still survive in the model. The declaration covers a slot an implementation "failed to empty", not the slot 1.12 step 6 keeps on purpose (minor 3). |
| Nitpick 1: dead conditional in `Switch` | Not fixed | Model unchanged. |
| Nitpick 2: the limit's parentheses | Not fixed | Text unchanged. |
| Nitpick 3: "the control it used" without a control | Not fixed | Text unchanged, and the phrase now also stands in 0.1. |
| Nitpick 4: discard principle against create-task inputs | Not fixed | Text unchanged. |
| Nitpick 5: HARNESS excludes S3 more widely | Not fixed | Unchanged and harmless. |
| Nitpick 6: the `[assumed]` paragraph cites wording 1.7 does not have | Not fixed | Text unchanged. |
| Nitpick 7: the first-take conjunct in `WriteWins` | Not fixed | Model unchanged and harmless. |
| Nitpick 8: 1.9 "run at once" inside a user action | Not fixed | Text unchanged. |
| Nitpick 9: a deleted cache shown for up to 30 seconds | Not fixed | Text unchanged. |
| Nitpick 10: 1.9 "the first read pass that reads a log" | Not fixed | Text unchanged. |
| Nitpick 11: 1.10 "is ended by a cache error" against the last step | Not fixed | Text unchanged. |
| Nitpick 12: 10.1 and the lock | Fixed | "after taking the lock (1.13)". Residue: nitpick 14 (order of the two stores). |

Verdict: 0 blockers, 0 majors, 3 minors, 15 nitpicks
