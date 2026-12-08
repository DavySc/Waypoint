# Waypoint spec: twenty-second adversarial review

0 blockers, 0 majors, 4 minors, 16 nitpicks (13 carried over unchanged, 3 new).

- REVIEW21's three minors are fixed. One of the fixes (the new wording of row U2) opens minor 1 below.
- I found no scenario that breaks a guarantee row (S, M, T, U) outside its stated exceptions.
- Minors 2 and 4 are ambiguities that give different log bytes on narrow paths. Minor 3 is a hole in the Move configs found by mutation.

Nothing in `/home/user/erga-spec/` was modified and no trace files were left there. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review22/`:
- `/tmp/claude-0/s/749414063744/scratchpad/review22/base/`: copies of the models and configs, rerun outputs `out-<config>.txt`, the reviewer timer configs `tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS` from earlier rounds, and my two new configs `S3ops.cfg` and `M0budget.cfg`
- `/tmp/claude-0/s/749414063744/scratchpad/review22/m/<name>/`: one folder per mutant with its TLC output
- `/tmp/claude-0/s/749414063744/scratchpad/review22/m1.out`: summary of the first mutation batch
- `/tmp/claude-0/s/749414063744/scratchpad/review22/probe/m0/`: the unmutated Move model on budgets 1, 0, 1
- `/tmp/claude-0/s/749414063744/scratchpad/review22/scripts/`: the mutation scripts `m1.py`, `m2.py`, `m3.py`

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
- The diffs against the `*.before-r21.*` files show exactly the changes the brief names. In `WaypointUndo.tla` only the comment above `UndoLive` changed. No `.cfg` is newer than round 21.

---

## BLOCKER

None.

What I tried against the changed rules without finding a break:

- **Row U1 with its new exception.** A stale slot whose own later write was applied needs a failed step 5 or 6: every other own write to the field refills or empties the slot. Both failure paths fall under the limit on lost own lines, which now names U1.
- **Row U1 after a foreign line is lost.** Own change s1, a foreign write s2 wins, the cache is rebuilt while the foreign log is absent. The offer comes back, and the field does hold exactly the user's own latest change, so U1 holds.
- **Row U2 as reworded.** A completed Undo writes `before` with a fresh stamp and empties the slot, also when `before` came from an invalid raw value or step 1 drops the write. The step 2 and 3 stops are minor 1.
- **0.1 and 0.7, order of commit and test.** Six cases have one outcome each:
  - a tick that became an un-tick, with a dirty title;
  - an Undo whose slot the commit refills;
  - a note that the pass removed and the commit brings back;
  - Enter in the 6.5 field with a dirty title;
  - a commit that stops at step 2;
  - a commit that fails in step 5.
- **0.1 against T1, T6 and M2.** Start after a foreign tick, Stop after rule 3 and Move on a task no longer offered are all not carried out.
- **3.10 "whatever that action does".** The text goes away also when the next action is step 1's "nothing is done".
- **S1–S5, T2–T7, M1–M4.** I walked each row with clones, crash points, there-and-back folder changes and invalid raw values, and found nothing outside the declared limits.

---

## MAJOR

None.

- Every "checked" cell has its property in a config, and each property I targeted can fail (see the mutation table).
- The main-path walk (first run, create, place, start, switch, stop, tick, delete, edit length, undo, move, folder change) gives one byte sequence per step, apart from the random ids.

---

## MINOR

**1. Row U2's new condition has two readings for an Undo stopped at step 2 or 3 of 1.12; HARNESS layer 4 follows the false one. [read]**

- Rules: row U2 (new wording), 1.12 steps 2 and 3, section 3 opening paragraph, 7.3, HARNESS layer 4.
- Sentence: "An Undo whose edit went through 1.12 without a failure in step 5 or 6 restores exactly the value before that change, touches no other field, and is then no longer on offer."
- Scenario:
  1. The user changes `len` from 30 to 45. Undo is on offer.
  2. The own log is changed behind the app (replaced, shrunk or removed by the sync tool or the user). Step 2's "caught up" test will fail.
  3. The user taps "Undo". 1.12 stops at step 2. By section 3 "the tap itself does not empty the undo slot".
  4. `len` is still 45 and Undo is still on offer.
- Reading A: "went through" means the edit completed all six steps. The row does not speak about this tap, and it is true.
- Reading B: the edit entered 1.12 and had no failure in step 5 or 6, which is the case here. The row claims a restore and "no longer on offer". Both are false.
- Reading B is not far-fetched: under reading A the words "without a failure in step 5 or 6" would be redundant.
- The same holds for step 3 (stamp limit). Under reading A the row also stops covering an Undo dropped at step 1, which 7.3 does define.
- HARNESS layer 4 says "U2 and U3 not for an edit that failed in 1.12 step 5 or 6" and injects replaced and shrunk logs. A simulator written from that sentence asserts U2 after the tap in step 3 and reports a failure on a correct core.
- U3 has the same wording but is safe: an action stopped at step 2 does not "change `len`".
- Why MINOR and not BLOCKER: section 3 fixes the behaviour, so no implementer builds something different. The idiomatic reading makes the row true. The damage is a wrong assertion in the harness.
- Fix: "An Undo whose edit was written and applied (1.12 steps 5 and 6 succeeded), or whose write step 1 dropped"; the same in HARNESS, naming steps 2 and 3.

**2. Input in another field that leaves its content unchanged: is the dirty field committed? [read]**

- Rule: 0.7.
- Sentences: "a dirty field that edits an existing value is committed immediately before any other user action: using any other control, changing the content of another field, going to another view or day, closing the task view, the panel or a note." And: "input that leaves the content as it was (a character a number field drops) does not make it dirty".
- Scenario:
  1. The task view is open. The title field is dirty ("Buy oat milk").
  2. The user puts the cursor in the length field (showing "30") and types "x". The number field drops it.
  3. The app closes, or another device deletes the task. 0.7 discards dirty fields in both cases.
- Reading 1: the keystroke is "another user action", so the title is committed in step 2. One line is in the log.
- Reading 2: the list after the colon says what counts, and the content of the other field did not change. No commit; the title is discarded in step 3. No line.
- The same question arises for pasting identical text over a selection and for Backspace in an empty create input.
- The new sentence in 0.7 covers actions the book says "do nothing" or are "not carried out"; this input is described by neither phrase.
- STACK says the core filters number fields, so the core does receive the event and must decide.
- Why MINOR: a narrow sequence, and under reading 2 the next real action usually commits anyway.
- Fix: one clause in 0.7, for example "input in another field counts also when it leaves that field's content as it was".

**3. No Move config has a day with budget 0, so two plausible offer bugs pass M2. [TLC]**

- Rules: row M2 ("Every such task is offered"), 2.5 (budget 0–1440), 5.1, 5.3, section 11 rows `WaypointMove` and `WaypointMove_3days`.
- The shipped budgets are 2, 3 and 1, 1, 2.
- `mNotOfferedIfDstBudgetZero` (no offer when the next day's budget is 0) passes both configs with unchanged state counts (27,000 and 1,764).
- `mNotOfferedIfSrcBudgetZero` (no offer on a day whose own budget is 0) passes both as well.
- With budgets 1, 0, 1 (`M0budget.cfg`) both are caught by `OfferComplete`; the unmutated model passes that config (1,764 states).
- A core that treats budget 0 as "no budget set" is a plausible implementation mistake. Layer 2 replays only the shipped sizes; layer 3 would have to hit a zero budget by chance.
- Why MINOR: the property exists and can fail; only a boundary value is missing.
- Fix: change `MCBudget3` to include a 0, or add a row.

**4. A step move (3.8) that had to wait: "a new place in the list" is not defined once the list has changed. [read]**

- Rules: 3.8 "Move a step to a new place in the list of 4.3", 0.1 ("still stands for the same action on the same item"), STACK "What goes where".
- STACK says what is reported for a drag of 3.6 ("the task and the target it was dropped on"). It says nothing for a step move.
- Scenario:
  1. Task X has steps a, b, c (`pos` 1, 2, 3). A read pass is in progress.
  2. The user drops c between a and b.
  3. The pass applies another device's new step z, which sorts between a and b. The list is now a, z, b, c.
  4. The move's turn comes. The control is still shown, so the move is carried out.
- Reading 1 (the place is an index, 2): new order a, c, z, b. The edit writes `pos` for c, z and b.
- Reading 2 (the place is "before b"): new order a, z, c, b. The edit writes other `pos` values.
- Reading 3 (the target no longer "stands for the same action"): nothing is written.
- Why MINOR: it needs a foreign step line arriving during the drop, and all devices still converge on whichever order was written. It is the concrete case behind carried nitpick 3.
- Fix: say in 3.8 that the place is given as "before step s" or "at the end", and in 0.1 that the move is not carried out when s is no longer a visible step of the task.

---

## NITPICK

1. **The conditional in `Switch` is still dead** (REVIEW21 nitpick 1). Model unchanged. Confirmed again by `tSwitchCondDropped`, with identical state counts in four configs.
2. **The limit's parentheses are still incomplete** (REVIEW21 nitpick 2). Text unchanged. New consequence: row U1 says "its line could then not be read", which includes an own log that is unreadable for a while. The parentheses in the limit and in HARNESS's second clause list only damaged, lost, shrunk, replaced and left out.
3. **"The control it used" when the action used no control** (REVIEW21 nitpick 3). Unchanged in 0.1 and 0.7. STACK now speaks of "every use of a control", which again leaves out a drop, a tap on a card and Enter. See minor 4.
4. **Discard principle against create-task inputs** (REVIEW21 nitpick 4). Unchanged.
5. **HARNESS excludes S3 more widely than SPEC** (REVIEW21 nitpick 5). Unchanged and harmless.
6. **The `[assumed]` paragraph cites wording 1.7 does not have** (REVIEW21 nitpick 6). Unchanged.
7. **The first-take conjunct in `WriteWins` changes nothing for the correct model** (REVIEW21 nitpick 7). Unchanged and harmless.
8. **1.9 "run at once" inside a user action** (REVIEW21 nitpick 8). Unchanged.
9. **A deleted cache shown for up to 30 seconds** (REVIEW21 nitpick 9). Unchanged.
10. **1.9 "the first read pass that reads a log"** (REVIEW21 nitpick 10). Unchanged.
11. **1.10 "is ended by a cache error" against the last step** (REVIEW21 nitpick 11). Unchanged.
12. **0.1 "had to wait" has no stated boundary** (REVIEW21 nitpick 13). SPEC unchanged.
    - STACK's "as the core last described it" gives a working test for every action. It has its own two readings for a tap that lands after the core described the new state and before the interface drew it.
    - The second bullet stands: a Move button that was blue when tapped and is outlined at its turn is still carried out. M4 is safe only through "at the moment of the move".
13. **10.1 does not order "generates the install id" and "stores the path"** (REVIEW21 nitpick 14). Unchanged.
14. **Row U1's exception is narrower than the limit it cites (new).**
    - The row names only "failed in step 6 of 1.12". The limit also has "step 5 failed after the whole line reached the file".
    - Path: the 45→50 edit fails in step 5 with the whole line in the file, so the slot stays at 30→45. The pass that ends the mode applies the line. Later the line is lost and the cache rebuilt. The offer for 30→45 is back.
    - The limit's "From then on S3, U1 …" covers it. Section 6 has a sentence saying its rows "only repeat" the limit; section 7 has none.
15. **10.2's last sentence is now redundant and reads as a restriction (new).** "'Does nothing' here leaves the commit of 0.7 before the action as it is" stands beside the new general sentence in 0.7. "Here" suggests the rule is local.
16. **The action after a commit gets two tests (new).** The commit is "a user action of its own", so the action behind it literally "had to wait for … another action" and 0.1's test applies beside 0.7's. I found no case where the two differ, since a commit cannot change what another control stands for except an Undo's stamp, which both tests name. One sentence saying 0.7's test is 0.1's test would remove the doubt.

---

## Mutation coverage

Configs: the shipped small ones. "T small" means `_untick`, `_switch`, `_twotasks`, `_jumpsR`, `_jumpsD` and the reviewer configs `tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS`. The base models pass all of them.

| Planted bug | Config | Result |
|---|---|---|
| sR1LastLineOnly: an edit needs only the last own line applied, not all | clones / Store / `S3ops` (3 lines) | pass / caught, WriteWins / caught, WriteWins |
| sEditMarksReadNoApply: writing a line advances the read position without applying it | clones, Store | caught, CacheIsFold |
| sOwnTakeSkipsBelowLC: an own line with `(l, c)` below `(L, C)` is not applied | clones, Store | passes with identical state counts; equivalent (R2 keeps an unapplied own line above the cache) |
| sValueTieSignedOnDev2: on one device the same-stamp tie goes to the smaller value (signed byte compare) | clones / Store | caught, CacheIsFold / pass (no same-stamp pair with distinct ids) |
| mLoadCountsFixedTwice: a task with a start time counts twice in the load | Move, 3days | caught, LoadCountsAll |
| mNotOfferedIfDstAlreadyOver: no offer when the next day is already over | Move / 3days | pass / caught, OfferComplete |
| mNotOfferedIfDstBudgetZero: no offer when the next day's budget is 0 | Move, 3days / `M0budget` | **survives** / caught, OfferComplete. Minor 3. |
| mNotOfferedIfSrcBudgetZero: no offer on a day whose budget is 0 | Move, 3days / `M0budget` | **survives** / caught, OfferComplete. Minor 3. |
| mBlueOnlyWhenSingleOffer: blue only when no other task on the day could be offered | Move, 3days | caught, BlueExact |
| uRemoteFillsSlot: a foreign change fills the slot | Undo, 2tasks | caught, UndoFresh |
| uExpireOnlyOneTask: closing or a date change empties one task's slots only | Undo / 2tasks | pass (one task) / caught, ExpireClears |
| uUndoRefusedBackToInit: Undo is refused when `before` is the initial value | Undo, 2tasks | caught, UndoLive |
| uLocalKeepsOfferedSlot: a change made while an Undo is on offer keeps the old slot | Undo, 2tasks | caught, OfferedAfterChange |
| tSegByOther: a segment written by rule 3 carries the other install's id | T small | caught, Exact (`tA`, `tB`, `tD`, `tE2`, `t0N`) and NoOverlap (`_jumpsR`) |
| tSeeSameTaskAlways: rule 3 fires for any run on the same task, whatever the stamps | T small, `_ticks` | caught, EndsAsRuled (`tA`, `tB`, `tD`, `tE2`, `t0N`, `_ticks`) |
| tSeeIgnoresFutureStart: rule 3 is skipped when the other run's `start` is ahead of this clock | T small | caught, OneTimer (`_jumpsR`, `tA`, `tB`, `tD`, `tE2`) |
| tCorrectAtLeastOne: a correction to 0 minutes is taken as 1 | T small | caught, EndsAsRuled or CorrectEndsAtM (all but `_jumpsR`, `_jumpsD`) |
| tStartBlockedByOtherRun: Start is refused while another install's run is known to be on | T small | survives. No T row says a start must be allowed. |
| tSwitchCondDropped: the conditional in `Switch` replaced by its ELSE branch | `_switch`, `_twotasks`, `_jumpsD`, `tJS` | passes with identical state counts; equivalent (nitpick 1) |

- In total 19 planted bugs: 14 caught, 5 pass or survive.
- Of the 5: two are equivalent in the model, one changes only behaviour no row covers, and two are minor 3.
- None repeats a bug from REVIEW3–21 as far as their tables show. The nearest are REVIEW8 "R1 off by one" for `sR1LastLineOnly` and REVIEW6 "m2" for `mNotOfferedIfDstAlreadyOver`.

---

## REVIEW21.md status

| # | Status | Reason |
|---|---|---|
| Minor 1: the commit before a "does nothing" or dropped action | Fixed | 0.7 has the general sentence; 0.1 fixes the order (commit first, test after). Cases A and B each have one outcome. Residues: nitpicks 15 and 16, and minor 2 (a neighbouring case the sentence does not reach). |
| Minor 2: 0.1 carried by no HARNESS layer and no STACK clause | Fixed | Layer 3 generates "actions that had to wait"; STACK says what an interface reports with each use of a control. Residue: step moves (minor 4). |
| Minor 3: U1 and U2 without an exception for failed steps | Fixed | Both rows, the limit and HARNESS layer 4 now carry the exceptions. Residues: minor 1 (U2's wording for steps 2 and 3) and nitpick 14 (U1 names step 6 only). |
| Nitpick 1: dead conditional in `Switch` | Not fixed | Model unchanged. |
| Nitpick 2: the limit's parentheses | Not fixed | Text unchanged. |
| Nitpick 3: "the control it used" without a control | Not fixed | Text unchanged; STACK repeats the gap. |
| Nitpick 4: discard principle against create-task inputs | Not fixed | Text unchanged. |
| Nitpick 5: HARNESS excludes S3 more widely | Not fixed | Unchanged and harmless. |
| Nitpick 6: the `[assumed]` paragraph cites wording 1.7 does not have | Not fixed | Text unchanged. |
| Nitpick 7: the first-take conjunct in `WriteWins` | Not fixed | Model unchanged and harmless. |
| Nitpick 8: 1.9 "run at once" inside a user action | Not fixed | Text unchanged. |
| Nitpick 9: a deleted cache shown for up to 30 seconds | Not fixed | Text unchanged. |
| Nitpick 10: 1.9 "the first read pass that reads a log" | Not fixed | Text unchanged. |
| Nitpick 11: 1.10 "is ended by a cache error" against the last step | Not fixed | Text unchanged. |
| Nitpick 12: U2's "checked" cell | Fixed | "up to the model's write limit" is back, 0.1 is listed, and the model comment no longer says "U2, second part". |
| Nitpick 13: 0.1 "had to wait" has no boundary | Partly | SPEC unchanged. STACK's report rule makes the test apply to every action; the Move blue-to-outlined bullet stands. |
| Nitpick 14: 10.1 order of id and path | Not fixed | Text unchanged. |
| Nitpick 15: 3.10 "nothing is done" against "until the user's next action" | Fixed | "whatever that action does". |

Verdict: 0 blockers, 0 majors, 4 minors, 16 nitpicks
