# Waypoint spec: seventh adversarial review

No blocker. One major: no rule defines how the Day view names the day it shows (nor the part headings), although section 10 claims to fix all content. REVIEW6's major (T2b correction clause) is fixed: both of its surviving mutants are now caught by `CorrectEndsAtM`. The rest are 11 minors (four content/behaviour ambiguities, three undefined cases, three model-coverage gaps, one HARNESS gap) and 8 nitpicks.

Nothing in `/home/user/erga-spec/` was modified. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review7/`: `base/` (copies and outputs of the reruns), `cfgs/` (my configs), `m/<name>/` (one folder per mutant with TLC output), `mut.py`, `muts1.py`–`muts5.py`.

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
| WaypointTimer_jumpsS | 3,743,211, pass. Reproduced. |
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Constants and property lists in each `.cfg` match the table. |

- TLC reports version 2026.12.06, as section 11 says.
- Every "checked" row has its property in at least one `.cfg`. `StampFresh` is in `WaypointStore` and `_clones`; `CorrectEndsAtM` is in `_untick`, `_switch`, `_ticks`, as section 11 says.
- The exceptions to "checked means checked" are minors 8, 9 and 10.

---

## BLOCKER

None found.

- I tried each row S1–S5, M1–M4, T1–T7, U1–U4 against first run, crashes at each step of 1.12, failed appends and flushes, clock values out of range, cloned installs, conflict copies, damaged lines, logs that vanish, shrink or are replaced (including remove-then-rename), cache rebuilds, folder changes back and forth, invisible tasks, invalid field values, midnight, and concurrent edits.
- Every break I could construct is declared in the row, in a "known limits" list, or in the exclusions for shared install ids.

---

## MAJOR

**1. No rule says how the Day view shows which day it is on, or what the four parts are called. [read]**
- Rules: 10.2, 4.2, 2.1, section 10 opening ("These rules fix the content"), STACK ("All text comes from the core").
- 10.2 gives the Day view "one day (4.2) with its day line" and three controls. Nothing gives the text that names the date ("Monday", "7 December 2026", "2026-12-07", "Today").
- 4.2 lists "parts 0, 1, 2, 3". 2.1 explains them as "0 anytime, 1 morning, 2 afternoon, 3 evening", but no rule says a part has a heading or what its text is. 3.2 needs all four parts to be shown, since a task is created "inside a part".
- By contrast the To-do group names (4.1), priority names (10.7) and weekday names (0.1) are defined.
- Two literal implementers produce different strings on the main screen. A user cannot tell which day they are planning without the date.
- Why MAJOR and not MINOR: same kind of gap as REVIEW5 J1 (card contents), on the app's main view. It is borderline only if the design canvas is taken to carry text content, which section 10 says it does not.
- Smaller cases of the same gap: the label and confirm control of the 6.5 number field, and what Settings shows for the folder.

---

## MINOR

1. **The 6.3 edit has no defined "now" and no defined place in the action queue. [read]**
   - Rules: 0.1 ("one clock reading taken at the start of the user action or read pass"), 1.8 ("After each read pass the rules … (6.3) are evaluated"), 6.3 rule 2 (`x` = now), 1.12 step 3 ("the action's 'now'").
   - The 6.3 edit is neither a user action nor inside the read pass.
   - Reading A: it uses the read pass's reading and runs before any waiting user action. Reading B: it takes a new reading, and a user action queued during the pass runs first.
   - Scenario: C ticked X at 10:05. A's pass applies that line at 10:30 while the user taps Stop. Under A the segment ends at 10:05; under B at 10:30. Different lines in the log.
   - Even without a queued action, the stamp `l` and rule 2's `end` differ by the duration of the pass.
   - MINOR and not MAJOR because the window is one read pass and no guarantee is affected.

2. **6.5 does not say what an out-of-range `m` does. [read]**
   - Sentence: "a number field `m`, integer, 0 ≤ `m` ≤ elapsed minutes: end with `x = run.start + m × 60000`."
   - 3.3 and 3.9 clamp explicitly; 6.5 does not.
   - Reading A: an `m` above elapsed minutes is refused, no edit. Reading B: it is accepted, and 6.2's `min(x, now)` ends the timer at now. One writes a line, the other does not.
   - Reachable without a typo: the clock is set back between display and submit, so elapsed minutes shrink.

3. **"The task view shows the same task with controls for …" has two readings. [read]**
   - Rule: 10.7, last paragraph.
   - Reading A: the task view has exactly the listed controls (3.3, 3.7, 3.5, steps). No tick control, no Start/Stop, no texts.
   - Reading B: "the same task" means everything the card shows (tick control, timer control of 10.3, texts 1–4) plus the listed controls.
   - The difference is whether a task can be ticked or timed from its task view, and whether the "Changed from N · Undo" line of 7.5 (defined "on the task's card") is visible after editing the length there.

4. **"The large timer display" is used without definition. [read]**
   - Rule: 10.4 ("The large timer display shows `M:SS`").
   - Reading A: it is part of the running card, so it is visible only when that card is in the current view. Reading B: it is a separate element shown in every view while this install's run is not null.
   - Undefined in both readings: whether it is shown when the run is on a done or invisible task (10.3 says there is then no running card).

5. **No closing rule for the panel (5.3) or the opened note (8.5). [read]**
   - 10.7 got "the view closes" this round; the two other transient surfaces did not.
   - Scenario: the panel is open on D; a read pass applies a line that makes D fit. 5.6 says the panel "is recomputed". Reading A: an empty panel stays open. Reading B: it closes.
   - Same for the note: the task is ticked or deleted on another device while "Use N / Keep N'" is open. "Use N" would then write `len` on a done or invisible task, or not, depending on the implementer.

6. **Typed or pasted text with line breaks or control characters is undefined. [read]**
   - Rules: 0.3 (only surrogates are handled), 3.1 (only white space at the ends is removed).
   - A pasted title "Buy milk\nCall Sam" is stored with the `\n` by a literal implementer. Windows and Android single-line fields treat a pasted line break differently (cut, replace by space, keep) before the core sees the text.
   - Result: the same paste gives different `title` bytes on the two platforms, and different keys in 8.1 only after white-space folding.

7. **0.4 says "every N in a text this rule book defines"; 1.9's N is a count. [read]**
   - Literal reading of 0.4 turns "N damaged lines skipped" into "5 min damaged lines skipped".
   - The example "1 damaged line skipped" shows the intended form, so a careful reader resolves it; the rule text does not.

8. **M2's "lands on the next day" is still only thinly checked. [TLC]**
   - Rules: M2 row, section 11 row `WaypointMove_3days` ("can fail only with three days").
   - Mutant `md`: Move skips the next day when that day is itself over, and lands on the day after. It passes `WaypointMove` (27,000) and `WaypointMove_3days` (1,764).
   - Cause: with budgets 2, 3, 2 and two tasks of length ≤ 2, two consecutive days can never both be over. Three tasks are not enough either (my `move33`, 74,088 states, mutant passes).
   - With budgets 1, 1, 2 and two tasks (my `move3b`, 1,764 states, base passes) the mutant is caught by `OfferSound`.

9. **The un-tick half of `TickEndsOnlyOwn` cannot fail in any shipped config. [TLC]**
   - The property's comment says "A local tick or un-tick ends this device's timer only when it is a tick … of the very task being timed".
   - Mutant `tc`: un-ticking any other task ends the running timer. It passes `_untick`, `_switch`, `_ticks` with unchanged state counts, because un-ticking another task needs two tasks and two done-changes; the configs that have the property have one task or one done-change.
   - The big two-task configs do not list the property. With their property set on a small two-task config (`tU2big`) the mutant also passes.
   - In my `tU2` (1 install, 2 tasks, 2 starts, 2 done-changes, 29,915 states) it is caught by `TickEndsOnlyOwn`.

10. **Visibility is not in `WaypointMove`, and this is not declared. [read]**
    - M1b: "Day totals count every visible task on the day, done or not — checked". M2 also depends on "visible".
    - The model has no deleted or untitled task. A core that counts deleted tasks in the load, or offers them, passes everything.
    - The "Not in the model" line under the M table lists 5.5, `at`, the own-run condition and "today or later" only.

11. **HARNESS layer 4 asserts S4 and T6 at the end of runs whose faults lose lines. [read]**
    - Fault list: "lines are damaged on disk", a log "is replaced by a different one of the same name", a folder change "with … unreadable logs".
    - SPEC's known limits say such lines survive only in caches that applied them earlier. S4's premise ("every install eventually reads every line") is then false, and T6's premise can be too.
    - The exclusion paragraph added this round covers S3, T1, T6 (no edits), T4 and U3, but not S4 or T6 after lost lines. The simulator would report false failures or be weakened ad hoc.

---

## NITPICK

1. **"First run" is not defined, and a crash inside it sticks.** 1.1 creates `logs` "at first run", 1.2 generates the id "at first run". If the app dies after storing the id and before creating the folder, a literal later start is not a first run: the folder is never created, and 3.10 step 1 refuses it. The window is tiny.
2. **Section 11, `WaypointMove_sourceonly` row says "same".** Since the `_3days` row was inserted above it, "same" reads as 2 tasks and 3 days; the `.cfg` has 3 tasks and 2 days.
3. **HARNESS's folder interface has no "create folder" or "can write" operation.** It lists "list, read, append, flush, copy". 1.1 and 3.10 step 1 need both, and STACK says no rule is implemented in an interface.
4. **HARNESS layer 2 says the timer driver "asserts the model's invariants".** `CorrectEndsAtM`, `LearnEndsAtWinner` and `TickEndsOnlyOwn` are action properties, not invariants. The harness half of REVIEW6 major 1 is therefore not addressed in words.
5. **The new T4 limit says "another install's log".** The same effect arises when the missing file is a conflict copy or a `.from-` copy carrying this install's own id.
6. **3.10 leftovers.**
   - How `<now>` is written in the copy name is still not said (REVIEW6 nitpick 9).
   - A same-name file in `F` that cannot be read for the byte comparison has no rule.
   - A current folder that cannot be listed is not mentioned (implied: nothing is copied).
   - The paragraph after step 3 now says the same thing twice ("logs left out" and "any log left out because it could not be read").
   - Each switch into a folder whose own log differs adds a full copy that syncs to every device and is never removed.
7. **1.7 with an unreadable own log.** Whether the pass goes on to other logs is still not said (REVIEW6 nitpick 5).
8. **Old nitpicks still open.** `DoneTimes` compares two fields set together (REVIEW5 nitpick 8); "each action is one edit" against 3.10 and "Still working"; the snooze can attach to a later run with the same start; order of random draws when no segment is written; `c` restart unchecked.

---

## Mutation coverage

Configs: shipped small configs, plus mine:
- `tU2`: 1 install, 2 tasks, time 0–2, 2 starts, 2 done-changes, all properties; 29,915 states.
- `tU2big`: as `tU2` with the property set of the big configs.
- `tA`: 2 installs (skew 0, 2), 1 task, time 0–2, 1 start, 1 done-change; 103,195 states.
- `tJ1`: 1 install, jumps, 1 task, time 0–2, 2 starts, 1 done-change; 73,560 states.
- `move33`: 3 tasks, 3 days, budgets 2, 3, 2. `move3b`: 2 tasks, 3 days, budgets 1, 1, 2.

| Planted bug | Config | Result |
|---|---|---|
| sa stamp from the written field only (REVIEW6 s3) | Store / clones | caught, StampFresh / pass (one key: equivalent) |
| sb `L` from the whole cache, `C` from an entry picked by `l` alone | Store / clones | caught, StampFresh / pass (equivalent) |
| sc stamp ignores entries written by other ids | Store / clones | caught, StampFresh / pass (one id: equivalent) |
| sd merge order `l`, id, `c` | Store / clones | caught, ClockCovers / pass (equivalent) |
| se R1 off by one (last own line need not be applied) | Store / clones | caught, WriteWins / pass (S3 not claimed for clones) |
| ma weekday ignored, every day uses Monday's budget | Move, 3days | caught, LoadCountsAll |
| mb "over" for offers ignores done tasks | Move, 3days | caught, OfferComplete |
| mc To-do tasks counted on the first day | Move, 3days | caught, LoadCountsAll |
| md Move skips an over next day | Move, 3days, move33 / move3b | **survives** / caught, OfferSound (minor 8) |
| me blue ignores done tasks on the destination | Move / 3days | caught, BlueExact / pass |
| mf ticking a task clears its start time | Move, 3days | survives (no M row speaks about ticking) |
| ua one undo slot per task: a change of one field empties the other's slot | Undo | survives (no U row speaks about it; 7.1 only) |
| ub a same-value write is not dropped and fills the slot | Undo | survives (no U row speaks about it; 7.1 "slot is left as it is" is unchecked) |
| uc `place` slot filled only when moving one way | Undo | caught, OfferedAfterChange |
| ud Undo of `place` restores the day but not the exact value | Undo | caught, UndoRestores |
| ue a date change also reverts every offered change | Undo | survives (U4 speaks of offers only; section 9 is not a guarantee) |
| uf a remote write of the same value re-arms the slot | Undo | caught, UndoFresh |
| ta correction ignored, ends at now (REVIEW6 t8) | _untick, _switch, _ticks, tU2, tA | caught, CorrectEndsAtM |
| tb correction ends one unit late (REVIEW6 t9) | same five | caught, CorrectEndsAtM |
| tc un-ticking another task ends the timer | _untick, _switch, _ticks, tA, tU2big / tU2 | **survives** / caught, TickEndsOnlyOwn (minor 9) |
| td start leaves a gap after the last segment | _untick, _switch, tU2 / tA, _ticks | caught, Exact / pass (one start) |
| te `run` set to null only when a segment is written | all five | caught, RunningNotDone |
| tf a tick dated before the timer's start is ignored | tA, _ticks / one-install configs | caught, RunningNotDone / pass |
| tg rule 3 only when the other run started later | tA, _ticks / one-install configs | caught, OneTimer / pass |
| th rule 1 passes `min(done, now)` as the wanted end | tA, _ticks | caught, EndsAsRuled |
| tj switch: `E` counts only this edit's segment | _switch, tJ1 / _jumpsS | pass (equivalent without jumps or with one task) / caught, NoOverlap |
| tk Stop after a backward jump writes a one-unit segment | _untick, tJ1 | survives (declared: T2b and T4 are not claimed with jumping clocks) |

In total 27 planted bugs, 23 of them new. Real survivors: `md` (minor 8) and `tc` (minor 9). `ua`, `ub`, `ue`, `mf` change behaviour that no guarantee row covers.

---

## REVIEW6.md status

| # | Status | Reason |
|---|---|---|
| Major 1 T2b correction clause unchecked | Fixed | `CorrectEndsAtM` is in `_untick`, `_switch`, `_ticks`; mutants t8 and t9 (`ta`, `tb`) are caught in all of them. HARNESS wording not updated: nitpick 4. |
| Minor 1 rebuild with a log absent ends a timer | Fixed (documented) | New known limit in section 6; the T4 row refers to it; HARNESS excludes T4 there. Wording gap: nitpick 5. |
| Minor 2 U3 exceptions from steps 5 and 6 | Fixed | The row now requires "without a failure in step 5 or 6". |
| Minor 3 U3 "creating a task" marked checked | Fixed | The row says it is not in the model; section 11 lists it and explains value 1. |
| Minor 4 `pos` and `head` not reset | Fixed | 1.7: "has its `pos` and `head` set to 0". |
| Minor 5 3.10 unreadable log | Fixed | "A log of the current folder that cannot be read is left out." Leftovers: nitpick 6. |
| Minor 6 nobody creates the default folder | Fixed | 1.1: "created at first run if it does not exist". Crash window: nitpick 1. |
| Minor 7 view on later starts | Fixed | 10.1: every start opens the Day view on today. |
| Minor 8 task view on an invisible task | Fixed | 10.7: the view closes. The panel and the note have no such rule: minor 5. |
| Minor 9 panel offer content | Fixed | 5.3: title and length text, then the lines and button. |
| Minor 10 10.3/10.4/10.5 collision | Fixed | "Running card" is defined only while `done` is null; a done card follows 10.5. The large timer display is still loose: minor 4. |
| Minor 11 one stamp across fields unchecked | Fixed | `StampFresh` catches s3 (`sa`) and two variants (`sb`, `sc`). |
| Minor 12 "next day" cannot fail at two days | Partly | `_3days` catches the unconditional variant; the conditional one (`md`) survives: minor 8. |
| Minor 13 HARNESS layer 4 fault list | Fixed | Vanishing, shrinking, replaced and unreadable logs and folder changes are listed. |
| Minor 14 HARNESS asserts where SPEC does not claim | Partly | Exclusions added for S3, T1, T6, T4, U3. S4 and T6 after lost lines are missing: minor 11. |
| Nitpick 1 section 11 overstates the small-config properties | Fixed | Each property is now listed with the configs where it can fail (but see minor 9). |
| Nitpick 2 stale text | Fixed | |
| Nitpick 3 no property distinguishes the changed `Switch` line | Not fixed | Declared in section 11. |
| Nitpick 4 0.4 for N = 0 | Fixed | "so 0 is '0 min'". |
| Nitpick 5 own log unreadable mid-pass | Not fixed | Nitpick 7. |
| Nitpick 6 STACK harness table | Fixed | Four interfaces. |
| Nitpick 7 two terms for private storage | Fixed | 1.1 and 1.2 both say app-private storage and name `logs`. |
| Nitpick 8 "now" for display | Fixed | 0.1. The 6.3 edit's "now" is still open: minor 1. |
| Nitpick 9 3.10 details | Not fixed | Nitpick 6. |

Verdict: 0 blockers, 1 majors, 11 minors, 8 nitpicks
