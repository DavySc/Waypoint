# Erga spec: third adversarial review

The spec has 3 blockers: a crash that tears a write just before its newline breaks T3/T4/S3, T2b is false for remote deletion, and U1 is false when two devices share an install id.

Nothing in `/home/user/erga-spec` was touched. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review3/` (one folder per mutation under `m/<name>/`, small configs under `cfgs/`).

## Reproduction of section 10

| Row | Result |
|---|---|
| ErgaStore | 1,307,648, pass. Reproduced. |
| ErgaStore_clones | 341,016, pass. Reproduced. |
| ErgaStore_careless | S3 fails. Reproduced. |
| ErgaStore_wallclock | S3 fails. Reproduced. |
| ErgaMove | 27,000, pass. Reproduced. |
| ErgaMove_sourceonly | M4 fails. Reproduced. |
| ErgaUndo | 2,809, pass. Reproduced. |
| ErgaTimer_restart | 13,608,410, pass. Reproduced. |
| ErgaTimer_3dev | 7,561,614, pass. Reproduced. |
| ErgaTimer_jumps1 | 580,218, pass. Reproduced. |
| ErgaTimer_jumps2 | 4,720,104, pass. Reproduced. |
| ErgaTimer, skewB, noskew | Not attempted, as instructed. |

Timer mutations ran on reduced configs: 2 installs, 1 task, MaxT 2, MaxStarts 1, MaxDone 1, about 95k states each (`tA` skew <<0,2>>, `tB` skew <<2,0>>, `t0` no skew plus T7), and the shipped `jumps1`.

---

## BLOCKER

**B1. A write torn exactly before its final `\n` is resurrected by the next edit; T3, T4 and S3 become false. [read + TLC]**
- Rules: 1.3 ("bytes after the last `\n` are not a line yet and are left for later"), 1.12 step 3 (leading `\n`), 1.7.
- Scenario, with no clock anomaly:
  1. A timer runs from `s`. The user stops it: edit X = {segment g1 `[s, e1]`, `run = null`}.
  2. Power fails with every byte of X on disk except the `\n`. Step 5 never ran.
  3. Restart: X is "not a line yet", so the cache still has the run. The timer is shown running.
  4. The user stops it at `e2`: edit Y = {segment g2 `[s, e2]`, `run = null`}. Step 3 prepends `\n`, which makes X a valid line.
  5. The next read pass continues from the old position and applies X.
- Result: two segments from one install, `[s, e1)` and `[s, e2)`. T3 is false. Recorded time is `(e1−s) + (e2−s)`, more than the timer ran, so T4 and T4b are false.
- If the clock is not above `L` at step 4 (the "pinned L" known limit, or a clock stepped back), X and Y both get stamp `(L, C+1, id)`. For a shared field the greater value bytes win, so the older, abandoned X can replace the later Y on every install. S3 is false, and Undo stays on offer for Y because the stamp is unchanged.
- TLC evidence: the model forbids this state by guard R1 (`Edit` requires `OwnDone`). SPEC has no rule that enforces R1 here. Removing R1 (`m/s_noR1`) violates `WriteWins` in 5 states with exactly this trace: two own lines stamped `(0, 1, 1)` with different values.
- `Torn` in the model is torn for ever, so the model cannot see a fragment that later becomes valid.

**B2. T2b is false for 6.3 rule 2. [read]**
- T2b: "a timer ended by an event on another device never runs past that event's time".
- Rule 2 (task not visible) ends with `x = now`. Device B deletes the task at 10:05; A reads it at 11:00; A's segment runs to 11:00.
- The same happens when a foreign title write makes the task invisible.
- The known-limits note says deletion is absent from the model. The guarantee row carries no such exception.

**B3. U1 and 7.2 are false when two writes carry the same stamp with different content. [TLC + read]**
- 7.2 claims "any later write that wins the field … takes the offer away". The test is stamp equality only.
- SPEC permits shared install ids (S1 row, [assumed] paragraph). The known limits exempt only section 6.
- Scenario: clones A and B share cache state `(L, C)` and neither clock is above `L`. A sets `len` 30→45, B sets 30→60, both stamped `(L, C+1, id)`. A reads B's line; `60` beats `45` on value bytes; the entry's stamp is unchanged. A's card shows 60 with "Changed from 30 min · Undo". The field was written since, yet Undo is on offer.
- TLC: added invariant `UniqueStamps` fails in `ErgaStore_clones` (`m/s_unique`, config `clU`); it holds in plain `ErgaStore`. In ErgaUndo, a `Remote` that keeps `ver` (`m/u_remoteSameVer`) violates `UndoFresh`.
- B1's equal-stamp case reaches the same state without clones.
- Preconditions are narrow, but the row is false as worded.

---

## MAJOR

**J1. T2b's second half is not checked: `cap` records whatever `x` was passed to `End`. [TLC]**
- `SegsInPast` tests `x.e <= x.cap`. That constrains the clamp, not the choice of `x`.
- `m/t08_seeNow` (rule 3 ends at now instead of the other run's start): passes `tA`, `tB`, `t0`.
- `m/t09_learnNow` (rule 1 ends at now instead of the done time): passes all three.
- Only replacing the clamp itself (`m/t21_endIgnoresX`) breaks the clause.
- So the `x` column of the 6.2 table and all of 6.3 are unconstrained by any property. "Checked for clocks that do not jump" overstates.

**J2. T3 is exercised in two of seven timer configs, and the un-tick-then-restart path in none. [TLC]**
- Added invariant `OneSegPerDev` (an install never has two segments) holds in `tA` and in shipped `jumps2` (4,720,104 states). With `MaxStarts = 1` the first half of `NoOverlap` is vacuous in ErgaTimer, skewB, noskew, 3dev and jumps2.
- `m/t03_startNoE` (start = now, no `max(now, E)`) passes `tA` and a 2-start no-jump config (`tR`, 1,441,048 states). Only `jumps1` catches it, a one-install config.
- Tick, un-tick, then start again on the same install needs `MaxStarts ≥ 2` and `MaxDone ≥ 2`. No shipped config has both.
- My attempt (`cfgs/tU`: 1 task, MaxT 1, MaxStarts 2, MaxDone 2) did not finish in 290 s: 17.4M states, no violation found, inconclusive.

**J3. T1 "checked" is vacuous or partial in several rows. [read]**
- `3dev` and `jumps2` have `MaxDone = 0`: `dones` is always empty, so `RunningNotDone` cannot fail. Section 10 still lists T1 for jumps2.
- `jumps1` has one install, so `Learn` never fires. With jumping clocks only the local tick path is checked.
- Rule 2 (visibility) is not in the model, and the T1 row has no caveat.

**J4. Cloned installs are modelled with separate log files; real clones share `<id>.log`. [TLC + read]**
- In ErgaStore each device has its own `log[d]`, and `OwnDone(d)` looks at that alone.
- In the real system a clone's own lines can sit in a conflict copy, which 1.7 does not read first. With a crash before step 5 and a same-stamp line from the other clone read first, S3 fails.
- `ErgaStore_clones` has `MaxOps = 1`, so R1 is dead there: removing it gives the identical 341,016 states and a pass (`m/s_noR1`).
- S1's "even when two devices share an install id" is checked only on this abstraction.

**J5. 1.6 "treated as the field's default wherever it is used" is ambiguous against 1.12 step 1 and 7.1. [read]**
- Example: the cache holds `len = 2000` (invalid, shown as 0) and the user sets length 0.
- Reading 1: the field "already has" 0, the write is dropped, nothing is logged.
- Reading 2: 2000 ≠ 0, so a line is written and an undo slot filled.
- The same split applies to `before` in 7.1: raw value or default. The log differs between the two readings.

**J6. Line validity (1.3) is not precise enough to be the same on every build. [read]**
- Not specified: duplicate member names; whether `1.0`, `1e3`, `-0` are integers; invalid UTF-8; a BOM; a trailing `\r`; a `w` element with more than three entries.
- STACK.md assigns JSON parsing to SQLite's JSON functions, which accept JSON5 extensions from 3.42 on. Two installs with different SQLite versions could disagree on which lines are valid, and the state is defined as a function of the valid lines.

**J7. "Allowed" values in section 2 are under-specified, and automatic edits depend on them. [read]**
- Extra or missing members in `place`, `seg`, `run` objects: allowed or not?
- Range of a "time": negative? above 2^53?
- Is `2026-02-30` a day?
- Is an id such as `t12` a task?
- 6.3 rule 3 fires on "some other install's `run` is not null", so two readings produce different segments and `run` writes.

**J8. Changing the folder leaves all data behind. [read]**
- 3.10 with 1.9: the new folder gets a rebuilt cache; the old own log stays in the old folder.
- The default folder is app-private, so every user who turns on sync goes through this. Tasks, segments and a running timer vanish. No migration rule, no warning.
- If the old folder is used again later, `E` and `(L, C)` come from a different history.

**J9. No rule for a failed step in 1.12. [read]**
- Append or flush fails (disk full, file locked by the sync tool or a scanner), or the cache transaction in step 5 fails.
- Is the edit shown? Retried? A partial write leaves a fragment that feeds B1.
- 1.10 covers only the whole folder being unavailable.

**J10. User-visible behaviour the product needs has no rule. [read]**
- STACK.md says every string comes from the core, and SPEC says to stop where something is not covered.
- No rule for: the running-timer display (elapsed format, the start/stop control); where measured minutes (6.4) are shown at all; day navigation; first run and folder selection; the icon set.

---

## MINOR

1. **Plausible bugs no property catches. [TLC]**
   - `m/t10_correctIgnored`: the 6.5 correction is ignored and ends at now. Passes.
   - `m/t17_staleTickEnds`: a stale tick that loses to an un-tick still ends the timer. Passes.
   - `m/t18_seeAlways`: rule 3 without the stamp comparison, so both timers kill each other. Passes; T6 says only "at most one".
   - `m/m_neverOffered`: `Movable == FALSE`. Passes; nothing says a task is ever offered.
   - `m/u_keepSlot`: Undo leaves the slot set. Passes; harmless, the stamp test hides it.
2. **1.7 resume test is undefined in two cases. [read]** At position 0 there is no "line ending at that position". If the last processed line was invalid it may have no CRC field. Which CRC is meant, the 8 hex digits or one computed over the line? Safe reading: re-read from the start.
3. **6.1 against 1.4. [read]** Starting on another task ends the old timer "in the same edit". 6.2 writes `run = null` and 6.1 writes `run = {…}`: two writes to one `(item, field)`. Also 1.4's uniqueness is not part of 1.3 validity, so the behaviour for a received line that violates it is only implied.
4. **7.1 fills the `place` slot for edits that are not moves. [read]** Creating a task in a day (3.2), setting or clearing a start time (3.7), and changing part within a day all write `place`. 7.5 then shows "Moved <title> to <weekday> · Undo" on the To-do list or on the same day. Undo after a create sends the task to To-do.
5. **7.5 against 2.6. [read]** "Everything below uses visible tasks only", yet the "Deleted <title> · Undo" line is about an invisible task. Is a `place` offer shown for a task that has since been deleted?
6. **`at` in 2.1 against 3.7. [read]** 2.1: "the time the task was last put in that day and part". 3.7 changes the part and keeps `at`.
7. **3.8 `pos`. [read]** The mean of two neighbours runs out of double precision after about 50 inserts in one gap. Two devices that create steps concurrently produce equal `pos`; a move "between" them then has no effect. Number formatting of `pos` in the line is unspecified.
8. **6.5. [read]**
   - `askAt` "initially T", but `T` follows `len` "at the moment of checking": snapshot or live?
   - `askAt` resets at app start, so after "Still working" the question reappears on every launch (frequent on Android).
   - "Rounded down" for negative elapsed time (`run.start = E > now`) is not defined, and no `m` is then valid.
9. **1.10 "cannot be read or written". [read]** With a readable, non-writable folder, do read passes continue? If so the install learns a task is done and cannot end the timer, against T1. 6.3 and 6.5 have no rule for "makes no edits".
10. **Stamp overflow. [read]** A CRC-valid line with `c = 2^53 − 1` makes every later `C + 1` produce an invalid line by 1.3. Step 5 still applies it locally, so the cache differs from a rebuild and the edit never reaches anyone.
11. **Warnings. [read]** "A device clock looks wrong" and the invalid-line count: when they clear is unspecified. How "cache from another folder" (1.9) is detected is unspecified.
12. **8.1 against STACK.md. [read]** SPEC: "the platform's locale-independent rule". STACK: bundled utf8proc, "identical on both devices". With the SPEC reading, keys can differ per device, and "Use N" writes a different `len`.
13. **"The first letter of an item id says what it is" against `settings`. [read]** It starts with `s`, the step letter.
14. **Section 10 descriptions omit bounds that matter. [read]** `MaxDone = 0` in 3dev and jumps2; skew `<<0,2>>` and `MaxT = 2` in restart; `MaxWall = 1` in the store rows.
15. **HARNESS.md layer 2 against 1.7. [read]** It replays every model behaviour with "state must equal". `Take` reads own and foreign lines in any order, including line 2 before line 1 of one file; a position-based read pass cannot do that. HARNESS also names "T1–T7, M1–M4"; SPEC has T2b, T4b, M1b, M1c.
16. **Outcome depends on delivery order across files. [read]** C ticks X at 10:05 and B starts a timer at 10:20. If A reads B's log first, A records to 10:20, fifteen minutes past the tick. No guarantee is broken, and nothing documents it.

---

## NITPICK

1. Properties that are corollaries of others. No mutation breaks them alone. **[TLC]**
   - `ClockCovers` follows from `CacheIsFold`; only editing `MaxLC` itself breaks it (`m/s_maxlcK`).
   - `Converges` follows from `CacheIsFold` plus fairness (`m/s_noFair`).
   - `MoveHelps` and `BlueIsSafe` follow from `OfferSound` and `BlueExact`.
   - `NoDoubleCount` follows from `Exact` and `SegsInPast` (`m/t14n_backdate` breaks it only when checked alone).
   - `ExpireClears` is immediate from `Expire`.
   - All were confirmed breakable.
2. T5 is definitional: the timer is the `run` field. SPEC does label it a sanity check.
3. Guarantee ids are out of order (T1, T2, T3, T5, T6, T2b, T4, T4b, T7).
4. U3 read literally fails after Undo, which is a user change of the field that fills no slot.
5. M1b says "every task"; 5.1 says visible tasks.
6. 1.12 step 5 does not say whether the own-log read position advances. "now" is used several times in one action without saying it is one clock reading.

---

## Mutation coverage [TLC]

Every invariant and property was broken by at least one mutation.

| Property | Broken by |
|---|---|
| CacheIsFold | `s_lastwins`, `s_tornApplied`; `s_noTie`, `s_noId` (evaluation error on CHOOSE) |
| ClockCovers | `s_maxlcK` |
| WriteWins | `s_noInc`, `s_zeroC`, `s_noR1`, `s_noR2`, careless, wallclock |
| Converges | `s_noFair` |
| FixedNeedsDay | `m_fixTodo` |
| LoadCountsAll | `m_skipdone` |
| BlueExact | `m_blueStrict`, `m_blueDst`, `m_neverBlue` |
| OfferSound | `m_noLen`, `m_noDone`, `m_noOver`, `m_moveTodo`, `m_offerFixed`, `m_moveKeepsFixed` |
| MoveHelps | `m_noLenH` |
| BlueIsSafe | sourceonly |
| UndoFresh | `u_remoteSameVer`, `u_noVerTest`, `u_wrongBefore` |
| UndoRestores | `u_undoOther` |
| OfferedAfterChange | `u_noSlot` |
| ExpireClears | `u_expireOne` |
| RunningNotDone | `t01`, `t12`, `t13` |
| SegsPositive | `t02` |
| NoOverlap | `t03` (jumps1 only) |
| RunPublished | `t04` |
| OneTimer | `t05`, `t06`, `t19` |
| SegsInPast | `t07` (skew only), `t21` |
| Exact | `t14`, `t20` |
| PlainExact | `t11` |
| NoDoubleCount | `t14n` |

ErgaUndo also passes at 2 tasks, 2 values, `MaxVer = 4` (2,825,761 states), so the shipped bound hides nothing there.

---

## REVIEW2.md status

| # | Status | Evidence |
|---|---|---|
| A1 clones, two writers | Partly | Value tie-break and conflict copies stop divergence; shared file not modelled (J4); equal stamps break U1 (B3). |
| A2 crash reuses a stamp | Partly | Own log first plus R1; still reachable through the torn newline (B1). |
| A3 bad line blocks a file | Fixed | 1.3: invalid lines are skipped, extra members allowed. |
| A4 multi-record actions | Fixed | 1.12: one action is one line; 6.2 "in one edit". |
| A5 clock back between timers | Fixed | 6.1 `max(now, E)`; `t03` caught by jumps1. |
| A6 local delete leaves timer | Fixed | 3.5 timer rule; row in the 6.2 table. |
| A7 rebuild or batch kills timer | Partly | 6.3 now tests the cache after the pass; "any foreign run ends mine" still passes (`t18`). |
| A8 union miscounts under skew | Not fixed | Documented as a known limit only ("off by up to k per change of device"). |
| A9 M4 one device only | Fixed | Table header "all on one device, at the moment of the move"; 5.6 re-tests at tap. |
| B1 T3 vacuous | Partly | Vacuous in 5 of 7 configs (`OneSegPerDev` holds); live in restart and jumps1. |
| B2 T4 an identity | Partly | Early Stop now caught by `PlainExact` (`t11`); `t08`, `t09` still pass. |
| B3 T5 by construction | Fixed | Relabelled "model sanity check". |
| B4 Undo never offered | Fixed | `OfferedAfterChange` and `ExpireClears` added; `u_noSlot`, `u_expireOne` caught. |
| B5 Move: offer, blue, load | Partly | `BlueExact` and `LoadCountsAll` catch never-blue and done-skipping; never-offered still passes; only budgets (2, 3) shipped. |
| B6 private counter | Partly | Unchanged in the model, now listed in known limits; 3dev config added. |
| B7 sync model omissions | Partly | Torn lines, crashes, clones added; read positions, leading newline, folder unavailable still absent. |
| B8 far-future clock | Partly | Limit and warning documented; `C + 1` at 2^53 still undefined. |
| C1 M2 wording | Fixed | Now "done, start and length are untouched"; `at` listed as not modelled. |
| C2 T1 and deletion | Not fixed | Row still plain "checked"; rule 2 not in the model. |
| C3 S6 fairness | Fixed | Now S4 with an explicit [assumed]; invalid lines no longer stop reading. |
| C4 T6 and dead installs | Partly | Known limit added; row wording unchanged. |
| C5 "newest start wins" | Fixed | Model header now says "greater stamp". |
| D1 `settings` id | Partly | 0.3 now "an item id is a string"; section 2's first-letter rule still clashes. |
| D2 received-value validation | Partly | 1.6 added; shapes and raw-versus-default open (J5, J7). |
| D3 unknown fields | Fixed | 1.6: stored like any other. |
| D4 read positions | Fixed | 1.7: kept in the cache, own log first. |
| D5 empty edit and slot | Fixed | 7.1: slot left as it is. |
| D6 `U` above 1440 | Fixed | 8.3 `min(1440, …)`. |
| D7 `place.at` | Partly | 3.6 and 3.7 are explicit; 2.1's definition contradicts 3.7. |
| D8 "Still working" | Partly | `askAt` in memory, reset at start; snapshot-or-live and re-ask per launch open. |
| D9 done and deleted | Fixed | 6.3 fixes the order; the test is on the cache. |
| D10 start on same task | Fixed | 6.1 "do nothing". |
| D11 title rules | Partly | 0.5 and 3.1 define characters, white space, cut; lowercasing "platform" against utf8proc. |
| D12 JSON details | Partly | Extra members allowed; duplicates, number forms, `\r`, `pos` format open (J6). |
| D13 undo presentation | Partly | 7.5 added; clashes with 2.6 for deleted tasks. |
| D14 panel recompute, past days, weekday | Fixed | 5.6, 5.3 "today or later", 0.1 English names. |
| D15 steps | Fixed | 2.2 defaults, 2.6 visibility, 3.8 actions. |
| D16 `by` after id change | Fixed | Ids no longer change. |
| D17 warning | Partly | Texts given; placement and clearing not. |
| D18 "Keep" format | Fixed | 0.4 covers "Keep N". |
| E create, edit, delete, steps, tick, drag | Fixed | 3.2–3.8 (icon set and input details left to the canvas). |
| E settings screen | Partly | 3.9, 3.10, 1.10; first run and data migration missing (J8). |
| E timer display | Not fixed | No rule for elapsed format or where measured minutes show (J10). |
| E navigation | Partly | Section 9 covers midnight; day navigation has no rule. |

Verdict: 3 blockers, 10 majors, 16 minors, 6 nitpicks.
