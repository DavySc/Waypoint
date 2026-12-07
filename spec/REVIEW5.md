# Waypoint spec: fifth adversarial review

The spec has 1 blocker and 1 major. The blocker: a foreign log that is absent for a moment makes the read pass rebuild the cache without it, and rule 6.3 then ends a running timer for good. Syncthing on Windows, the tool STACK.md chose, removes the old file before renaming the new one in, so this window opens on every incoming update. The major: section 10 never says what a card contains, where steps are shown, or how a start time and a plain length are written.

Nothing in `/home/user/erga-spec/` was modified. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review5/` (`base/` copies, `cfgs/` my small timer configs, `m/<name>/` one folder per mutation with TLC output, `mut.py` with `muts1.py`–`muts3.py`).

## Reproduction of section 11

TLC reports version 2026.12.06, as section 11 says.

| Row | Result |
|---|---|
| WaypointStore | 1,307,648 distinct, pass. Reproduced. |
| WaypointStore_clones | 152,580, pass. Reproduced. `WriteWins` is not in this config, which matches the row (S3 not claimed). |
| WaypointStore_careless | `WriteWins` (S3) violated. Reproduced. |
| WaypointStore_wallclock | `WriteWins` (S3) violated. Reproduced. |
| WaypointMove | 27,000, pass. Reproduced. |
| WaypointMove_sourceonly | `BlueIsSafe` (M4) violated. Reproduced. |
| WaypointUndo | 14,400, pass. Reproduced. |
| WaypointTimer_untick | 51,059, pass. Reproduced. |
| WaypointTimer_switch | 190,178, pass. Reproduced. |
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Constants and invariant lists in each `.cfg` match the "size and bounds" and "guarantees" columns. |

Every "checked" row of the guarantee tables has its property in at least one `.cfg`.

---

## BLOCKER

**B1. A log that is absent or shorter for one read pass ends a running timer for good and can discard the whole session. [read + Syncthing source]**
- Rules: 1.7 second paragraph (rebuild when "a log the cache has an entry for is no longer in the folder"), 1.8 ("a read pass runs whenever a file in the folder changes"), 6.3 rules 1 and 2, the [assumed] paragraph, T4.
- The assumption only says every line "eventually appears". It does not say a log never disappears for a moment.
- Syncthing on Windows does exactly that: `lib/osutil/osutil.go`, `withPreparedTarget`, calls `filesystem.Remove(to)` before the rename when `build.IsWindows`. I fetched the current source to confirm. The removal is itself a file change, so 1.8 starts a read pass inside the window.
- Scenario 1 (timer stopped from that moment):
  1. Task X was created on the phone, so its `title` line is in the phone's log P.
  2. On Windows the user starts a timer on X at 10:00.
  3. At 10:40 the phone syncs any edit. Syncthing removes P, then renames the new P in.
  4. The read pass triggered by the removal finds P gone, deletes the cache and rebuilds without P. X has no title, so it is not visible.
  5. 6.3 rule 2 fires: the install writes a segment ending 10:40 and `run = null`. That line syncs everywhere.
  6. P is back milliseconds later. The cache is rebuilt again and X is visible, but the timer is off. The user keeps working and nothing more is measured.
- Scenario 2 (whole session lost):
  1. X is ticked on phone C at 09:00 and un-ticked on tablet B at 09:05.
  2. Windows starts a timer on X at 10:00.
  3. At 11:00 B's log is replaced as above and a read pass runs in the window. The cache now holds `done = 09:00`.
  4. 6.3 rule 1: `e = max(10:00, min(09:00, 11:00)) = 10:00`. No segment is written and `run = null`. One hour is gone on every device.
- The T4 row says time is taken off only "by a correction or by an event from another device". Here no such event happened.
- The known limits say a vanished log "takes its lines out of the cache". They do not say a timer is ended or time is dropped.
- Side effects of the same window: two full rebuilds per incoming update, and tasks disappear and reappear on screen.
- Why BLOCKER and not MAJOR: I was unsure between the two and took the more severe, as instructed. It is silent, permanent, synced loss of measured time, inside what the assumption allows, and the decided sync tool produces the trigger routinely on one of the two platforms. It would be MAJOR if every supported sync tool replaced files atomically.

---

## MAJOR

**J1. Section 10 does not fix what a card contains, where steps appear, or the wording of start time and length. [read]**
- Rules: 4.3, 4.4, 3.3, 3.8, 10.2–10.5, HARNESS layer 1 ("The core produces the exact strings the rule book defines"), STACK ("All text comes from the core").
- 10.2 lists three views: day, To-do, Settings. Steps have rules (3.8, 4.3) and no view or card rule that shows them.
- 4.4 says a card "shows the start time" and "the length". No rule gives the text.
  - Start time: "09:30", "9:30" or "9:30 AM"?
  - Length: 0.4 covers "every N in a text this rule book defines", but the card's length is never given as a text with an N. "45 min" or something else?
  - 10.4 and 10.5 then build on "the length text", which is undefined.
- No rule says a card shows the title, icon, priority, a tick control or step progress, or where the 3.3 edit controls live.
- Two literal implementers produce different strings and different screens. The header says "stop and ask", so a careful one stops here.

---

## MINOR

1. **T2b: which tick ends the timer is unchecked. [TLC]**
   - `EndsAsRuled` accepts the time of any tick by another device, not the winning `done` in the cache (6.3 rule 1: "that `done` time").
   - Mutant `t52` (rule 1 uses the earliest known tick, also an overruled one) passes `tA`, `tB`, `t0`, `tD3` and `tD30`. Its state count differs from the base (1,307,599 against 1,305,239), so behaviour really changed.
   - With `t52` a timer can run past the `done` time, which the T2b row excludes.
   - No shipped config gives one install two ticks from other devices: that needs three done-changes with two installs, or three installs with done-changes.
   - MINOR and not MAJOR because the REVIEW4 J2 mutants are now caught and this is a narrow remainder.
2. **T3: `max(now, E)` on a task switch under a jumping clock is in no shipped config. [TLC]**
   - Section 11 says it "is checked in the two one-install configs with jumping clocks". Both have one task, so `Switch` is never enabled there.
   - `t55` (switch starts at now) and `t74` (`E` per task, not per install) pass every shipped config I ran. `t55` passes `WaypointTimer_switch`; `t74` passes `WaypointTimer_switch` and `WaypointTimer_untick`.
   - My config `tJS` (1 install, 2 tasks, jumps, time 0–2, 3 starts) passes unmutated at 3,673,323 states and catches both by `NoOverlap`.
   - The model's `Switch` also differs from 6.1 when the clock went back: it uses `EndAt` even when no segment is written; 6.1 uses the greatest segment end.
3. **No property stops a local action on another task from ending the timer. [TLC]**
   - `t78` (ticking any task ends this install's timer) passes `WaypointTimer_switch`.
   - `LearnEndsOnlyIfDone` covers only ends that arrive by sync. The 6.2 sentence "A timer ends in exactly these ways" has no local counterpart in any config.
4. **The M2 row contradicts 5.3 for the last day. [read]**
   - M2: "Every such task is offered, except the task this install is timing and tasks on days before today."
   - 5.3: "no task is offered when D is 9999-12-31". The row lists two exceptions and omits this one.
   - Same kind of defect as REVIEW4 B3. I class it MINOR because 5.3 itself states the exclusion.
5. **1.12 step 1 can make a control dead. [read]**
   - 0.6 calls numbers equal by mathematical value. Section 2 allows only the integer form.
   - Scenario: the cache holds `len` = `4.8e2` from a non-conforming writer. The effective value is 0, shown as no length.
   - The user sets 480. Step 1 drops the write because 480 equals 4.8e2. Nothing is written and the card still shows no length.
   - The same happens for `prio` raw `1.0` and a `budget` array with `480.0`.
6. **3.9 has no rule for out-of-range input. [read]**
   - 3.3 clamps a length to 0–1440. 3.9 says only "write the whole `budget` array".
   - One implementer writes 2000 as typed. The array is then not allowed and all seven days fall back to 480. Another clamps. The logs and the screen differ.
7. **1.12 step 5 on a missing own log. [read]**
   - Step 2 treats a missing own log as length 0 and lets the edit go on.
   - Step 5 says "Append the line to the own log". Reading 1: create the file. Reading 2: the append fails, the action is dropped and the app enters "Folder unavailable".
8. **Typed text with an unpaired surrogate. [read]**
   - Windows and Android text is UTF-16, so pasted text can hold a lone surrogate.
   - 0.5 counts it as a character and 3.1 does not remove it. 1.12 step 4 cannot write it as UTF-8, and 1.3 (b2) makes such a line invalid.
   - Step 6 applies the edit to the cache without the validity test, so the cache differs from a rebuild (S1) until the next rebuild, when the title disappears.
9. **A rebuild interrupted by an unreadable log. [read]**
   - 1.9: "If that rebuild fails too, the app shows 'Cannot open local data' and exits."
   - 1.10: the app enters "Folder unavailable" when "a log cannot be read".
   - Reading 1: exit. Reading 2: the mode, showing a half-rebuilt cache. A careful reader takes "rebuild fails" as a cache failure and picks reading 2.
   - Also: 1.10's entry list has no "own log cannot be opened or created" (the repair step); only the parenthesis at the end implies it.
10. **"Any day can be reached" (10.2) against the day range 1970–9999 (section 2). [read]**
    - A task created in the view of 1969-12-31, or with the device date outside the range, gets a `place` that is not allowed. It then shows on the To-do list.
11. **A display rule sits inside "Known limits". [read]**
    - "Settings shows 'A device clock looks wrong' whenever `L` … is more than 600000 ahead" is normative and stands in a list of limits.
    - 10.2: "the lines of 1.9 and section 1's known limits". Reading 1: that one message. Reading 2: the bullet list of known limits is shown in Settings.
12. **Direction of the id tie-break after "descending". [read]**
    - 8.2: "ordered by `done` descending, then id". 5.5: "by `len` descending, then id".
    - Reading 1: id ascending, as in 4.1. Reading 2: descending carries over.
    - In 8.2 this changes which three samples are used when `done` times are equal, and so changes `U`.
13. **3.10 in "Folder unavailable" mode contradicts its own summary. [read]**
    - "Because every line is carried over, all tasks, segments and a running timer continue in `F`."
    - If the log holding the timed task's title is left out, the first read pass in `F` ends the timer by 6.3 rule 2, for good.
    - If the own log is left out, the run is gone and a new own log starts with a lower `(L, C)`.
    - The paragraph says only that left-out data "is not shown".
14. **One failed read locks editing for up to 30 seconds. [read]**
    - 1.10 has no retry. On Windows a sync tool or virus scanner holding a log open for a moment makes "a log cannot be read" true.
    - All edit controls are then disabled and the 6.5 question is hidden until the next 30-second attempt.
15. **Every read pass and every edit re-reads all bytes. [read]**
    - The resume test needs the CRC-32 of the first `pos` bytes of each log: all logs on every pass (every 30 s and on every file change, own appends included), and the whole own log on every edit (1.12 step 2).
    - Logs are never compacted. The cost grows without limit and is not stated.
16. **WaypointUndo models the 7.1 exception as a label only. [TLC + read]**
    - `Quiet` is "a change that gives no Undo" by definition. The day comparison that decides between `Local` and `Quiet` is not modelled.
    - Not modelled either: `before` = effective value, and Undo dropped by 1.12 step 1 (7.3).
    - U3's second sentence is therefore true by construction. `u21` (Quiet leaves the slot) survives as equivalent; `u22` (Quiet fills the slot) is caught only through the bookkeeping variable `last`.
17. **HARNESS layer 2 says WaypointUndo is "replayed … in full"; it cannot be. [read]**
    - The model allows `Quiet` on `len`. The core has no `len` change without an undo slot.
    - `Local` on `place` with values 1–3 must map to a day change and `Quiet` to a same-day change, for the same value pairs.
18. **HARNESS and STACK name three interfaces (time, folder, random). [read]**
    - SPEC also needs app-private storage: the install id (1.2), the stored folder (3.10), the snooze (6.5) and the lock (1.13). It needs the local date as well (0.1).
    - The snooze cannot live in the cache, which may be deleted at any time.
19. **N of "N damaged lines skipped" after a rebuild inside a pass. [read]**
    - 1.9: "the most recent read pass that started from an empty cache".
    - A pass that started with a cache and rebuilt it half-way (1.7): reading 1, N is updated; reading 2, it is not, and Settings shows a stale count.

---

## NITPICK

1. `WaypointStore_TTrace_1796669493.tla` and `.bin` (a TLC counterexample dump) are left in the spec folder.
2. `WaypointStore.tla` line 136 still says "devices 1 and 2 are clones (same install id), 3 is not"; only `MCIdPlain` and `MCIdTwins` exist.
3. 2.6 lists "(7.5)" as the only rule that reads invisible tasks; 6.3 rule 1 does too.
4. "Day total" (5.3, M1b) and "day line" (5.2) name the same thing.
5. 6.1 "including the one written by this edit" is redundant: a segment is written only when its end is now.
6. Section 3 says "Each action is one edit"; 3.10 and "Still working" (6.5) make none.
7. The snooze can attach to a later run with the same `start` (REVIEW4 nitpick 7, unchanged).
8. `DoneTimes` compares two fields set from the same expression in one record. It catches a mutated model and says nothing about the design.
9. "1 damaged lines skipped" for N = 1. Invalid lines met by later passes are never counted.
10. Whether random bytes are drawn for a segment id when no segment is written is not fixed. It matters only for a seeded test generator.
11. STACK's utf8proc row names NFC and lowercase; 0.5 also takes White_Space from "the Unicode library bundled with the app".
12. 1.12 step 6: whether the undo slot is filled when the cache transaction fails is not said; step 5 says it for its own failure.
13. No property checks that `c` restarts at 0 when the clock is ahead (`s25` survives). It does not affect S1–S4.

---

## Mutation coverage

Configs:
- Store, Move, Undo, `WaypointTimer_untick`, `WaypointTimer_switch`: as shipped.
- `tA`, `tB`, `t0`: 2 installs, 1 task, time 0–2, 1 start, 1 done-change, skew <<0,2>>, <<2,0>>, none; 103,195 states each.
- `tD3`, `tD30`: 2 installs, 1 task, time 0–1, 1 start, 3 done-changes, skew <<0,2>> and none; 1,305,239 states.
- `tJS`: 1 install, 2 tasks, jumps, time 0–2, 3 starts; 3,673,323 states.
- `tS2`: `WaypointTimer_switch2` with zero skew.
- `t0N`: `t0` with `NoDoubleCount` as the only invariant.

| Planted bug | Config | Result |
|---|---|---|
| s21 no install-id tie-break | Store / clones | caught, CacheIsFold (evaluation error) / pass (equivalent: one id) |
| s22 sync delivers only the first line of a foreign log | Store, clones | caught, Converges |
| s23 `(L, C)` is the smallest stamp in the cache | Store / clones | caught, ClockCovers / pass (equivalent: one key) |
| s24 stamp order ignores `c` | Store, clones | caught, CacheIsFold |
| s25 `c` not reset to 0 when the clock is ahead | Store, clones | survives (equivalent for S1–S4; nitpick 13) |
| s26 a write from another id always replaces | Store, clones | caught, CacheIsFold |
| m21 Move sets a start time | Move | caught, OfferSound |
| m22 blue destination test uses the source day's budget | Move | caught, BlueExact |
| m23 load skips tasks with a start time | Move | caught, LoadCountsAll |
| m24 blue needs `dst > 0` | Move | caught, BlueExact |
| m25 Move offered on the last day | Move | caught, BlueExact (evaluation error) |
| m26 tasks with a start time offered | Move | caught, OfferSound |
| u21 a no-Undo change leaves the slot | Undo | survives (equivalent: the stamp test hides it) |
| u22 a no-Undo change fills the slot | Undo | caught, UndoFresh |
| u23 a same-stamp write updates the slot's `after` | Undo | caught, UndoFresh |
| u24 Undo possible when not on offer | Undo | caught, UndoRestores (evaluation error) |
| u25 a remote write of the same value keeps the stamp | Undo | caught, UndoFresh |
| t31 tick writes `done = 0` (REVIEW4 survivor) | tA, tB, t0 | caught, DoneTimes |
| t33 rule 3 ends at 0 (REVIEW4 survivor) | tA, tB, t0 | caught, EndsAsRuled |
| t34 rule 1 ends at 0 (REVIEW4 survivor) | tA, tB, t0 | caught, EndsAsRuled |
| t39 clock not advanced on reading a tick (REVIEW4 survivor) | tA, tB, t0, tD3 | survives in the timer model; the same bug is caught in the store model (S2) |
| t52 rule 1 uses the earliest known tick | tA, tB, t0, tD3, tD30 | **survives** (minor 1) |
| t55 switch starts at now, no `E` | WaypointTimer_switch, tS2 / tJS | **survives** / caught, NoOverlap (minor 2) |
| t56 correction beyond elapsed time | tA, tB, t0, WaypointTimer_untick | caught, EndsAsRuled |
| t64 switch writes no segment | WaypointTimer_switch, tS2 | caught, Exact |
| t69 rule 3 fires on an equal stamp | tA, tB, t0 | caught, EndsAsRuled |
| t70 published run has the wrong start | tA, tB / t0 | caught, RunPublished / pass (equivalent without skew) |
| t74 `E` per task instead of per install | WaypointTimer_switch, WaypointTimer_untick / tJS | **survives** / caught, NoOverlap (minor 2) |
| t75 switch keeps the old run's stamp | WaypointTimer_switch, tS2 | survives; not a product bug (1.12 gives every edit a new stamp, and one timer still remains) |
| t76 switch onto a done task | WaypointTimer_switch | caught, RunningNotDone |
| t78 ticking any task ends the timer | WaypointTimer_switch | **survives** (minor 3) |
| t79 measured time is a sum, not a union | t0N | caught, NoDoubleCount |
| t80 start back-dated | t0N | caught, NoDoubleCount |
| t81 rule 3 ends at now | t0N | pass (T7 does not depend on it; `EndsAsRuled` catches it, REVIEW4 t04) |
| t82 un-tick also ends the timer | WaypointTimer_untick | survives (equivalent: a timed task is never done) |
| t83 `run = null` not published after rule 1 | tA | caught, RunPublished |

In total 36 planted bugs, 32 of them new. Real survivors: t52, t55 and t74 outside a jump config with two tasks, and t78.

---

## REVIEW4.md status

| # | Status | Reason |
|---|---|---|
| B1 resume test skips a line | Fixed | `head` is the CRC-32 of all bytes before `pos`. A failed test or a vanished log rebuilds the cache. The rebuild rule introduces this review's B1. |
| B2 U3 false for create | Fixed | The U3 row and 7.1 exclude the `place` write of 3.2. |
| B3 M2 "every such task" | Partly | The row names the timed task and past days. 9999-12-31 is still missing (minor 4). |
| J1 step 2 never terminates | Fixed | A missing log has length 0 and passes with `pos` = 0. A log that is not caught up stops the action and runs repair and a read pass. Leftover: minor 7. |
| J2 T2b only an upper bound | Fixed | `ends` records the wanted `x`; t31, t33 and t34 are caught. Narrow remainder: minor 1. |
| J3 S3 for shared ids | Fixed | The S3 row and the clones row no longer claim it; `WriteWins` is not in the clones config. |
| J4 order of writes in `w` | Fixed | 1.12 step 4 and the section 3 header. Every multi-write action has one order. |
| J5 no way out of "Folder unavailable" | Fixed | Settings stays usable; 3.10 works in the mode. New gap: minor 13. |
| Minor 1 `max(now, E)` dead code | Partly | `jumpsU` covers un-tick and restart under jumps. Switching under jumps is uncovered (minor 2). |
| Minor 2 T1/T6 while a write failed | Fixed | Rows say "that can make edits"; a known limit states it. |
| Minor 3 step 5 contradiction | Fixed | "Treats the action as not done", and the later apply is stated. |
| Minor 4 Undo dropped by step 1 | Fixed | 7.3 empties the slot in that case; section 3 names the exception. Not modelled (minor 16). |
| Minor 5 copy-name collision | Fixed | `-<k>` suffix. |
| Minor 6 rule 1 against 2.6 | Fixed | "Whether or not the task is visible". 2.6's cross-reference is incomplete (nitpick 3). |
| Minor 7 clock read in step 3 | Fixed | Step 3 uses the action's "now". |
| Minor 8 validity leftovers | Fixed | 1.3 (b2) and (c); `prio` and `part` are integers. |
| Minor 9 cache edge cases | Fixed | N is in the cache; a second failure exits; a shrunk or vanished log rebuilds. Leftovers: minors 9 and 19. |
| Minor 10 display gaps | Fixed | 10.5, the last line of 10.4, and "Use N" in 0.4. |
| Minor 11 edits against read passes | Fixed | 0.1 runs them one at a time; step 2 no longer loops back. |
| Minor 12 Undo model and 7.1 | Partly | `Quiet` was added, as a label only (minor 16). |
| Minor 13 parts of 6.3 not modelled | Fixed | `Switch` is modelled. The order of the tests and "greatest stamp" are now declared as not separately checked. |
| Minor 14 HARNESS and STACK | Fixed | The timer is not replayed, SQLite is the stated exception, and the third table exists. New: minors 17 and 18. |
| Minor 15 read-only folder flaps | Fixed | The repair opens the own log for appending, so the mode stays. |

Verdict: 1 blockers, 1 majors, 19 minors, 13 nitpicks
