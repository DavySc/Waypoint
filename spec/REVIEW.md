# Adversarial review of the Erga spec

Nothing in `/home/user/erga-spec` was modified. All experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review/` (mutations in `m_<name>/`, edit scripts in `edits_<name>.txt`, the extra cross-device model in `x_p1/`).

Baseline reproduction: the ErgaSync, ErgaSync_3dev, ErgaSync_wallclock, ErgaPlan and ErgaPlan_asdrawn rows of the "What was run" table reproduce exactly (792,041 / 57,512 / S2 fails in 3 states / 153,664 / P4 fails in 4 states). The ErgaTimer row does not (finding A3).

Each finding is marked **[TLC]** (verified by a run) or **[read]** (concluded by reading).

---

## A. Breaks a stated guarantee

**A1. P1 ("a start time exists only on a task that has a day") is false after sync. [TLC]**
- Where: SPEC 2.2 `[checked P1]` against 1.4; `FixedNeedsDay` in ErgaPlan.tla is single-device only.
- Evidence: I wrote `x_p1/ErgaP1.tla`, which applies rule 1.4 (per-field greatest stamp) to the two fields `day` and `start` on two installs. Invariant "once an install has read everything, start set ⇒ has a day" is violated in 7 states.
- Trace: install 1 puts the task on a day, then moves it to To-do (writes day=none, start=none). Install 2 has seen only the first record and sets a start time with a stamp that beats install 1's start-clear, while its old day record loses. Both installs end with day = none and start = set.
- The same hole applies to every multi-field rule: the three-field "where it is" group of 4.1, and Move (day + part).

**A2. T4 ("never exceeds the time the timer really ran, whatever the clocks say") is false when a clock changes while a timer runs. [TLC]**
- Where: SPEC T2–T5; `Wall(d) == now + Skew[d]` in ErgaTimer.tla makes skew a constant, so clocks never jump.
- Mutation `t_jumpfwd` (a device clock may step forward by 1 once): `NeverOvercounts` violated in 5 states. Start at 1, clock jumps, Stop: segment length 1, true time 0.
- Mutation `t_jumpback` (clock steps back by 1): `ExactWhenLocal` violated. With T5 removed (`t_jumpback2`), `SegsSane` (T2) is violated: an already written segment ends in the install's future.
- The real system will see this from network time correction, manual changes, time-zone or DST changes if local time is stored, and reboots if a non-wall clock is used. SPEC never says which clock is used.

**A3. The ErgaTimer row of the "What was run" table is not reproducible and cannot be right. [TLC]**
- Where: SPEC §6, "ErgaTimer … 3,910,109 distinct states".
- Evidence: the smaller shipped config `ErgaTimer_small.cfg` (MaxT = 2, MaxStarts = 2) finishes with 9,460,451 distinct states, no error, in 2 min 18 s.
- `ErgaTimer.cfg` (MaxT = 3, MaxStarts = 3) only relaxes guards, so its state space is a superset and must exceed 9.46 million. The 3.9 million figure probably belongs to an older model.
- I could not complete `ErgaTimer.cfg` within the 300 s limit, so "all pass" at the listed size is unconfirmed by me.
- The table also omits MaxStarts = 3 from the "Size" column.

**A4. Measured time of a task can count the same real minutes twice across installs. [TLC]**
- Where: SPEC 5.3, T3, T4; `NeverOvercounts` and `NoOverlap` are per install only.
- Mutation `t_total` adds a history variable for "time during which at least one timer ran on t" and the invariant `Total(all segments of t) <= that`. Violated in 6 states.
- Trace: both installs start a timer on t1 before syncing, one unit passes, both stop locally. Measured = 2, real = 1. No clock skew is needed.
- 5.1a only cuts a timer that is still running when the start record arrives, so "one timer per account" does not protect the sum in 5.3. The prose of T3 ("its time is never counted twice") and T4 reads as a task-level promise; the model checks a per-install one.

**A5. T1 relies on a guard that SPEC never states. [TLC]**
- Where: `Start` in ErgaTimer.tla has `~DoneFor(d, t)`; SPEC 5.1 and 5.2 never forbid starting a timer on a done task.
- Mutation `t_nodoneguard` (remove the guard, as a literal reader of SPEC would): `RunningNotDone` violated immediately.

**A6. Un-ticking a done task is not modelled; done is a grow-only set in the timer model but a last-writer-wins field in SPEC. [read]**
- Where: `dones` / `knows` in ErgaTimer.tla against SPEC 1.4 and 2.1.
- Once a completion record exists, `DoneFor` is true forever, so "tick, un-tick, time again" is unreachable.
- Real behaviours left open: an install timing a re-opened task receives the older "done" record late. Is that "learning it was ticked done elsewhere" (5.2), which would kill the timer? SPEC does not say whether 5.2 triggers on record arrival or on the merged field value.
- Segments of an un-ticked task stay (5.3), and SPEC does not say whether such a task counts in 5.5.

**A7. Restore or backup of an install breaks S1–S3; the assumption "1.1 makes this hold" is not enough. [TLC for the effect, read for the cause]**
- Where: SPEC §1 "Assumptions"; ErgaSync has no action that shortens a log or loses `clk`.
- Mutation `s_restore` (an install comes back with an empty log and its old id): `PrefixOK` violated in 4 states.
- Mutation `s_restart` (an install loses its in-memory `(l, c)` but keeps its log): `WriteWins` (S5) violated. The next local edit gets a stamp below records already seen and is invisible locally.
- Real causes that 1.1 does not exclude:
  - Android app-data backup/restore or a PC disk-image restore brings back the old install id with an older log. The other device's copy is now longer, and Syncthing produces a conflict file or a shorter file.
  - Two processes of the same install on Windows both appending.
  - A copied app-data folder gives two installs the same id, which breaks S2 and S3.
- SPEC does not say where the install id and `(l, c)` are stored, or that `(l, c)` must be rebuilt from all logs, including the install's own, before the first write after a database rebuild.
- SPEC does not say what a reader does when a foreign file is shorter than what it has already applied, when a checksum fails in the middle of a file, or when it finds `*.sync-conflict-*` or Syncthing temporary files in the folder.

---

## B. Unchecked claims, vacuous or by-construction properties, bounds

**B1. P2's cross-device sentence is tagged [checked] but nothing models it. [read + TLC]**
- Where: SPEC 4.2 "Across devices the test is on the stamp…"; `UndoFresh` in ErgaPlan.tla.
- ErgaPlan has one device, no stamps and no remote change. Every action that changes a field also rewrites or clears its slot, so `UndoFresh` holds by construction; the "drop the slot" rule is never exercised.
- No property says Undo restores anything:
  - Mutation `p_undomin` (UndoMin always sets minutes to 1): all pass.
  - Mutation `p_undowhere` (UndoWhere always sends the task to day 0): all pass.

**B2. P4 (`BlueIsSafe`) restates the definition of `Blue`; it does not notice a move to the wrong day. [TLC]**
- `Blue(t)` is literally the two post-conditions computed on the pre-state.
- Mutation `p_move2` (Move puts the task on day + 2 instead of day + 1, MaxDay = 3): all pass, 419,904 states.
- The only thing P4 can catch is an arithmetic slip inside `Blue`, and bounds hide even that (B3).

**B3. ErgaPlan bounds cannot reach a blue move into a day that already holds a task. [TLC]**
- With 2 tasks and Budget = 1, blue is only reachable with two 1-minute tasks on the source and an empty destination.
- Added invariant `NoBlueIntoLoaded` ("no movable, blue task has a loaded destination"): it holds over all 153,664 states, so the scenario is unreachable.
- Mutation `p_blueignoresdest` (Blue checks `Budget - min >= 0`, ignoring what is already on the destination): all pass at the shipped size.
- The same mutation with `Tasks = {t1, t2, t3}`, MaxDay = 1 fails `BlueIsSafe` at once. Three tasks are the minimum.
- Also unreachable: different budgets for source and destination (SPEC 3.1 is per weekday, the model has one `Budget`); tasks with no or zero planned minutes; part of day.

**B4. P3 (`MoveHelps`) holds only because the model's type forces minutes ≥ 1. [TLC]**
- SPEC 3.3 claims "not being timed" is the one condition the model leaves out. That is false: "has planned minutes" is not in `Movable` either, nor is "same part of day".
- Mutation `p_min0` (allow 0 minutes): `MoveHelps` violated.
- SPEC does not say whether planned minutes = 0 counts as "has planned minutes". If it does, P3 is false in the product.
- No property constrains the other conditions of 3.3:
  - Mutation `p_movedone` (drop "not done" and "no start time" from `Movable`): all pass. Move then silently discards a start time.
  - Mutation `p_movenotover` (drop "day is over"): all pass.

**B5. S2 (`UniqueStamps`) cannot see two identical records with the same stamp. [TLC]**
- `AllOps` is a set of whole records, so two writes of the same key and value with the same stamp collapse into one.
- Run `s_blind2`: HLC = FALSE, one key, one value, properties removed. All invariants pass, although the same install writes twice with an identical stamp.
- At the shipped size the wall-clock failure is found only because two keys and two values exist. The invariant should be on log positions.

**B6. S1 is an assumption written as a guarantee. [read]**
- `seen[d][d] = Len(log[d])` is set by `Write`, and `seen <= Len` is the guard of `Receive`. Logs never shrink in the model.
- No mutation short of adding a truncation action (A7) can break it. "Checked" adds nothing here.

**B7. T5's exemption is sticky and unbounded. [read + TLC]**
- `cut[d][t]` is never reset, so after one remote cut or one manual correction on (install, task), T5 checks nothing for that pair again.
- T5 puts no bound on what a cut loses. Added property `CutOnlyByLive` (mutation `t_killedbystopped`) is violated: install 2 starts and stops a timer; install 1's live timer is then killed on hearing that start record, leaving zero timers.
- There are no stop records in 5.1a, so a stale start kills a live timer. With clamping, the killed timer can be cut to its own start and lose all its time.

**B8. The timer model orders start records by a private counter `n`, not by the 1.3 stamp that 5.1a names. [read]**
- With real stamps, an install whose clock is ahead wins "newest start" against every unsynced start on the other install, even ones made later in real time. A far-future clock makes this permanent until the other install has read it.
- T6 still holds, but the name "newest start wins" is not what happens.
- The cut time is taken from the other install's wall clock and compared with the local clock. With skew the cut point is arbitrary (clamped).

**B9. Timer bounds. [read; the 3-install run did not finish]**
- Only one skew pattern is checked (`<<0, 2>>`), and the install that is ahead is also the one that wins stamp ties. "Lower id is ahead" is never checked.
- Three installs are never checked for T6. My attempt (3 installs, 1 task, MaxT = 1, MaxStarts = 3) timed out at 300 s, so this is unverified either way.
- 5.1b thresholds and "Still working" are not modelled. `Correct` is allowed at any time, which is a safe superset.

**B10. A far-future clock is survivable for S1–S6 but never bounded. [read]**
- One record with a huge `l` pins every install's `l` until real time catches up. All later ordering is by `c` and install id, so between unsynced installs the one that made more edits wins.
- Anything implemented from stamps or wall times (2.3 "oldest first", "when put on that day", 5.5 "last three", 5.1a) is poisoned. SPEC has no rejection or cap rule and no size for `c`.
- For reference: a backwards clock in ErgaSync is fine. Mutation `s_tickback` passes S1–S5 over 2,013,561 states.

**B11. Delete against concurrent edit, and "delete can be undone like any other edit". [read]**
- 1.4 says a delete is undoable "like any other edit", but 4.1 defines exactly two slots (where, how long). There is no slot for delete, done, title or priority.
- A delete on one install and a concurrent title or plan edit on the other leaves a deleted item with the edit silently hidden. Nothing says whether a later field write revives it.
- Nothing says what happens to a running timer, segments, steps, or day load of a deleted task. 3.2 says "all tasks on it".

**B12. Timer owned by a dead install. [read]**
- 5.1 says a timer can only be stopped on its install, and 1.1 says a reinstall gets a new id. A timer running at uninstall time leaves a start record that is never closed: no segment is ever written and the time is lost.
- Any "is a timer running" display derived from start records shows it forever.
- SPEC also does not say where a running timer is stored across app close or reboot, or whether "app closed" pauses anything. 5.1b implies it keeps running.

---

## C. Ambiguities a literal implementer would get wrong (SPEC.md only) [read]

**Storage and stamps**
1. 1.2: no file format. Missing: file naming, encoding, byte order, length width, which checksum and over what, value encoding per field type, and the encoding of "none".
2. 1.2: "ignores an incomplete last record" does not cover a bad checksum that is not last, or whether the writer truncates its own torn tail before appending.
3. 1.2 against 5.1/5.1a: segments and start records are not "(item, field, value, stamp)" and are not merged by 1.4. Their record type, identity and merge rule (set union? can one ever be removed?) are undefined. "This is the only merge rule" is false.
4. 1.3: the unit and source of "own clock" are undefined (ms or s, UTC or local). Also undefined: the widths of `l` and `c`, how install ids compare (as string or as number), and the id's length and alphabet.
5. 1.3: "`c + 1`" does not say whose `c`. The model means the stored `(l, c)` pair. "If `l` grew" means relative to the stored `l`, not to the previous own stamp.
6. 1.3: the initial values of `l` and `c` are not given, nor that own records are also "seen".
7. 1.4/1.5: item ids — who generates them and in what format. An item has no creation record, so when does it exist? What is shown when only some fields have records (defaults per field)?
8. 2.1 steps: how a step is linked to its task, the type of its "order", and the result of concurrent reordering.

**Items and ordering**
9. 2.1: types and ranges are missing: icon, title length, whether planned minutes may be 0 and its maximum, start-time resolution. "Done (with the time it was ticked)" could be one field or two, and the un-ticked value is not given.
10. 2.1 calls `series` a stored field; 5.4 defines it as a computed relation. These conflict.
11. 2.3 "oldest first": there is no creation time in 2.1. Which clock or stamp, and what tie-break?
12. 2.3 "when they were put on that day": the stamp of the day field or a wall time? Does a part-of-day change count? Does Undo back onto the day reset it? Tie-break?
13. 2.3: can a task with a start time have part = anytime, or a part that contradicts the time (09:00 in "evening")? Tie-break for equal start times? Where do done tasks sort?
14. "A day": no time zone or midnight rule. Is the date a calendar date with no zone? What happens to tasks on past days — do they roll over?

**Day fit and move**
15. 3.1: which weekday starts the settings; whether a budget of 0 is allowed; whether the budget is itself a synced item, and under which item id.
16. 3.2: the format of N (minutes or "h min"); the text when free = 0 ("0 free"?); whether deleted tasks count (they must not, but it is unstated).
17. 3.3 "is not being timed": on this install or on any install, and known how?
18. 3.3/3.4: the order of the offers in the panel. Does Move write `part`? Does it fill the "where" undo slot (the model says yes, the prose is silent)? What does the non-blue button look like, and is it still enabled?
19. 3.4: "if the destination would go over" does not cover a destination that is already over.

**Undo**
20. 4.1: are slots local only or synced? Do they live in the deletable cache (S3 says the database can be deleted)? Do they survive an app restart? Do they expire?
21. 4.1: "a new change of the same kind replaces the slot" — does Undo itself count as a change? A change that sets the same value?
22. 4.2: the two tests differ. "Still holds the value" keeps Undo when the other device wrote the same value with a newer stamp; "newer stamp wins that field" drops it. Which one applies locally?
23. 4.2: for the three-field "where" slot, "that field" is undefined. If only `part` changes remotely, is the slot dropped, or are day and start still restored?
24. 4.2: Undo writes three records with three stamps. This is not atomic for readers (same class as A1).

**Timer**
25. 5.1: time unit and resolution of segments; what "zero-length" means at that resolution; whether a timer can be started on a done, deleted, or To-do task (see A5).
26. 5.1 "can only be stopped there" against 5.1a/5.2, where remote events end it. A literal reader will see a contradiction.
27. 5.1a: "stamp of its own timer's start" versus the record's stamp — is the start record's stamp drawn from the same `(l, c)` sequence as edits? What happens if the install is not running a timer when the record arrives and starts one later? (The model: nothing.)
28. 5.1b, the "and": the model reading is elapsed > 2 × planned AND elapsed ≥ planned + 30. For planned minutes of 30 or more the second clause is redundant, which the wording hides.
29. 5.1b "comes back after the same length of time again": the same as the threshold, or the same as the elapsed time so far (doubling)?
30. 5.1b "from 0 up to the time shown": if the displayed time is rounded up, start + minutes can lie in the future and break T2. Rounding is unspecified. Entering 0 writes no segment.
31. 5.1b: nothing covers the question being pending when the timer is cut remotely, or which clock measures "has run for".
32. 5.2: the completion time comes from the other install's clock. Unit and zone are unstated.
33. 5.3: converting segments to "minutes" — round, floor, per segment or on the sum?

**Usually**
34. 5.4: the relation is not transitive as written. X and Y are instances of one repeating task and Y is renamed "Run"; Z is a standalone "Run". X~Y and Y~Z but not X~Z.
35. 5.4: "repeating task" is defined nowhere in SPEC.
36. 5.4 "ignoring case": no Unicode or locale rule (Turkish i; Greek final sigma and accents, which matter given the product name). "Surrounding spaces" does not say which characters.
37. 5.5 "last three": ordered by what — done time (whose clock), day, or stamp? Tie-break? Does it include the task itself, deleted tasks, or tasks later un-ticked?
38. 5.5 "any measured time": more than 0 seconds, or at least 1 minute after rounding?
39. 5.5 "rounded to 5 minutes": nearest, with which tie rule? May it round to 0? The median of three is the middle value — say so.
40. 5.6: "differs by at least 10" should say absolute difference, and whether it is taken after rounding. What is shown when a usual exists but differs by less than 10 (nothing?) Is "guess" shown when there are fewer than three samples even if the user typed the plan deliberately? What about a task with no planned minutes?
41. 5.6/5.7: the type and unset value of "kept usual"; whether "Use N" clears it; whether Undo of "Use N" restores the amber note.
