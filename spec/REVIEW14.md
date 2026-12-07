# Waypoint spec: fourteenth adversarial review

No blockers, no majors, 4 minors, 7 nitpicks. All five REVIEW13 minors are fixed as asked. Three of the four new minors are leftovers of those fixes (the cache rollback now named in one limit only, and two gaps around the new 10.2 navigation sentence); the fourth is an older gap that the navigation rule and HARNESS layer 3 make matter. I found no guarantee row (S, M, T, U) that a scenario breaks outside its stated exceptions, apart from the wording problem in minor 1.

Nothing in `/home/user/erga-spec/` was modified. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review14/`: `base/` (copies, rerun outputs, `summary.txt`), `cfgs/` (my timer configs), `m/<name>/` (one folder per mutant with TLC output), `scripts/` (`mut.py`, `m1.py`, `m2.py`, `m3.py`, `run.sh`).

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
| WaypointUndo | 10,440, pass, on the changed model. Reproduced. |
| WaypointTimer_untick | 51,059, pass. Reproduced. |
| WaypointTimer_switch | 190,178, pass. Reproduced. |
| WaypointTimer_ticks | 1,305,239, pass. Reproduced. |
| WaypointTimer_twotasks | 29,915, pass. Reproduced. |
| WaypointTimer_jumpsS | 3,743,211, pass. Reproduced. |
| WaypointTimer_jumpsR | 34,209, pass. Reproduced. |
| WaypointTimer_jumpsD | 613,341, pass. Reproduced. |
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Constants and property lists in each `.cfg` match the table, including the `_3dev` row, which now lists T4b. |

- TLC reports version 2026.12.06, as section 11 says.
- Every "checked" row has its property in at least one `.cfg`.
- `WaypointTimer.tla` is byte-identical to the round 13 copy; only `WaypointUndo.tla` changed (two conjuncts in `UndoRestores`).

---

## BLOCKER

None.

What I tried against the changed rules:

- **Limit on lost own lines.** I walked a restore of app-private storage in three layouts:
  - Own log in a shared folder outside app storage: the startup pass re-reads everything from the older `pos`, and nothing is lost.
  - Own log in the default folder, so it rolls back too: inside the limit.
  - Folder path rolled back to an earlier folder: inside the limit's main clause.
- **T7 exclusion "for a task that install has timed".** I looked for inflation of a task the affected install never timed (lost stop, lost switch, a revived run ending another install's timer by rule 3). Every inflated segment is written by the affected install on a task it timed; other installs' timers are only cut short, which T4 allows.
- **S, M, U rows after a rollback.** Only S1 and S2 have a wording problem (minor 1).

---

## MAJOR

None.

---

## MINOR

**1. The cache rollback was added to one limit only; S1, S2, 1.7 and two other limits still say a line leaves the cache only by a rebuild. [read]**

- Rules: rows S1, S2; 1.7 last sentence; section 1 limits on lost own lines and on logs that disappear; section 6 limit on a cache rebuild; HARNESS layer 4.
- The round 13 fix made SPEC name a new event: the cache "put back to an older state (app data restored from a backup)". Four other places still exclude it:
  - 1.7: "Nothing ever takes a line out of the cache except deleting the whole cache (1.9)."
  - S1: "the lines read since it was last empty".
  - S2: "every line the install has read since its cache was last empty".
  - Limit on vanished logs: lines "stay in this install's cache until the cache is rebuilt".
- Scenario:
  1. Monday: B's app data is backed up. B's own log is in a shared folder outside app storage.
  2. Tuesday: B reads a line of A with `l` = Wednesday noon (A's clock is ahead). B's `L` is now Wednesday noon.
  3. A's log vanishes from B's folder.
  4. B's app data is restored from Monday's backup. The cache was never empty in between, and no rebuild happens.
  5. B's `L` is its own greatest stamp, below a line it "has read since its cache was last empty". S2 is false as written. So is S1: the cache lacks a line read since it was last empty.
- The lost-own-lines limit does not cover this: B lost no own line, and that limit disclaims only S3 and T1–T7.
- Why MINOR and not BLOCKER: I considered BLOCKER, because two rows are literally false. I took MINOR for these reasons:
  - It needs two faults (a restore and a vanished foreign log).
  - The substance is the already documented limit on vanished logs.
  - No install diverges beyond what that limit says.
  - HARNESS states that the simulator never rolls a cache back, so no check can fail.
  - It is the same wording class as REVIEW13 minor 3.
- Fix: say "rebuilt or put back to an older state" in 1.7 and the two limits, and word S1 and S2 as "the lines its cache has taken in" or exclude a restored cache.

**2. The new 10.2 sentence does not say what opening or closing a task view does to an open panel or opened note. [read]**

- Rules: 10.2 (new sentence), 0.7, 8.5, 10.7; HARNESS layer 3.
- Sentence: "Going to another day or another view closes the task view, the panel and an opened note, as if the user had closed each."
- 10.2's own list of views includes "Task view: opened from a card". 0.7 calls the task view a view ("closing a view").
- Two readings:
  - Reading A: opening a task view is "going to another view". It closes the panel and an opened note (and, read literally, the task view itself).
  - Reading B: only the three "go to" controls (Day view, To-do view, Settings) count. The opened note and the panel stay.
- Scenario: the user opens the note on a card ("Use 45 min" / "Keep 30 min"), then opens that card's task view, then closes it. Under A the note is closed; under B it is still open. Under B a further question is open: whether the task view shows the opened note at all, since 10.7's list of what the task view shows does not include it.
- HARNESS layer 3 generates exactly "opening and closing a task view, the panel and a note" and compares all visible state, so the reference model and the core must each pick.
- The same sentence leaves a smaller case: pressing "Today" while today is shown, or the Day view control while in the Day view. "Another" resolves it (nothing closes); see nitpick 6.

**3. Which day the Day view shows when the user comes back from the To-do view or Settings is not said. [read]**

- Rules: 10.1, 10.2, 0.7.
- 10.1 fixes the day only at start ("opens the Day view on today"). 10.2 gives a control "to go to the Day view" and no day. 0.7 says Enter in a create input "creates the task on the day shown at that moment".
- Scenario: the user goes to Tuesday with "next day", opens the To-do view, goes back to the Day view, types "Call Ana" in the Morning input and presses Enter.
  - Reading A (the day last shown): `place.day` is Tuesday.
  - Reading B (as at start): `place.day` is today.
  - The two give different log lines for the same taps.
- Why MINOR and not MAJOR: I considered MAJOR, since this is a main path. I took MINOR because the literal default settles it: only three controls and a start change the day, so nothing else does, which is reading A. One sentence in 10.2 would close it. HARNESS layer 3 now drives this path.

**4. Whether more than one note can be open at once is not said. [read]**

- Rules: 8.5, 10.2; HARNESS layer 3.
- 8.5: "Tapping the note opens it." 10.2 speaks of "an opened note" in the singular. A day or To-do list routinely shows several cards with tappable notes.
- Scenario: the user taps the note on card X, then the note on card Y.
  - Reading A: both are open.
  - Reading B: opening Y's closes X's.
  - Visible state differs.
- It can reach the log: N is "the `U` shown when the note was opened". Under A, X's note can stay open with an old N while the user works on Y. Under B it was closed and would reopen with the current `U`.
- Not raised in earlier reviews. Contained, since each reading is deterministic once chosen.

---

## NITPICK

1. **The conditional in `Switch` is still dead** (REVIEW13 nitpick 1). `WaypointTimer.tla` is unchanged.
2. **The limit's parentheses are still incomplete** (REVIEW13 nitpick 2). The main clause covers the omitted ways.
3. **"The control it used" when the action used no control** (REVIEW13 nitpick 3). Unchanged.
4. **Discard principle against create-task inputs** (REVIEW13 nitpick 4). Unchanged.
5. **HARNESS excludes S3 more widely than SPEC** (REVIEW13 nitpick 7). Unchanged and harmless.
6. **"Another day or another view" at the edges.** Not said whether "Today" on today, the Day view control in the Day view, or "previous day" on 1970-01-01 are disabled or do nothing. "Another" means they close nothing either way.
7. **"Restored app data" sits in two places.** The [assumed] paragraph files it under two devices sharing an id; the limit now files "app data restored from a backup" under lost own lines. A restore onto the same device is the second; a reader has to work that out.

---

## Mutation coverage

Configs: the shipped small ones, the four from round 13 (`tA`, `tB`, `tD`, `tJ1`), and three of mine. The base model passes all of them.

- `tJS`: 1 install, jumps, 2 tasks, time 0–1, 3 starts or switches; 898,314 states.
- `t0N`: 2 installs, clocks agree, 1 task, time 0–2, 1 start each, with `NoDoubleCount`; 11,394 states.
- `tAB`: `tA` with the first clock 2 ahead; 103,195 states.

| Planted bug | Config | Result |
|---|---|---|
| sR counter `c` stops rising at 1 | Store, clones | caught, StampFresh |
| sL1 stamp is `(L + 1, 0)` instead of `(L, C + 1)` when the clock is behind | Store, clones | survives (no S row; the stamp is still fresh; only the bytes of 1.12 step 3 differ) |
| sClamp a foreign line with `l` ahead of the reader's clock is stored with `l` cut to the clock | Store, clones | caught, CacheIsFold |
| sRefuse no edit while the clock is behind `L` | Store, clones | survives (no S row says an edit must go through) |
| mBulk Move also moves other offered tasks of the same length | Move, 3days | caught, OfferSound |
| mDstFixed blue destination test leaves out tasks with a start time | Move, 3days | caught, BlueExact |
| mMin2 tasks of length 1 are not offered | Move, 3days | caught, OfferComplete |
| mTickTodo ticking a task puts it on the To-do list | Move, 3days | survives (no M row speaks about ticking) |
| mLenClearsStart changing a length clears the start time | Move, 3days | survives (no M row speaks about a length change) |
| uP2again Undo re-stamps the task's other fields (REVIEW13 survivor) | Undo | caught, UndoRestores |
| uSlotOther Undo empties the other field's slot | Undo | caught, UndoRestores |
| uTwice Undo raises the stamp by two (the field is written twice) | Undo | caught, UndoRestores |
| uRemoteEmpties a remote write empties that field's slot | Undo | passes; equivalent (the offer is gone either way) |
| uRemoteOther a remote write empties the task's other slot too | Undo | survives (no U row says an offer for another field stays; 7.2 only) |
| uLocalOther a local `place` change empties the `len` slot | Undo | survives (no U row; same class as REVIEW7 `ua`) |
| tR3m1 rule 3 ends one unit before the other run's start | tA, tB, t0N / _jumpsR | caught, EndsAsRuled / pass (T2b not claimed with jumps) |
| tSwNoE a switch that writes no segment starts the new run at now, without `E` | tJS / _switch, _twotasks | caught, NoOverlap / pass (equivalent without jumps) |
| tClamp end computed as `min(max(start, x), now)` | tA, tB, tJ1, tJS, _untick, _jumpsR | passes; equivalent (no segment is written when they differ) |
| tR3early rule 3 ends at now when the other run started before this one | tA, tB, t0N / _jumpsR | caught, EndsAsRuled / pass (T2b not claimed with jumps) |
| tSegBack a segment starts at the end of the install's last segment, not at `run.start` | _untick, _twotasks, tA / tJ1 | caught, Exact / pass (T4 not claimed with jumps) |
| tR1asym rule 1 fires only for a tick made by an install with a greater id | tA, tD, _ticks | caught, RunningNotDone |
| tTickEarly a local tick ends the timer one unit before now | _untick, _twotasks, tA / tJ1 | caught, EndsAsRuled / pass (T2b not claimed with jumps) |
| tStartMin a start after an earlier segment begins one unit after its end | _untick, _twotasks / tJ1 | caught, Exact / pass (T4 not claimed with jumps) |
| tR3late rule 3 also fires when the other run started later, whatever the stamps | t0N, tAB / tA, tB, _jumpsR | caught, EndsAsRuled / pass (with the second clock ahead the case cannot arise) |
| tCorrNow a correction to 0 minutes records one unit | _untick, _twotasks, tA / tJ1 | caught, EndsAsRuled / caught, CorrectEndsAtM |

In total 25 planted bugs; 23 are new, two repeat earlier ones on purpose (`uP2again` to verify the round 13 fix, `uLocalOther` as a control).

- No survivor changes behaviour that a guarantee row speaks about.
- The two new conjuncts of `UndoRestores` are live: `uP2again` and `uTwice` fail on `ver'`, `uSlotOther` on `slot'`.
- `tR3late` passes `tA` and `tB` but is caught with the first clock ahead (`tAB`) and with equal clocks (`t0N`), so the shipped `_skewB` and `_noskew` cover it; I did not rerun those.

---

## REVIEW13.md status

| # | Status | Reason |
|---|---|---|
| Minor 1: "Measured minutes are not inflated" false; T7 disclaimed per install | Fixed | The sentence is replaced by a true one: overlap "is counted once (6.4), but a timer whose stop was lost runs on and can record time in which no timer ran". T7 is disclaimed "for a task that install has timed" in the limit, in the paragraph under the T table and in HARNESS layer 4. The round 13 scenario (120 measured minutes for X) is inside. I found no inflated task outside that scope. |
| Minor 2: a cache put back to an older copy is not named by the limit | Fixed, with a leftover | The limit now reads "once its cache is rebuilt or put back to an older state (app data restored from a backup)". HARNESS says the simulator does not do this. Leftover: the other places that say "rebuilt" or "last empty" (minor 1 here). |
| Minor 3: S2 "every line the install has read" | Fixed | Now "since its cache was last empty". The round 13 scenario (delete the cache with a foreign log missing) no longer breaks the row. The rollback variant is minor 1 here. |
| Minor 4: open panel, task view or note under navigation | Fixed, with leftovers | 10.2: going to another day or view closes all three "as if the user had closed each". The Monday/Tuesday scenario now has one outcome (the panel closes; no Move line). A dirty create-step input is discarded and a dirty edit field is committed first, consistent with 0.7. Leftovers: minors 2, 3 and 4 here. |
| Minor 5: U2 "touches no other field" checked for values only | Fixed | `UndoRestores` now fixes `ver'` and `slot'` as well. The round 13 mutant is caught, and so are two new ones. State count unchanged at 10,440. |
| Nitpick 1: dead conditional in `Switch` | Not fixed | Timer model unchanged (nitpick 1). |
| Nitpick 2: the limit's parentheses incomplete | Not fixed | Text unchanged (nitpick 2). |
| Nitpick 3: "the control it used" without a control | Not fixed | Text unchanged (nitpick 3). |
| Nitpick 4: discard principle against create-task inputs | Not fixed | Text unchanged (nitpick 4). |
| Nitpick 5: HARNESS "fake folder made to fail at step 2, 3 or 5" | Fixed | Layer 3 now says how each stop is produced. The planted line (`c` = 2^53 − 1, `l` ahead of the clock) is valid under 1.3(e) and does make step 3 refuse. |
| Nitpick 6: `_3dev` row omits T4b | Fixed | The row lists T4b; the `.cfg` has `PlainExact`. |
| Nitpick 7: HARNESS excludes S3 more widely than SPEC | Not fixed | Unchanged and harmless (nitpick 5). |

Verdict: 0 blockers, 0 majors, 4 minors, 7 nitpicks
