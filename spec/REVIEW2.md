# Adversarial review of the Erga spec (second pass)

Nothing in `/home/user/erga-spec` was touched. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review2/` (one folder per mutation, e.g. `s8/`, `t1/`, `x1/`; TLC output under `meta/`).

Each finding is marked **[TLC]** (I ran it) or **[read]** (concluded by reading).

## Reproduction of "What was run" (SPEC §8)

| Row | My result |
|---|---|
| ErgaSync | 792,041 distinct states, pass. Reproduced. |
| ErgaSync_3dev | 57,512, pass. Reproduced. |
| ErgaSync_wallclock | S2 fails. Reproduced. |
| ErgaMove | 27,000, pass. Reproduced. |
| ErgaMove_sourceonly | M4 fails. Reproduced. |
| ErgaUndo | Did not finish in 300 s (6.67M distinct at cut-off). One task gives 2,809 states, and 2,809² = 7,890,481, so the figure is consistent. |
| ErgaTimer | Did not finish in 300 s (12.38M distinct, 2.43M on queue at cut-off). The 13,555,659 figure is neither confirmed nor contradicted. |
| skewB, noskew, onetask | PENDING, not attempted. |

§8 says "release 1.8.0"; the jar provided reports `TLC2 Version 2026.12.06.053005`.

---

## A. Breaks a stated guarantee

**A1. Copied or restored app data still gives two writers of one log; the [assumed] paragraph is false. [read]**
- Where: SPEC 1.5–1.7 and the [assumed] text after the S table.
- Rule 1.6 only compares the file length with `written`. If app-private data is cloned (phone migration, Android auto-backup, PC image) after the log has synced, both copies see length = `written`, keep the id, and both append.
- The same happens when a backup restores app data and the shared folder together: `written` matches the shorter file, the install appends, and its recomputed `(L, C)` reissues stamps already used with different content.
- Consequence: S2, S3 and S6 fail. A reader that already applied the old record ignores the new one with the same stamp, so installs diverge for good.
- 1.4 detects only a file that got shorter, not one with the same or greater length and different bytes.
- ErgaSync has no id change, no `written`, no truncation and no second writer, so nothing here is checked.

**A2. A crash between the log append and the cache update can make an install reuse a stamp. [TLC]**
- Where: SPEC 1.3, 1.5, 1.8. The order of append, flush, saving `written` and updating the cache is not specified, nor whether an install reads its own file at startup.
- Scenario: append and `written` are saved, the cache is not, the app dies. On restart `(L, C)` is "recomputed from the cache", which lacks the last own record. If the clock is not above `L` (a foreign future-clock record, or a clock stepped back), the next stamp equals the last one.
- Evidence: folder `s8/` adds an action "append, then restart without having applied the record". `UniqueStamps` is violated in 3 states (two identical `(0, 1)` stamps in one log).
- By 1.4 that second line is bad, so every other install stops reading that file permanently.
- If `written` was not saved instead, 1.6 discards the id. That is safe, but every such crash orphans a log file and silently drops a running timer (the `run` item is keyed by the old id).

**A3. A bad line in the middle of a file makes installs diverge permanently; S6 is then false. [read]**
- Where: SPEC 1.4.
- Files are append-only, so a CRC failure or a non-increasing `(l, c)` never repairs itself. Readers ignore everything after it forever, while the writer keeps showing its own later edits until its next cache rebuild, when they vanish for it too.
- "Exactly these members" in 1.2 means a newer app version that adds a JSON member makes every older install stop reading that file.
- The only response is a warning with no recovery rule. ErgaSync's `Receive` never fails, so `Converges` says nothing about this.

**A4. Multi-record actions are not atomic, which breaks T1, T3 and T5 after a crash. [read]**
- Where: SPEC 6.2 ("write a segment; then write `run = null`"), Tick (done + segment + run), against `End` in ErgaTimer.tla, which is one atomic step.
- Crash after the segment but before `run = null`: the timer is still running on restart, and its eventual end writes a second segment with the same start. T3 is false.
- Crash after `done` but before `run = null`: the install times a task it knows is done. T1 is false, and no rule re-checks at startup, because "Done elsewhere" fires only on foreign records.
- The order of the records in Tick is not specified at all.

**A5. T3 needs a monotonic clock between timers, not only "while its timer runs". [read]**
- Where: the [assumed] paragraph in §6; `Wall(d) == now + Skew[d]` is constant in the model.
- Timer 10:00–10:30, then network time correction steps the clock back 20 minutes, then a new timer starts at 10:10: two overlapping segments from one install, and the earlier one ends in the install's future (T2). The stated assumption is not violated.
- A jump back that lands after the start is also not covered by the assumption's two cases.

**A6. Deleting the timed task on the same install does not end the timer. [read]**
- Where: SPEC 6.2 says a timer ends in "exactly these ways"; local delete is not one of them (only a foreign `deleted` record is).
- The timer keeps running on an invisible task with no way to stop it in the UI. SPEC admits deletion is not in the model, but T1 is tagged "checked" without that caveat.

**A7. A cache rebuild, or a batch containing tick then un-tick, kills a live timer and can erase all its time. [read]**
- Where: SPEC 1.4 (rebuild from all files) with 6.2 "Done elsewhere" and "Newer timer", which fire "after applying a foreign record".
- During a rebuild, an old foreign `done` record for the timed task is applied before the later un-tick. The cache briefly says done, so the timer ends with `e` clamped to `run.start`: zero length, nothing recorded.
- Likewise a foreign `run` start that was already stopped: a sequential reader always applies the "on" record first and kills the local timer. The model's `See` may skip it; a real reader cannot.
- Mutation `t7` (any foreign "on" run ends mine, regardless of stamps): all invariants pass **[TLC]**. No property says the newest timer survives.

**A8. The union rule under-counts under clock skew even when use is strictly sequential. [TLC]**
- Where: SPEC 6.4 and T4/T7; `Measured` in ErgaTimer.tla.
- Evidence: folder `x1/`, config `v2` (Skew `<<1, 0>>`), added invariant "no timer running and nothing taken off ⇒ Measured ≥ real". Violated in 7 states: install 1 times real [0, 1), install 2 times real [1, 2), both segments read [1, 2), measured = 1, real = 2.
- The same invariant passes with zero skew (`v3`).
- Over-counting under skew is also real: `NoDoubleCount` fails under Skew `<<0, 2>>` (config `e4`). SPEC does restrict T7 to agreeing clocks.
- T4's "nothing is invented, whatever the other device's clock says" is per install only and reads as more than that.
- With a clock that is behind, "Newer timer" can also clamp the older timer to its own start and erase it entirely (B clock 1 h behind starts after reading A's run: `e = clamp(9:30, [10:00, now]) = 10:00`).

**A9. M4 ("after a blue move, neither day is over") holds only on one device with a fresh panel. [read]**
- Where: SPEC 4.4, 4.6; ErgaMove is single-device and atomic.
- Two installs each make a blue move of a different task into D + 1, or sync changes D + 1 while the panel is open: D + 1 ends up over.
- SPEC does not say the offer is re-evaluated at tap time. Without that, M2 also fails (the task was ticked elsewhere meanwhile).

---

## B. Unchecked claims, vacuous properties, bounds

**B1. T3 (`NoOverlap`) is vacuous in three of the four timer configs. [TLC]**
- With `MaxStarts = 1` an install writes at most one segment and never starts again.
- Added invariants `OneSegEach` and `NeverRestart` hold (folder `x1/`, config `v1`).
- T3 is exercised only in `ErgaTimer_onetask`, which is PENDING. The only passing row in §8 does not check T3.
- My reduced run with 2 starts (1 task, MaxDone = 1) passes: 6,048,070 states.

**B2. T4 (`Exact`) is close to an accounting identity; "nothing is lost in purely local use" is not checked. [TLC]**
- `lost` is defined as whatever was not recorded, so `Rec + lost = truth` holds for any end time in `[start, now]`.
- Mutations that pass every invariant, with and without skew:
  - `t1`: Stop ends one unit early (loses local time).
  - `t11`: "Newer timer" ends at now instead of the other start.
  - `t12`: "Done elsewhere" ends at now instead of the done time.
- So the end times chosen in 6.2 are unconstrained by any property except the clamp (removing the clamp is caught by `SegsSane`, mutations `t2`, `t3`).

**B3. T5 (`RunPublished`) holds by construction. [read + TLC]**
- `run` and `hist` are always written in the same atomic step. Only deleting the `hist` update breaks it (`t14`). The real risk is A4.

**B4. Undo: no property says Undo is ever offered. [TLC]**
- `u1` (`Offered == FALSE`) and `u2` (a local change never fills the slot): all pass.
- `u6` (slots survive close and date change, i.e. rule 5.4 ignored): passes; 5.4 has no checked consequence.
- `u5` (Undo leaves the slot set): passes, harmless.
- The second task adds nothing: the state count is exactly the square of the one-task count.
- U1 and U2 themselves bite: testing by value instead of stamp (`u4`), Undo refilling the slot (`u7`), and Undo touching another field (`u3`) are all caught.

**B5. Move: no property says anything is offered or blue; load definition is not pinned. [TLC]**
- `m5` (never blue), `m6` (never offered), `m7` (load ignores done tasks, against 4.1): all pass.
- `BlueIsSafe` still restates `Blue`, and `MoveHelps` follows from `min > 0`.
- Bounds: only "destination budget larger than source" (2, 3) is shipped. I ran (3, 1) and (2, 0): both pass.
- Not modelled: 4.5 ordering, the `at` and `start: null` part of 4.6, the "own run" condition of 4.3.

**B6. Timer model stamps are a private counter, not the 1.8 stamp. [read]**
- `ck` is unrelated to `Wall`. With real stamps the device whose clock is ahead always wins "newer". SPEC lists this as a known limit; the model does not exhibit it.
- Three installs are in no shipped config. My tiny run (3 installs, 1 task, MaxT = 1, no done-changes) passes T6: 1,821,903 states.

**B7. Sync model leaves out everything 1.4–1.7 is about. [read]**
- No id change, no `written`, no bad line, no lost read position, no folder being unavailable.
- A missing file counts as length 0, so an unmounted or not-yet-synced folder at startup re-rolls the id each time.
- The S invariants themselves are sound for what is modelled: seven mutations, six caught (`s1`–`s3`, `s5`–`s7`). `s4` (clock recomputed from the cache, as the prose says) passes, so prose and model agree there.

**B8. The far-future clock limit is understated. [read]**
- Once the future record has synced, every install's `L` is pinned, and all ordering between unsynced installs is by the counter `c` (who made more edits) until real time catches up.
- "Usually" sampling by `done` descending is also pinned to the future device's ticks. There is no cap or rejection rule, and nothing defines `C + 1` at the 64-bit limit.

---

## C. SPEC.md against the models

1. M2 says "nothing else changes"; 4.6 changes `at` and clears `start`.
2. T1 is "checked" although deletion, a visibility condition of 6.1, is not in the model.
3. S6 is "checked" under a fairness assumption that 1.4 can void (A3).
4. T6 counts `run` fields: a removed or re-rolled install's `run` stays non-null forever, so the literal statement is false for it.
5. The ErgaTimer header says "the newest start wins"; SPEC says stamps decide.

---

## D. Implementability: ambiguous or contradictory [read]

1. **0.3 against 2.5 and 1.2.** 0.3 defines an id as one letter plus 16 hex digits; `settings` is not one. A literal reader validating `i` treats settings records as bad lines and stops reading the file.
2. **Validation of received values.** No rule for a record whose `v` has the wrong type or range (`prio: 9`, empty title, `len: -5`, `place` with `part` contradicting `start`, segment with end ≤ start), or for an unknown kind letter. Bad line, ignore, or store? Readers that choose differently diverge.
3. **Ignored fields.** Are records for unlisted fields stored in the cache and counted in `(L, C)`? If not, S4 fails after a restart.
4. **Read positions.** Where "where reading last stopped" is kept, and whether an install reads its own file (and its old-id files) at startup. See A2.
5. **1.10 against 5.1 and 7.5.** If an edit writes nothing, is the undo slot filled? There is no "record just written".
6. **7.5 against 2.1.** Measured minutes can exceed 1440 ("Still working" for days), so `U` can too; "Use N" then writes `len` outside 0–1440.
7. **`place.at`.** Does setting or clearing a start time, or changing part within the same day, write a new `at`? "The time the task was put on that day" suggests not; 5.1 lists these as `place` changes.
8. **6.5 "Still working".** Where the next ask time is kept (it is gone after a restart, so does the question show again at once?), and whether `T` follows a `len` edited while the timer runs.
9. **6.2 "Done elsewhere".** If both done and deleted hold, which `e`? Does a foreign record that loses the merge count as "applied"?
10. **6.1.** Starting a timer on the task already being timed here: stop and restart, or no-op?
11. **Title rules (2.1, 7.1).** "Characters": code points, UTF-16 units or graphemes? Is over-long input rejected or cut? Which characters are "white space"? Lowercasing after NFC can leave non-NFC text. Windows and Android Unicode tables differ, so keys can differ per device.
12. **1.2 JSON.** Member order, extra white space, duplicate members, `\r\n` on Windows, number formatting of `pos`.
13. **5.2 presentation.** Several slots can be on offer at once (per task, per field). Nothing says how they are shown or which one an Undo tap takes, or where Undo of a delete appears once the task is invisible.
14. **4.3–4.4.** Is the panel recomputed while open? Are past days offered? Weekday name language and format.
15. **Steps (2.2).** No default for `deleted` or `title`, no visibility rule, no rule for a step whose task is deleted or missing; `pos` is a "number" with no reordering rule.
16. **2.3.** `by` in a segment against the file's install after an id change: which is authoritative for T3?
17. **"Sync problem" warning.** Text, placement, when it clears.
18. **0.4.** Format of `<len>` in "Keep <len>".

## E. Product behaviour with no rule at all [read]

- **Creating a task:** which records, in what order, with what `place` when created from a day view.
- **Editing:** title, icon (valid names), priority, length (input unit, how 0 is entered).
- **Deleting:** the record written, what happens to steps, confirmation.
- **Steps:** create, edit, tick, delete, reorder; undo for any of them.
- **Tick and un-tick UI.** Only the field table implies `done = now` / `null`.
- **Dragging:**
  - To-do ↔ day, day ↔ day, part ↔ part; how the part is chosen.
  - A timed-start task dropped in another part.
  - Reordering inside a part: order is by `at` only, so arbitrary reordering is impossible.
  - Dragging a done task.
- **Settings screen:** budgets, shared-folder choice, first run, folder unavailable.
- **Timer display:** elapsed format, where measured minutes appear, what a restart shows.
- **Navigation:** day navigation, what happens on screen at midnight.

---

## F. REVIEW.md findings A and B

| # | Status | Note |
|---|---|---|
| A1 start without day after sync | Fixed | `place` is one value; true by structure, given value validation (D2). |
| A2 clock jumps | Partly | Moved to [assumed]; the assumption is too narrow (A5). |
| A3 timer row not reproducible | Partly | New figure plausible but unconfirmed in 300 s; three rows PENDING. |
| A4 double count across installs | Partly | Union rule + T7 fix zero skew; over- and under-count under skew (A8). |
| A5 Start guard unstated | Fixed | 6.1 now states it. |
| A6 un-tick not modelled | Fixed | `done` is last-writer-wins in the model; re-timing after un-tick is reachable **[TLC]**. Same-install re-timing only in the PENDING onetask config. |
| A7 restore / backup / two processes | Partly | Rules 1.5–1.7 and the restart action added; clone and crash cases still break (A1, A2); none of it modelled. |
| B1 undo cross-device unchecked | Fixed | ErgaUndo has remote writes and U2; availability unchecked (B4). |
| B2 BlueIsSafe restates Blue | Partly | Wrong-day move now caught by `OfferSound` **[TLC]**; `BlueIsSafe` is still a restatement. |
| B3 bounds miss loaded destination | Fixed | Reachable now; "blue ignores destination load" is caught **[TLC]**. |
| B4 zero minutes, other offer conditions | Fixed | `min > 0` in `Movable`; dropping conditions is caught **[TLC]**. |
| B5 UniqueStamps blind to identical records | Fixed | Now on log positions; one key, one value, wall clock fails **[TLC]**. |
| B6 S1 an assumption | Fixed | Relabelled a sanity check, out of the table. |
| B7 exemption sticky; stale start kills live timer | Not fixed | `lost` is now cumulative but unbounded; stale start still kills (A7, B2). |
| B8 private counter instead of stamps | Partly | Documented as a known limit; model unchanged (B6). |
| B9 skew patterns, 3 installs, thresholds | Partly | skewB added but PENDING; no 3-install config; thresholds declared out of the model. |
| B10 far-future clock | Partly | Documented, understated, still unbounded (B8). |
| B11 delete vs edit, delete undo | Partly | `deleted` slot and 2.6 added; local delete of a timed task and steps of a deleted task open (A6, D15). |
| B12 timer of a dead install | Partly | Loss documented, display rule added; id re-roll silently causes the same loss (A2). |
