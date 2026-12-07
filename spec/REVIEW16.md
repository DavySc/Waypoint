# Waypoint spec: sixteenth adversarial review

No blockers, no majors, 2 minors, 10 nitpicks (6 carried over unchanged from REVIEW15, 4 new). All three REVIEW15 minors are fixed. One new minor is a leftover of the new 10.2 "does nothing" sentence. The other is a gap in the Store model that REVIEW11 saw and wrongly called an equivalent mutant. I found no guarantee row (S, M, T, U) that a scenario breaks outside its stated exceptions, assumptions and known limits.

Nothing in `/home/user/erga-spec/` was modified. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review16/`:
- `base/`: copies of the models and configs, with rerun outputs `out-<config>.txt`
- `cfgs/`: the extra timer configs from rounds 13–15
- `m/<name>/`: one folder per mutant with its TLC output
- `m16.out`: the mutation summary
- `retake/`: the Store model with re-reading allowed, and that model with the surviving mutant
- `scripts/`: `run.sh`, `baseall.sh`, `mut.py`, `m16.py`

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
- All `.tla` and `.cfg` files are byte-identical to the round 15 copies.
- `diff SPEC.before-r15.md SPEC.md` shows exactly the four changes the brief names (0.7 twice, 10.2 twice, section 11 once) and nothing else.

---

## BLOCKER

None.

What I tried against the changed rules and the walk list:

- **10.2 and 0.7.** I walked every pair of {task view of X, task view of Y, panel, note on a card, note in a task view}, in each opening order, with a dirty edit field and a dirty create-step input, and with a commit that stops at 1.12 step 2. Each has one outcome, except the case in minor 1.
- **Folder changed there and back (F → G → F).** The newer own log arrives in F as a `.from-` copy and is read as an own-id log. New edits go to F's older own log, and stamps come from the kept cache. Nothing is lost or duplicated.
- **Crash inside 3.10.** A crash during a copy leaves a prefix file that a retry treats as "different bytes". A crash between storing `F` and forgetting `pos` is safe, because the resume test fails on any file that differs.
- **Own log missing with `pos` > 0.** The first edit stops at step 2, the repair and pass reset `pos`, and the next edit goes through.
- **Clock reading replaced by 0; a segment end in the future.** Later starts take `E`, and no negative segment is written.
- **Same-value write and the undo slot.** A user write equal to the effective value but not the raw one goes through and fills the slot with `before` = `after`. That is consistent with 7.1 and with section 11's "`before` being the effective value" exclusion.
- **Section 11's new exclusion.** The statement is accurate: the correct behaviour is a stuttering step in `WaypointUndo`.

---

## MAJOR

None.

---

## MINOR

**1. "A tap on the card of the task whose task view is open … does nothing" collides with the controls on that card. [read]**

- Rules: 10.2 (new sentence), 10.7, 10.3, 8.4, 8.5, 3.4.
- Sentence: "A control that would go to the view or day already shown does nothing, as do … a tap on the card of the task whose task view is open, …".
- No rule says which tap on a card opens the task view. The only text is "Task view: opened from a card (10.7)". So "a tap on the card" is used here for the first time and is not defined.
- 10.7 puts a tick control, a timer control and the tappable note of 8.4 on the card.
- The new sentence itself establishes that X's card can be tapped while X's task view is open.
- Readings:
  - Reading A: only the tap that would open the task view does nothing. The card's own controls work as always.
  - Reading B: any tap on that card does nothing, as the sentence literally says.
- Scenario 1, different logs. X's task view is open and the user taps the tick control on X's card.
  - A: one edit, `done = now`, with the timer rule if X is being timed.
  - B: nothing is written.
- Scenario 2, two rules of the same paragraph against each other. X's task view is open, no note is open, and the user taps "· usually 50 min" on X's card, not in the task view.
  - By "Opening a note … also closes the task view, unless the note was tapped in that task view": the note opens and X's task view closes, discarding a dirty create-step input.
  - By "a tap on the card of the task whose task view is open … does nothing": nothing happens.
- Scenario 3. X's note was opened inside X's task view, and the user taps the note text on X's card.
  - "A tap on the text of a note that is open" does nothing: the task view stays and N stays.
  - Or it is a note tapped outside the task view: the task view closes and the note is opened again with a new N.
  - The text does not say whether "a note that is open" is identified by its task or by the place it was tapped.
- Why MINOR and not MAJOR: a careful reader takes A, and the case needs the card to be reachable beside its own open task view. It is a leftover of the REVIEW15 minor 1 fix.
- Fix: say which tap opens the task view, name that tap in the "does nothing" sentence, and say that a note is the same note wherever its text is tapped.

**2. S1 "whatever the reading order" is never checked for an own line that loses, and section 11 does not say so. [TLC]**

- Rules: 1.5, 1.7 ("processed again from its first byte (applying a line twice changes nothing)"), 3.10 step 3, rows S1 and S4, section 11.
- In `WaypointStore`, `Take` has the guard `<<e, i>> \notin read[d]`, so no line is ever applied twice. R1 and R2 force every own line to be applied before any foreign line read after it was written.
- So an own line is always the greatest entry when it is applied. `WriteWins` passing is exactly that statement.
- The order "newer foreign line first, older own line after" does not exist in the model. In the app it happens whenever the own log is read again over a kept cache:
  - the own log's resume test fails (1.7);
  - `pos` is forgotten at a folder change (3.10 step 3).
- Mutant `sOwnAlways`: a line read from the own log replaces the cache entry whenever that entry was written by another install id. It passes `WaypointStore` (1,307,648 states, the same count as the base) and `WaypointStore_clones` (152,580).
- Behaviour of the bug in the app:
  1. A writes `len = 30` on X with stamp (100, 0, A).
  2. B reads it and writes `len = 45` with stamp (200, 0, B). A reads that; both show 45.
  3. A's own log fails the resume test once (the sync tool put an older version back and then the current one) and is processed again from byte 0. B's log is not re-read.
  4. SPEC: (100, 0, A) is not greater, so nothing changes.
  5. Mutant: A's cache holds `len = 30` again. A shows 30 and B shows 45 until A's cache is rebuilt. S1 and S4 are false.
- Evidence that the model can check it. In `retake/` I removed the `\notin read[d]` guard and restricted `WriteWins` to the first take of a line.
  - The base model still passes both configs with the same state counts.
  - The same mutant then fails `CacheIsFold` in `WaypointStore` after 5,392 states.
- REVIEW11 planted nearly the same bug (`sL`) and listed it as "equivalent under R1 and R2". That holds inside the model and not in the app.
- Section 11's "not in the model" paragraph names the repair, the resume test, conflict-copy names, failed writes and deleting a cache. It does not name applying a line a second time or an own line that loses, while S1 says "whatever the reading order" and is tagged checked.
- Why MINOR and not MAJOR: I was unsure, since S1 is a primary row. I stayed with MINOR for three reasons:
  - The model has one `Apply` for all lines and does check it in every order for foreign lines.
  - An implementer who follows 1.5 literally makes no own/foreign distinction.
  - The trigger is the rare re-read path.
- Fix: the two-line model change above, or one more item in the section 11 list.

---

## NITPICK

1. **The conditional in `Switch` is still dead** (REVIEW15 nitpick 1). The model is unchanged.
2. **The limit's parentheses are still incomplete** (REVIEW15 nitpick 2). Text unchanged.
3. **"The control it used" when the action used no control** (REVIEW15 nitpick 3). Unchanged.
4. **Discard principle against create-task inputs** (REVIEW15 nitpick 4). Unchanged.
5. **HARNESS excludes S3 more widely than SPEC** (REVIEW15 nitpick 5). Unchanged and harmless.
6. **The `[assumed]` paragraph cites wording 1.7 does not have** (REVIEW15 nitpick 6). Unchanged.
7. **10.7 still calls the task view "the view".** "If the task stops being visible while its task view is open, the view closes after that edit or read pass." 10.2 now defines the views as the Day view, the To-do view and Settings. 0.7 was cleaned of this wording and 10.7 was not. The same paragraph of 10.2 also still lists "Task view: opened from a card" among the view descriptions. A reader resolves it.
8. **A task view closed by opening something else: "by the user" or "by the app"?** 0.7 discards the create-step input when the task view closes "by the app (10.7) or, for the create-step input, by the user". 10.2 says "as if the user had closed each" only for going to another day or view. It does not say it for "Opening a task view closes … any other open task view", "Opening the panel closes the task view" or "Opening a note … closes the task view". The general clause "when what it belongs to stops being shown" gives the answer (discarded) in every case.
9. **HARNESS layer 3 does not name the new no-op taps.** Its generator lists "opening and closing a task view, the panel and a note". It does not list a tap on the card of the open task, on the day total with the panel open, or on the text of an open note. So "does nothing, but the commit of 0.7 still happens" and "its N stays" are not sure to be compared. `HARNESS.md` has not changed since round 13.
10. **Section 11: "which TLC cannot tell from no step".** That is true of the correct behaviour only. A wrong implementation of a same-value write is not a stuttering step, and TLC sees it once the action exists. REVIEW15's `uSameVal` reached 15,138 states against 10,440. The exclusion is declared, so this is wording only.

---

## Mutation coverage

Configs: the shipped small ones, and the round 13–15 configs:
- `tA`, `tB`, `tD`, `tE2`: 2 installs with the second clock 2 ahead, with different task and tick bounds.
- `t0N`: 2 installs, equal clocks, with `NoDoubleCount`.
- `tJ1`, `tJS`: 1 install with a jumping clock.

The base model passes all of them. None of these bugs appears in REVIEW3–15, except that `sOwnAlways` is close to REVIEW11's `sL`; it is rerun because I disagree with that verdict.

| Planted bug | Config | Result |
|---|---|---|
| sEmptyZero: with an empty cache and the clock at 0 the stamp is (0, 0), not (0, 1) | Store, clones | caught, StampFresh |
| sR2Src: R2 tests whether the source file's owner has applied its own log, not the reader | Store / clones | caught, WriteWins / pass (S3 is not claimed between clones) |
| sR1OtherKey: an edit is allowed while own lines for other fields are not yet applied | Store, clones | survives. Two own edits can share a stamp on different fields. No S row speaks about that, and S3 still holds for each field. |
| sOwnAlways: a line from the own log always replaces an entry written by another id | Store, clones | **survives** (minor 2). Caught by CacheIsFold once re-reading is allowed. |
| mOfferNotDay0: no offers on the first day when there are more than two days | Move / 3days | pass (the guard is inactive with two days) / caught, OfferComplete |
| mOverTol: offers only when the day is over by more than 1 | Move, 3days | caught, OfferComplete |
| mBlueOther: blue also when the next day would fit without one of its done tasks | Move, 3days | caught, BlueExact |
| mMoveUnfix: putting a task on the To-do list un-ticks it | Move, 3days | survives. No M row speaks about `Place`; M2's "done … untouched" is about Move. |
| uUndoWritesAfter: Undo writes `after` instead of `before` | Undo | caught, UndoRestores |
| uSlotAfterOld: the slot stores the old value as `after` | Undo | caught, OfferedAfterChange |
| uFillsVsSlot: "same day" is judged against the slot's `after`, not the current value | Undo | caught, OfferedAfterChange |
| uRemoteEmpties: a write from another install empties the slot | Undo | passes; equivalent (the stamp has moved, so the slot can never be on offer again) |
| tRule1StampGate: rule 1 fires only when the tick's stamp is above the run's | tA, tE2, tD, _jumpsD / tB, t0N | caught, RunningNotDone / pass (no ticks there) |
| tRule3SkipSameTask: rule 3 is skipped when both runs are on the same task | tA, tB, tE2, t0N, tD, _jumpsR | caught, OneTimer |
| tSeeAtOwnClock: rule 3 converts the other run's `start` to this device's clock | tA, tB, tE2, tD / t0N | caught, EndsAsRuled / pass (equal clocks) |
| tSeePlus1: rule 3 ends one unit after the other run's `start` | tA, tB, tE2, t0N, tD | caught, EndsAsRuled |
| tEndClampOrder: `e = min(max(start, x), now)` instead of `max(start, min(x, now))` | _untick, _twotasks, tA, tB, tE2, t0N, tD, tJ1, tJS, _jumpsR, _jumpsD | passes; equivalent (differs only when `start > now`, and no segment is written either way) |
| tStopStampReuse: Stop publishes `run = null` with the previous stamp | _untick, _twotasks, tA, tB, tE2, t0N, tD, _jumpsR | survives. Stamps are a logical counter in the timer model (declared in section 6); in the app this is a stamp bug that `StampFresh` in the Store model covers. |
| tTickAtStart: ticking the timed task writes `done` = the run's `start`, not now | _untick, _twotasks, tA, tE2, tD / tB, t0N | caught, DoneTimes / pass (no ticks) |
| tLearnBeforeApply: rule 1 is tested before the delivered tick is applied | tA, tE2, tD, _ticks / tB, t0N | caught, RunningNotDone / pass (no ticks) |
| tStartBlockedBack: Start is refused while the clock is behind `E` | _untick, _twotasks, tJ1, _jumpsR | survives. No T row requires that a start is possible. |
| tSwitchTickOld: a switch is refused when the old task is known done | _untick, _twotasks, tA, tB, tE2, t0N, tD | passes; equivalent (T1 makes the guard always true) |
| tSeeIdleCk: rule 3 also fires for any run value that is not the other install's latest | tA, tB, tE2, t0N, tD / _jumpsR | caught, EndsAsRuled / pass (`BoundR`: the second install publishes one value) |

In total 23 planted bugs: 14 caught, 3 equivalent, 6 survive.

- `sOwnAlways` is the one survivor that touches a guarantee row.
- `sR1OtherKey` shows that S3's remark "fails without 1.12 step 2" is checked for removing the whole step only. A step 2 weakened to "own lines for the same field" passes both configs. No row is broken, so it is listed here only.
- The step properties `LearnEndsAtWinner`, `TickEndsOnlyOwn` and `CorrectEndsAtM` caught none of this round's bugs; earlier rounds showed them live.

---

## REVIEW15.md status

| # | Status | Reason |
|---|---|---|
| Minor 1: opening a task view while another is open; tapping the open task's own card | Fixed, with a leftover | 10.2: "Opening a task view closes the panel, an opened note and any other open task view, so at most one task view is open", and a tap on the card of the open task does nothing. The "buy milk" scenario now has one outcome: nothing is written. Leftover: what "a tap on the card" covers (minor 1 here). |
| Minor 2: tapping a note that is already open | Fixed | 10.2: "a tap on the text of a note that is open (its N stays)" does nothing. The scenario now writes `len = 45` only. Leftover: the same note shown in two places (minor 1, scenario 3). |
| Minor 3: a same-value user write not in the Undo model and not declared | Fixed, by declaration | Section 11 now lists it under "Not in `WaypointUndo`", which is one of the two fixes REVIEW15 offered. The declaration is accurate; the model is unchanged, so `uSameVal` would still survive. See nitpick 10. |
| Nitpick 1: dead conditional in `Switch` | Not fixed | Model unchanged. |
| Nitpick 2: the limit's parentheses incomplete | Not fixed | Text unchanged. |
| Nitpick 3: "the control it used" without a control | Not fixed | Text unchanged. |
| Nitpick 4: discard principle against create-task inputs | Not fixed | Text unchanged. |
| Nitpick 5: HARNESS excludes S3 more widely than SPEC | Not fixed | Unchanged and harmless. |
| Nitpick 6: the `[assumed]` paragraph cites wording 1.7 does not have | Not fixed | Text unchanged. |
| Nitpick 7: 0.7 "closing a view" | Fixed | 0.7 now says "closing the task view, the panel or a note" and "a task view the user wanted to close stays open". The same slip remains in 10.7 (nitpick 7 here). |
| Nitpick 8: "does nothing" against the commit of 0.7 | Fixed | "'Does nothing' here leaves the commit of 0.7 before the action as it is." |
| Nitpick 9: tapping the day total while the panel is open | Fixed | It is now in the "does nothing" list. |

Verdict: 0 blockers, 0 majors, 2 minors, 10 nitpicks
