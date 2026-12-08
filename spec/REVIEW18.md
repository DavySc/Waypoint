# Waypoint spec: eighteenth adversarial review

No blockers, no majors, 3 minors, 13 nitpicks (7 carried over unchanged, 6 new). REVIEW17's major and all four minors are fixed. I found no guarantee row (S, M, T, U) that a scenario breaks outside its stated exceptions, assumptions and known limits. Two of the minors are gaps in rules added this round (1.9 against 1.10, and 3.10 step 2); the third is a model gap found by mutation testing (no property requires that an offered Undo can be taken).

Nothing in `/home/user/erga-spec/` was modified and no trace files were left there. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review18/`:
- `/tmp/claude-0/s/749414063744/scratchpad/review18/base/`: copies of the models and configs, rerun outputs `out-<config>.txt`, the extra timer configs from rounds 13–15 (`tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS`), and my probe configs `PWaypointUndo.cfg` and `PWaypointUndo_2tasks.cfg`
- `/tmp/claude-0/s/749414063744/scratchpad/review18/m/<name>/`: one folder per mutant with its TLC output
- `/tmp/claude-0/s/749414063744/scratchpad/review18/m18a.out`, `/tmp/claude-0/s/749414063744/scratchpad/review18/m18b.out`, `/tmp/claude-0/s/749414063744/scratchpad/review18/m18c.out`: mutation summaries
- `/tmp/claude-0/s/749414063744/scratchpad/review18/scripts/`: `baseall.sh`, `mut.py`, `m18a.py` to `m18d.py`
- `/tmp/claude-0/s/749414063744/scratchpad/review18/runsh/`: a copy of `run.sh` run on a failing config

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
| WaypointUndo_2tasks (new row) | 160,000, pass. Reproduced. |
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
- `WaypointUndo_2tasks.cfg` matches its row: 2 tasks, 2 fields, 2 values, `MaxVer` 2, the same four properties as `WaypointUndo.cfg`.
- `run.sh` on a copy with the failing `WaypointMove_sourceonly` config left only my redirected output in the folder; no `_TTrace_` files. Its comment is true.
- `diff SPEC.before-r17.md SPEC.md` shows exactly the changes the brief names. No `.tla` file is newer than round 16.

---

## BLOCKER

None.

What I tried against the changed rules and the walk list, without finding a break:

- **S3 with the new 1.9 text.** An edit that fails in step 6, then the rebuild: the own-id logs are read before any foreign log, so the own line wins when it is first applied. The same holds when 3.10 step 3 deletes the cache.
- **Folder change there and back, three legs** (A to B, edits, B to A, edits, A to B). Every line ends up in the target folder under the own name or a `.from-` name, the cache is kept, and the own log is caught up after the start.
- **A failed copy, then a retry.** The incomplete copy left in `F` under the own log's name differs from the full log, so the retry adds a `.from-` copy and the repair closes the cut-off line. No line is lost.
- **`F` equal to the folder in use, also in "Folder unavailable" mode.** Nothing happens; the attempts go on.
- **T6 with the new tie-break and with a `run` whose `task` is not a task id.** The other install's rule 3 and this install's rule 2 leave at most one timer.
- **T1, T3, T7 with the snooze change and rule 3 ties.** Every segment lies in `[max(now, E), now]` of its install whatever `x` is.
- **U3 and U4 across the restart of 3.10, and U3 with an invalid raw value.** The restart is now a close, so U4 covers it.
- **Moving a step to its own place when `pos` values have gaps or are equal.** One outcome: no edit.

---

## MAJOR

None.

I looked for a main-path sentence with two readings in each changed rule (1.8, 1.9, 1.10, 1.12 step 2, 1.13, 2.4, 3.3, 3.8, 3.10, 6.3, 6.5, 7.5, 10.1, 10.2, 10.7). The ones I found are edge cases and are under MINOR and NITPICK.

---

## MINOR

**1. A cache error while in "Folder unavailable" mode: 1.9 and 1.10 contradict each other. [read]**

- Rules: 1.9 (new sentences), 1.10 (new clause), 6.3 last paragraph.
- 1.9: "The read pass or edit that met the error ends there, a pass without its last step; the rebuild is a new read pass with its own "now", run at once".
- 1.10: "no read pass runs except the attempts below" and "the mode ends before the pass's last step".
- Scenario: the app is in the mode. An attempt's repair succeeds and its read pass starts; a cache transaction fails on the first line. The pass ends without its last step, so the mode has not ended. The cache is deleted.
- Readings:
  - A: the rebuild runs at once (1.9) and is not an attempt. The mode stays, the banner stays, and 6.3 is not evaluated, until the next attempt 30 seconds later.
  - B: the rebuild runs at once and takes the place of the attempt's pass. The mode ends before its last step and 6.3 is evaluated now.
  - C: no read pass may run (1.10). The app shows an empty cache under the banner for up to 30 seconds, and the next attempt's pass is the rebuild.
- Different logs: a timer runs on a task that another device deleted meanwhile. Under B rule 2 ends it with `x` = now; under A and C the segment is up to 30 seconds longer.
- The same question arises when the cache is found unreadable at a display refresh while in the mode.
- Why MINOR: it needs two faults at once.
- Fix: say in 1.10 that a rebuild met in the mode is run at once as an attempt's read pass, or that it waits for the next attempt.

**2. A source log that fails part-way through the copy of 3.10 step 2. [read]**

- Rules: 3.10 step 2 (new sentence), 1.8 repair.
- Sentences: "If writing a copy fails … what was written to `F` so far, an incomplete copy included, is left there. A log of the current folder that cannot be read is left out".
- The new text settles a failed write. It does not settle a failed read after some bytes were already copied.
- Scenario: the current folder is on a share. The own log reads for 4 KB, then gives an I/O error. `F` has no file of that name.
  - A: "left out" means no file in `F`. The start creates an empty own log.
  - B: the copy is streamed, and the 4 KB already written stay, as the neighbouring sentence says for a failed write. `F` now holds a cut-off own log. The repair appends `\n`, and later edits follow it.
- Result: under B other installs that sync `F` receive the lines of the first 4 KB; under A they do not. The own log's bytes differ (the prefix and a damaged line).
- Why MINOR: a read error in mid-file is rare, and the lines stay in this install's cache either way.
- Fix: "a log that cannot be read to its end is left out: no file, or the partial file, is …", one or the other.

**3. No property requires that an offered Undo can be taken. [TLC]**

- Rules: U2, 7.3, `UndoRestores` in `WaypointUndo.tla`, both Undo rows of section 11.
- `UndoRestores` has the form `Undo(t, f) => …`. If the `Undo` action is never enabled, it holds vacuously.
- Two planted bugs pass both shipped configs with the base state counts (10,440 and 160,000):
  - `uUndoLenDead`: Undo acts only for `place`; for `len` the offer is shown and the tap does nothing.
  - `uUndoNeverActs`: Undo never acts at all.
- The state counts do not drop because every state Undo reaches is also reached by a `Remote` write followed by `Expire`.
- App behaviour of the first bug: the user changes `len` from 30 to 45 and taps "Undo" on the card. SPEC: `len` is 30 and the offer is gone. Mutant: `len` stays 45 and the offer stays. U2 ("Undo restores exactly the value before that change … and is then no longer on offer") is false for it.
- Probe: I added `UndoLive == \A t, f : (Offered(t, f) /\ ver[t][f] < MaxVer) => ENABLED Undo(t, f)` as an invariant. The base model passes it in both configs with unchanged counts; `uUndoLenDead` fails it in both.
- `WaypointMove` has `OfferComplete` for exactly this reason; the Undo model has no counterpart.
- Why MINOR and not NITPICK: I was unsure. Earlier rounds treated "an action is refused" survivors in the timer model as outside every T row. U2, unlike those, says what Undo does, so I took the more severe class.
- Fix: ship the invariant above in both Undo configs.

---

## NITPICK

1. **The conditional in `Switch` is still dead** (REVIEW17 nitpick 1). Model unchanged. The `ELSE` branch itself is live: replacing it by `Wall(d)` fails `NoOverlap` in `_jumpsS`.
2. **The limit's parentheses are still incomplete** (REVIEW17 nitpick 2). Text unchanged.
3. **"The control it used" when the action used no control** (REVIEW17 nitpick 3). Unchanged.
4. **Discard principle against create-task inputs** (REVIEW17 nitpick 4). Unchanged.
5. **HARNESS excludes S3 more widely than SPEC** (REVIEW17 nitpick 5). Unchanged and harmless.
6. **The `[assumed]` paragraph cites wording 1.7 does not have** (REVIEW17 nitpick 6). Unchanged.
7. **The first-take conjunct in `WriteWins` changes nothing for the correct model** (REVIEW17 nitpick 10). Unchanged and harmless.
8. **2.4: a `run` whose `task` is not a task id.** "one that is not the id of a visible task falls under 6.3". Rule 1 of 6.3 reads "Its task's `done` is not null (whether or not the task is visible)". For `task` = `"foo"` with a stray write `("foo", "done", 5)` in the cache: section 2 says items with other ids are "never used", so rule 2 ends the timer at now; a literal reading of rule 1 ends it at 5. The same string gives 6.5 no `len` for `T`. Only a foreign writer can produce such a `run`.
9. **3.10 step 1: "If `F` is the folder in use".** Not said how the two are compared. The same directory under another spelling (`C:\Sync` and `c:\sync\`) is "another folder" by string and the same by identity. The difference is only a restart: every copy is skipped as identical.
10. **10.1 covers "an install id and no folder path" and not the reverse.** A start that finds a folder path and no install id: a first run that "uses the default folder", or a new id on the stored folder? It needs damaged app-private storage.
11. **1.9: an error in the 6.3 edit of the rebuilding pass.** One sentence says an error "met by an edit made in the last step of a pass" is followed by a rebuild; the next says an error "in the read pass that rebuilds it" exits the app. 1.8 makes the last step part of the pass, so a careful reader exits. Also "run at once" for an error met inside a user action sits beside 0.1's "none starts while another is in progress".
12. **The timer model gives a local tick two stamps.** `SetDone` stamps `done` with `ck + 1` and `run` off with `ck + 2`; in 1.12 the tick, the segment and `run = null` are one edit with one stamp. With one stamp (`tTickOneStamp`) every config I ran still passes, so it is harmless and undeclared.
13. **`run.sh` never removes its `-metadir`.** Each run leaves a `waypoint-tlc-<pid>` folder under `$TMPDIR` or `/tmp`.

---

## Mutation coverage

Configs: the shipped small ones; the round 13–15 timer configs (`tA`, `tB`, `tD`, `tE2`: 2 installs, second clock 2 ahead; `t0N`: equal clocks; `tJ1`, `tJS`: one install with jumping clocks). The base models pass all of them. "T small" below means `_untick`, `_switch`, `_ticks`, `_twotasks`, `_jumpsR`, `_jumpsD`, `tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS`.

| Planted bug | Config | Result |
|---|---|---|
| sOwnTornStops: reading the own log stops at its first damaged line | Store, clones | caught, Converges |
| sOwnFirstTie: on equal `(l, c)` an own line replaces another id's entry | Store / clones | caught, CacheIsFold / pass (equivalent there: one id) |
| sRestampOnCatchup: an own line applied for the first time after a crash gets the current clock as `l` | Store, clones | caught, CacheIsFold |
| sCSkipOtherField: `C + 1` is skipped when the greatest entry is on another field | Store / clones | caught, StampFresh / pass (one field) |
| mBlueEmptyDest: blue whenever the next day has no load | Move / 3days | pass (cannot differ with budgets 2 and 3) / caught, BlueExact |
| mBudgetWrap: the last day uses the first day's budget | Move, 3days | caught, LoadCountsAll |
| mPlaceUnticks: putting a task somewhere un-ticks it | Move, 3days | survives. No M row covers `Place`; M2's "done untouched" is about Move only. |
| mMoveNeedsTwo: a task is offered only if another task is on its day | Move / 3days | pass (one task cannot overfill budget 2) / caught, OfferComplete |
| uExpireFirstTask: closing the app empties the slots of one task only | Undo / 2tasks | pass (one task) / caught, ExpireClears |
| uUndoBumpsAllTasks: Undo re-stamps that field on every task | Undo / 2tasks | pass / caught, UndoRestores |
| uRemoteRestampsOther: a remote write on one task re-stamps the other task's slot | Undo / 2tasks | pass / caught, UndoFresh |
| uOfferAnyTaskSlot: the offer test accepts a matching slot of any task | Undo / 2tasks | pass / caught, UndoFresh |
| uLocalClearsOtherTask: a change on one task empties the other task's slot of that field | Undo / 2tasks | survives (2tasks: 90,000 states against 160,000). It contradicts 7.2 ("Nothing else is tested"), but no U row covers it: U3 speaks only of "right after" the change. |
| uUndoLenDead: Undo acts only for `place` | Undo, 2tasks | **survives**, base state counts (minor 3) |
| uUndoNeverActs: Undo never acts | Undo, 2tasks | **survives**, base state counts (minor 3) |
| tR3SkipFuture: rule 3 skipped when the other run starts in this device's future | T small | caught, OneTimer (`_ticks`, `_jumpsR`, `tA`, `tB`, `tD`, `tE2`) |
| tMinSeg2: a segment shorter than two units is not written | T small | caught, Exact (all configs without jumps); passes the jump configs, where T4 is not claimed |
| tR3NotSameTask: rule 3 skipped when both runs are on the same task | T small | caught, OneTimer (`_ticks`, `_jumpsR`, `tA`, `tB`, `tD`, `tE2`, `t0N`) |
| tEIgnoresFuture: `E` ignores segments that end after the device's now | T small | caught, NoOverlap (`_jumpsR`, `_jumpsD`, `tJ1`, `tJS`); passes without jumps, as it should |
| tR1StaleStamp: rule 1 ignores a tick whose stamp is below the run's stamp | T small | caught, RunningNotDone (`_ticks`, `_jumpsD`, `tA`, `tD`, `tE2`) |
| tStartStampLow: a start is stamped one below the fresh stamp | T small | caught, OneTimer (`_ticks`, `_jumpsR`, `tA`, `tB`, `tD`, `tE2`, `t0N`) |
| tSwitchElseNoE: a switch that wrote no segment starts at now, without `E` | `_jumpsS`, `tJS` / other T small | caught, NoOverlap / pass |
| tCorrectKeepsRun: a correction to 0 minutes is refused | T small | survives. No T row requires a correction to be accepted (same family as REVIEW8–10 survivors). |
| tTickOneStamp: a local tick and its `run = null` share one stamp | T small | passes. Not a bug: it is what 1.12 says (nitpick 12). |

In total 24 planted changes: 18 caught, 5 survive, 1 is a conformance variant. Two survivors are findings (minor 3). The other three change only behaviour no guarantee row covers.

The three REVIEW17 survivors, rerun on the shipped `WaypointUndo_2tasks.cfg` and not counted above:

| Planted bug | Config | Result |
|---|---|---|
| uSlotPerField (REVIEW17) | 2tasks | caught, UndoFresh |
| uUndoAllTasks (REVIEW17) | 2tasks | caught, UndoRestores |
| uUndoAnySlot (REVIEW17) | 2tasks | caught, UndoRestores (rewritten with a guard; the REVIEW17 text raised a TLC evaluation error here) |

---

## REVIEW17.md status

| # | Status | Reason |
|---|---|---|
| Major 1: a tap on the card's "Undo" control opens the task view | Fixed | 10.7 now excepts "one of its controls (the tick control, the timer control, the "Undo" control of 7.5)". Both scenarios have one outcome: the Undo is made and no task view opens. |
| Minor 1: a tap on "· guess" | Fixed | 10.7 now excepts only "the text of a tappable note (8.4)". The tap on "guess" opens the task view. |
| Minor 2: "restart the app" and memory-only state | Fixed | 3.10 step 3: "it closes (so 7.4 and 0.7 apply as for any closing) and starts again (1.8)". Slots and dirty create inputs are gone. A failed forget of `pos` is also defined now. |
| Minor 3: `WaypointUndo` has one task | Fixed | `WaypointUndo_2tasks.cfg` is shipped and in the table; 160,000 states reproduced; all three REVIEW17 mutants are caught by it. A different gap of the same model is minor 3 here. |
| Minor 4: the timer model never delivers an older `run` after a newer one | Fixed by declaration | The model is unchanged. The bullet now says `run` values arrive "in the order they were written, with gaps" and that an older value read after a newer one "is not in the model". Both statements match `See`. |
| Nitpick 1: dead conditional in `Switch` | Not fixed | Model unchanged (nitpick 1). |
| Nitpick 2: the limit's parentheses incomplete | Not fixed | Text unchanged (nitpick 2). |
| Nitpick 3: "the control it used" without a control | Not fixed | Text unchanged (nitpick 3). |
| Nitpick 4: discard principle against create-task inputs | Not fixed | Text unchanged (nitpick 4). |
| Nitpick 5: HARNESS excludes S3 more widely than SPEC | Not fixed | Unchanged and harmless (nitpick 5). |
| Nitpick 6: the `[assumed]` paragraph cites wording 1.7 does not have | Not fixed | Text unchanged (nitpick 6). |
| Nitpick 7: 10.2 lists "Task view: opened from a card" among the views | Fixed | The clause is removed. |
| Nitpick 8: "as if the user had closed each" said twice | Fixed | The first occurrence is removed; the closing sentence of the paragraph covers it. |
| Nitpick 9: TLC trace dumps in the spec folder | Fixed | The files are gone. `run.sh` passes `-noGenerateSpecTE` and a `-metadir` outside the folder; a failing run on a copy left nothing behind (but see nitpick 13). |
| Nitpick 10: the new conjunct in `WriteWins` changes nothing | Not fixed | Model unchanged and harmless (nitpick 7). |

Verdict: 0 blockers, 0 majors, 3 minors, 13 nitpicks
