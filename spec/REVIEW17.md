# Waypoint spec: seventeenth adversarial review

No blockers, 1 major, 4 minors, 10 nitpicks (6 carried over unchanged, 4 new). Both REVIEW16 minors are fixed for the scenarios REVIEW16 gave. The major and one minor are leftovers of the new 10.7 sentence that says which tap opens the task view. Two minors are model gaps found by mutation testing (the Undo model has one task; the timer model never delivers an older `run` value after a newer one). I found no guarantee row (S, M, T, U) that a scenario breaks outside its stated exceptions, assumptions and known limits.

Nothing in `/home/user/erga-spec/` was modified. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review17/`:
- `/tmp/claude-0/s/749414063744/scratchpad/review17/base/`: copies of the models and configs, rerun outputs `out-<config>.txt`, and my extra config `WaypointUndo2.cfg`
- `/tmp/claude-0/s/749414063744/scratchpad/review17/cfgs/`: the extra timer configs from rounds 13–15 (`tA`, `tB`, `tD`, `tE2`, `t0N`)
- `/tmp/claude-0/s/749414063744/scratchpad/review17/m/<name>/`: one folder per mutant with its TLC output
- `/tmp/claude-0/s/749414063744/scratchpad/review17/m17.out`: the mutation summary
- `/tmp/claude-0/s/749414063744/scratchpad/review17/scripts/`: `run.sh`, `baseall.sh`, `mut.py`, `m17.py`, `m17b.py`

## Reproduction of section 11

| Row | Result |
|---|---|
| WaypointStore | 1,307,648 distinct, pass. Reproduced, on the changed model. |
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
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Constants, skew, `Jumps`, constraints and property lists in each `.cfg` match the table rows. |

- TLC reports version 2026.12.06, as section 11 says.
- Every "checked" row has its property in at least one `.cfg`.
- `WaypointStore.tla` is the only model file that differs from the round 16 copies. Its diff against `WaypointStore.before-r16.tla` is exactly the two changes the brief names.
- `diff SPEC.before-r16.md SPEC.md` shows only the 10.2, 10.7 and section 11 changes the brief names. `HARNESS.md` changed in one clause of layer 3. `STACK.md` is unchanged.
- The new row text "a line may be read again" is accurate: a TLC state dump of a tiny Store config has the re-take steps as self-loops.

---

## BLOCKER

None.

What I tried against the changed rules and the walk list:

- **S3 after the `Take` change.** I looked for a first application of an own line onto a cache that already holds a greater entry for the field. Each path reads the own-id logs before any foreign log:
  - a crash between steps 5 and 6 of 1.12;
  - step 5 failing after the whole line reached the file;
  - step 6 failing and the 1.9 rebuild;
  - a folder change made while in "Folder unavailable" mode, with the unapplied line arriving as a `.from-` copy.
- **10.2 pairs.** I walked {task view of X, task view of Y, panel, note opened on a card, note opened in a task view} in each opening order, with a dirty edit field and a dirty create-step input. Each has one outcome, except the two cases under MAJOR 1 and MINOR 1.
- **REVIEW16's three scenarios.** Each now has one outcome (see the status table).
- **Rows M, T, U.** I found no breaking scenario for M1c/M4 with a commit before the Move tap, T6 with a clock behind `L`, or U3 with an invalid raw value.

---

## MAJOR

**1. The new 10.7 sentence makes a tap on the "Undo" control of a card open the task view. [read]**

- Rules: 10.7 (new last sentence), 7.5, 7.3, 0.7, 10.2.
- Sentence: "A tap on a card anywhere but on its tick control, its timer control or the text of its note opens the task's task view."
- 7.5 puts a fourth control on the card: "`len` … on the task's card, 'Changed from N · Undo'". 0.7 calls it 'An "Undo" control (7.5)'. The exception list does not name it.
- Readings:
  - A: Undo is a control, so the tap makes the Undo of 7.3 and nothing else.
  - B: the list is exhaustive ("anywhere but"), so the tap opens the task view. Undo for `len` is then reached from the task view only, which shows "the `len` line of 7.5" too.
  - C: both rules apply. The tap writes `len` back and opens the task view.
- Scenario 1, different logs. X has `len` 30 and the user sets it to 45 in X's task view, then closes the view. X's card shows "Changed from 30 min · Undo". The user taps "Undo" on the card.
  - A: one edit, `len = 30`. No task view.
  - B: nothing is written. X's task view opens, and so the panel and any opened note close.
  - C: one edit, `len = 30`, and X's task view is open.
- Scenario 2. As above, but X's task view is still open and the user taps "Undo" on X's card beside it.
  - Under B this is "the tap that opens a task view (10.7) on the card of the task whose task view is open", which 10.2 says does nothing.
  - Under A it writes `len = 30`.
- Why MAJOR: I was unsure between MINOR and MAJOR. A careful reader takes A, which is how REVIEW16 rated the predecessor of this sentence. I chose the more severe class for three reasons:
  - The sentence is now an explicit exhaustive list, so a literal implementer writes the hit test from it.
  - Reading B is self-consistent, because the task view also carries the Undo line.
  - The difference is in the log, on the ordinary "change a length, undo it" path.
- Fix: add "or the 'Undo' control of 7.5" to the exception list, or say "anywhere but on a control or the text of its note".

---

## MINOR

**1. A tap on the "· guess" note: nothing, or the task view? [read]**

- Rules: 10.7 (new sentence), 8.4, 8.5.
- 8.4 marks only the two "· usually N" notes as "tappable"; "· guess" is "in grey" with no such word. 10.7 excepts "the text of its note" without that distinction.
- Readings:
  - A: "its note" is any note of 8.4. A tap on "guess" does not open the task view. 8.5 cannot open it either, because there is no `U` for "Use N". Nothing happens.
  - B: only a tappable note is excepted. "guess" is plain card text, so the tap opens the task view.
- Scenario: X has `len` 30 and fewer than three samples. The user taps the word "guess" on X's card. A: nothing. B: X's task view opens, and the panel and any opened note close.
- No log difference. It is a leftover of the REVIEW16 minor 1 fix.
- Fix: "the text of its tappable note (8.4)".

**2. "Restart the app" in 3.10 does not say what happens to memory-only state. [read]**

- Rules: 3.10 step 3, 1.8, 7.4, 0.7, 10.1.
- Sentence: "Store `F` as the folder, forget every log's `pos` and `head` (1.7), and restart the app (1.8)."
- 7.4 empties undo slots "when the app closes". 0.7 discards dirty fields "when the app closes". 10.1 treats the folder change as "a start of the app" and fixes only the view shown.
- Readings:
  - A: restart means close and start. Slots are gone, and dirty create-task inputs are discarded.
  - B: restart means running the startup steps of 1.8 again; the reference is to 1.8, and 1.10 reuses "the startup steps of 1.8" in-process. Slots and create inputs survive. `HARNESS.md` layer 1 has the core return "restart" to the shell and does not say the core's state is dropped.
- Scenario, different logs. The user moves X from Monday to Tuesday, and Monday shows "Moved X to Tuesday · Undo". The user opens Settings, changes the folder, and comes back to Monday.
  - A: no Undo line.
  - B: the cache is kept, so the entry's stamp still equals the slot's stamp and the line is on offer. Tapping it writes an edit.
- A careful reader takes A. U4 does not decide it, because it speaks only of "the app closes".
- Fix: "restart the app (it closes as in 7.4 and 0.7, then starts as in 1.8)".

**3. `WaypointUndo` has one task, so the cross-task halves of U1 and U2 cannot fail. [TLC]**

- Rules: U1 ("of that field"), U2 ("touches no other field"), 7.1 ("one undo slot per task for each of the fields"), section 11 row `WaypointUndo` ("1 task").
- With `Tasks = {t1}`, "no other field" means the other field of the same task only. Three planted bugs that mix tasks pass the shipped config with the base state count (10,440):
  - `uUndoAnySlot`: Undo on a task restores the `before` of the newest slot of that field on any task.
  - `uUndoAllTasks`: Undo writes `before` into that field of every task.
  - `uSlotPerField`: one slot per field, shared by all tasks.
- All three are caught with my `WaypointUndo2.cfg` (2 tasks, 2 values, `MaxVer` 2; the base model passes it with 160,000 states): the first two by `UndoRestores`, the third by `UndoFresh`.
- App behaviour of the first bug: the user changes `len` of A from 30 to 45, then `len` of B from 20 to 60, then taps Undo on A's card. SPEC: A is 30 again. Mutant: A becomes 20. U2 is false.
- Why MINOR: the table states the size, and the bugs are less likely than the ones the model does catch. But U2 is a primary row and the check cannot fail at the shipped size.
- Fix: ship the two-task config as a second row.

**4. The timer model never delivers an older `run` value after a newer one; the known limit says "in every order". [TLC]**

- Rules: 6.3 rule 3 ("Some other install's `run` is not null", read from the cache), T2b ("rule 3 fires only for a run with a greater stamp"), section 6 known limits, last bullet, 1.7, 3.10 step 3.
- The bullet says: "The model delivers lines one at a time in every order". That is true for `done` values (`Learn` takes any unread value). It is false for `run` values: `See(d, e, i)` has the guard `i > seenI[d][e]`, so one install's values arrive in increasing order, with gaps.
- In the app an older `run` line is processed after a newer one whenever a log is read again over a kept cache: a failed resume test (1.7), or every log after a folder change (3.10 step 3). This is the same class as REVIEW16 minor 2, in the timer model.
- Mutant `tReDeliver` removes the guard, so an old value can be delivered late; rule 3 is still tested on the delivered value. It passes every config I ran: `tA` (107,041 states against 103,195), `tB`, `tE2`, `t0N`, `tD` and `_jumpsR`. All invariants pass, including `EndsAsRuled`, `OneTimer` and `Exact`.
- Trace from TLC (`t0N` plus a probe property, in `m/tReDeliver/`):
  1. Install 1 starts a timer on t1 (stamp 1).
  2. Install 2 starts a timer on t1 (stamp 1; it wins the id tie-break).
  3. Install 2 stops (its `run` is off, stamp 3).
  4. Install 1 reads the "off" value first; its timer keeps running.
  5. Install 1 then reads install 2's old "on" value. Its timer is ended at that run's start.
- SPEC: after step 4 the cache holds `run = null` for install 2, and the older line cannot replace it (1.5), so rule 3 does not hold and the timer runs on.
- Why it survives: `EndsAsRuled` accepts any historical value of the other install with a greater stamp; it does not ask that the value is the other install's current one in the reader's cache.
- Why MINOR: the bug is "rule 3 tested per line instead of on the cache", which 6.3 words clearly against. No row is literally false with it, since T2b names only the stamp. But the declaration is wrong, and T2b's rule-3 clause is weaker than 6.3.
- Fix: drop the guard in `See`, keep `seenI` as the maximum, test rule 3 against the newest value seen, and add "the other run is the newest value this install has seen" to `EndsAsRuled`. Or correct the bullet.

---

## NITPICK

1. **The conditional in `Switch` is still dead** (REVIEW16 nitpick 1). Model unchanged.
2. **The limit's parentheses are still incomplete** (REVIEW16 nitpick 2). Text unchanged.
3. **"The control it used" when the action used no control** (REVIEW16 nitpick 3). Unchanged.
4. **Discard principle against create-task inputs** (REVIEW16 nitpick 4). Unchanged.
5. **HARNESS excludes S3 more widely than SPEC** (REVIEW16 nitpick 5). Unchanged and harmless.
6. **The `[assumed]` paragraph cites wording 1.7 does not have** (REVIEW16 nitpick 6). Unchanged.
7. **10.2 still lists "Task view: opened from a card (10.7)" among the view descriptions.** The same paragraph says the task view is not a view. The clause now only repeats the new last sentence of 10.7.
8. **"As if the user had closed each" is now said twice.** The first sentence of the paragraph says it for going to another day or view. The new sentence "Whatever closes the task view, the panel or a note in this paragraph closes it as if the user had" covers that too.
9. **TLC trace dumps are back in the spec folder.** `WaypointStore_TTrace_1796685616.tla/.bin` and `WaypointStore_TTrace_1796685617.tla/.bin` are counterexample dumps of the two failing Store configs. REVIEW5 reported the same and REVIEW6 found them removed. `run.sh` has no `-metadir`, so every failing run leaves them there.
10. **The new conjunct in `WriteWins` changes nothing for the correct model.** I restored the old formula on the new model (`sOldWriteWins`): it passes both configs with the same state counts. A correct re-take changes no variable, so it is a stuttering step and `[…]_vars` accepts it. The conjunct matters only for a model in which a re-take changes the cache, and `CacheIsFold` catches that first. Harmless.

---

## Mutation coverage

Configs: the shipped small ones; the round 13–15 timer configs (`tA`, `tB`, `tD`, `tE2`: 2 installs with the second clock 2 ahead; `t0N`: equal clocks with `NoDoubleCount`); and `WaypointUndo2` (2 tasks). The base models pass all of them.

Two rows are not new bugs and are not counted in the totals: `sOwnAlways` is REVIEW16's, rerun to verify the fix, and `sOldWriteWins` is a sanity check. Every other bug is absent from REVIEW3–16.

| Planted bug | Config | Result |
|---|---|---|
| sOwnAlways (REVIEW16): a line from the own log always replaces an entry written by another id | Store / clones | caught, CacheIsFold / pass (equivalent there: both devices carry the one id) |
| sOldWriteWins (sanity): `WriteWins` without the first-take conjunct | Store, clones | passes with the base state counts (nitpick 10) |
| sReReadForce: a line read a second time overwrites the cache entry | Store, clones | caught, CacheIsFold |
| sReReadOwnForce: the same, for the own log only | Store, clones | caught, CacheIsFold |
| sReReadSameWriter: a line read again overwrites when the entry was written by the same id (replay of one file) | Store, clones | caught, CacheIsFold |
| sReReadNoR2: lines already read may be read again between an append and its apply | Store, clones | passes; equivalent (a correct re-read changes nothing) |
| mOverNextBudget: offers test the day's load against the next weekday's budget | Move, 3days | caught, OfferComplete |
| mLoadFixedTwice: a task with a start time counts twice in the load | Move, 3days | caught, LoadCountsAll |
| mMoveOverflowTodo: Move puts a task longer than the next day's budget on the To-do list | Move / 3days | pass (cannot happen with budgets 2 and 3) / caught, OfferSound |
| mMoveUnticksOthers: Move un-ticks the other tasks of the source day | Move, 3days | caught, OfferSound |
| mBlueSrcBefore: blue tolerates 1 minute over on the source day when it has a task with a start time | Move, 3days | caught, BlueExact |
| uTieAny: a same-stamp write wins whatever its value | Undo | caught, UndoFresh |
| uUndoIfDiffers: Undo refused when `before` equals the current value | Undo | passes; equivalent (the model has no slot with `before` = `after`; declared in section 11) |
| uSlotPerField: one slot per field shared by all tasks | Undo / Undo2 | **survives** / caught, UndoFresh (minor 3) |
| uUndoAllTasks: Undo writes `before` into that field of every task | Undo / Undo2 | **survives** / caught, UndoRestores (minor 3) |
| uUndoAnySlot: Undo takes `before` from the newest slot of that field on any task | Undo / Undo2 | **survives** / caught, UndoRestores (minor 3) |
| tWinnerByDevice: the winning `done` value is chosen by install first, then stamp | tA, tD, tE2, _ticks, _untick | survives (`_ticks`: 1,272,779 states against 1,305,239). The order is still total and the same on every install, so no T row breaks; the stamp order is section 1's, and `WriteWins` covers it there. |
| tR3min1: rule 3 ends at least one unit after the timer's start | tA, tB, tE2, t0N, tD / _jumpsR | caught, EndsAsRuled / pass (time 0 only) |
| tReDeliver: an older `run` value can be delivered after a newer one and rule 3 is tested on it | tA, tB, tE2, t0N, tD, _jumpsR | **survives** (minor 4) |
| tSegTaskOther: a segment ended by rule 3 is booked on the other task | tB, tE2 / tA, t0N, tD | caught, Exact / pass (one task) |
| tRule1OnlyOnce: rule 1 does not fire for a task this install has seen ticked before | _ticks / tA, tD, tE2 | caught, RunningNotDone / pass (fewer than three done-changes) |
| tEndCapTrue: the end is capped at true time, not the device clock | tA, tB, tE2, tD, _untick / t0N | caught, EndsAsRuled / pass (equal clocks) |

In total 20 new planted bugs: 13 caught, 2 equivalent, 5 survive. Four of the survivors are findings: three in minor 3 and one in minor 4.

- The `Take` change works: all three re-read bugs and REVIEW16's `sOwnAlways` are caught by `CacheIsFold`.
- `tRule1OnlyOnce` is caught only by `_ticks`, which confirms that row's "several ticks" claim is live.
- `tSegTaskOther` needs two installs and two tasks with rule 3. Among the shipped small configs none has that; `WaypointTimer`, `_skewB`, `_noskew` and `_switch2` do, and were not rerun.

---

## REVIEW16.md status

| # | Status | Reason |
|---|---|---|
| Minor 1: "a tap on the card … does nothing" against the card's controls | Fixed, with two leftovers | 10.7 now says which tap opens the task view, and 10.2 names that tap. Scenario 1 (tick control): the tick is written. Scenario 2 (note on the card beside the open view): the note opens and the view closes. Scenario 3 (note opened in the view, tapped on the card): nothing, by "the same note". Leftovers: the exception list omits the "Undo" control of 7.5 (major 1) and does not say whether "· guess" counts (minor 1). |
| Minor 2: S1 never checked for an own line that loses | Fixed | `Take` lost its `\notin read[d]` guard; state counts unchanged. `sOwnAlways` now fails `CacheIsFold` in `WaypointStore`, and three more re-read bugs are caught in both configs. Section 11 says "a line may be read again". |
| Nitpick 1: dead conditional in `Switch` | Not fixed | Model unchanged. |
| Nitpick 2: the limit's parentheses incomplete | Not fixed | Text unchanged. |
| Nitpick 3: "the control it used" without a control | Not fixed | Text unchanged. |
| Nitpick 4: discard principle against create-task inputs | Not fixed | Text unchanged. |
| Nitpick 5: HARNESS excludes S3 more widely than SPEC | Not fixed | Unchanged and harmless. |
| Nitpick 6: the `[assumed]` paragraph cites wording 1.7 does not have | Not fixed | Text unchanged. |
| Nitpick 7: 10.7 calls the task view "the view" | Partly | 10.7 now says "the task view closes". 10.2 still lists "Task view: opened from a card (10.7)" among the views (nitpick 7 here). |
| Nitpick 8: closed by opening something else, "by the user" or "by the app"? | Fixed | "Whatever closes the task view, the panel or a note in this paragraph closes it as if the user had." It now duplicates the first sentence (nitpick 8 here). |
| Nitpick 9: HARNESS layer 3 does not name the no-op taps | Fixed | Layer 3 now lists "the taps 10.2 says do nothing". |
| Nitpick 10: "which TLC cannot tell from no step" | Fixed | Now "the right behaviour is a step that changes nothing, so the model has no action for it", which is accurate. |

Verdict: 0 blockers, 1 majors, 4 minors, 10 nitpicks
