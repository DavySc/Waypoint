# Waypoint spec: eleventh adversarial review

One blocker, no majors, 6 minors, 6 nitpicks. REVIEW10's blocker is fixed for the scenario it reported, but the new limit names only one of the ways an unapplied own line can be lost; the others still break T3 and T4 outside every stated exception. Both REVIEW10 majors are fixed. All six minors come from the rewritten 0.7 or its HARNESS counterpart.

Nothing in `/home/user/erga-spec/` was modified. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review11/`: `base/` (copies and rerun outputs), `cfgs/` (my configs), `m/<name>/` (one folder per mutant with TLC output), `muts.py`, `muts2.py`, `muts.log`, `muts2.log`, `muts3.log`.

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
| WaypointTimer_jumpsD (new) | 613,341, pass. Reproduced. |
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Constants and property lists in each `.cfg` match the table. |

- TLC reports version 2026.12.06, as section 11 says.
- Every "checked" row has its property in at least one `.cfg`.
- `BoundR` and `BoundD` are each used by one config only, as section 11 says.
- `_jumpsD` does what it was added for: REVIEW10's surviving mutant (`E` ignores segments written by rule 1) now fails `NoOverlap` there.
- One table entry is wrong: the `_jumpsD` row lists T6, which cannot fail there (nitpick 1).

---

## BLOCKER

**1. An own line that was written and not yet applied can be lost without a folder change; T3 and T4 then fail outside every stated exception. [read]**

- Rules: 1.7 (resume test), 1.8 (repair), 1.12 steps 5 and 6, rows S3, T3, T4, T4b, the section 1 limit on lost own lines, the section 1 limit on damaged lines, HARNESS layer 4.
- What the limit now says. It names two cases and closes with "In both cases it goes on without those lines":
  - lines the install knew, lost from the folder, "once its cache is rebuilt";
  - a line "written and not yet applied … when the folder was then changed without that log (3.10 step 2)".
- What is missing: a line written and not yet applied that is lost any other way (damaged on disk, own log shrunk, replaced or vanished). No rebuild and no folder change are needed, so neither case applies.
- Scenario A (damaged line; T3):
  1. Installs A and B share a folder. A's timer runs on X since 9:00.
  2. At 9:30 the user taps Stop on A. The line L1 (segment g1 = [9:00, 9:30) by A, `run = null`) is appended and flushed. The app dies before step 6.
  3. The sync tool carries A's log to B. B applies L1 and holds g1.
  4. On A's disk a byte of L1 is damaged (the first known limit of section 1 allows this).
  5. A starts. The repair does nothing. The read pass finds L1 invalid and skips it. The cache still says the timer runs.
  6. At 10:00 the user taps Stop. The own log is caught up, so step 2 passes. A writes g2 = [9:00, 10:00) by A. It syncs to B.
  7. B now holds g1 and g2, both `by` A, overlapping, for good. A never gets g1.
- Scenario B (log vanishes and comes back; T3 and T4 on A itself):
  1. Steps 1 and 2 as above.
  2. A's own log vanishes from the folder while the app is closed.
  3. A starts. The repair creates an empty own log (1.8). The resume test fails and `pos` goes to 0. The timer still runs.
  4. At 10:00 Stop writes g2 = [9:00, 10:00).
  5. The old log comes back. The sync tool keeps it as a conflict copy, which is an own-id log (1.7). The next read pass applies L1.
  6. A holds g1 and g2 overlapping, and has 90 minutes recorded for a timer that ran 60.
- What is false:
  - T3 "One install's segments never overlap (except after the known limit on lost own lines)": neither case of the limit applies.
  - T4 "an install never records time its timer did not run" (scenario B).
  - S3 in the sense the model checks it (`WriteWins`): with a title edit in place of Stop in scenario B, the old own line is applied late and is not what A shows.
- HARNESS layer 4 injects every ingredient: death "after the flush and before the cache update", "lines are damaged on disk", "a log vanishes from the folder and comes back". It excludes S3, T3, T4 and T4b only for a rebuilt cache or a folder change, so the simulator would fail.
- Why BLOCKER: stated guarantees are false outside their stated exceptions. A generous reader could stretch the limit's opening clause to cover it; the HARNESS text cannot be read that way. The practical weight is small (measured minutes are not inflated, since 6.4 takes the union). I was unsure between BLOCKER and MINOR and took the more severe, as REVIEW10 did for the same family.
- Fix: one clause. In the limit and in the HARNESS exclusion, replace "when the folder was then changed without that log" by "when that line could then no longer be read from the own log (damaged, or the log lost, shrunk, replaced or left out at a folder change)".

---

## MAJOR

None.

- Both REVIEW10 majors are closed by the new 0.7.
- I looked for a main-path split in 0.7 (edit then close, edit then tap a control, Enter, Save, two budgets in a row, background, window close) and found each of them determinate.
- The splits I did find are on side paths and are listed as minors.

---

## MINOR

1. **After a commit that stops at 1.12 step 2, the order of "repair and read pass" and "the other action" is not fixed; the field can then outlive its view. [read]**
   - Sentences: 0.7 "committed immediately before any other user action … the other action then runs on what the commit left"; 1.12 step 2 "the app runs 'repair' and 'read pass' of 1.8 as soon as the current action or read pass has ended".
   - Scenario: the sync tool has touched the own log. The user types a new title and taps Start. The commit stops at step 2.
     - Reading A (1.12: repair and pass right after the commit action): Start then succeeds and writes a line.
     - Reading B (0.7: nothing between the commit and the other action): Start also stops at step 2; no timer runs.
   - Same hole, second effect: if the other action was "close the view", the field "stays dirty with its content", but a view closed by the user is not in the discard list. Read literally, the invisible field is committed before the user's next tap anywhere. Another implementer drops it with the view.
   - If a second field becomes dirty meanwhile, the order of the two commits is not given.

2. **Which field a dirty create input is after navigation. [read]**
   - Sentences: 0.7 "A dirty create input or 6.5 field is left alone by other user actions"; 10.2 "Each part of the Day view and the To-do view has an input for creating a task".
   - Scenario: on Monday the user types "Buy milk" in the Morning input, taps "next day", presses Enter.
     - Reading A (the Day view has four inputs): the text is still there; the task is created on Tuesday.
     - Reading B (an input belongs to the day shown): Tuesday's input is empty and Enter does nothing; Monday's keeps the text.
   - Same for the step input: type, close the task view of X, open the task view of Y. Under A the text shows in Y and Enter creates a step on Y.
   - A careful reader takes A for the Day view; for the task view both are plausible. The logs differ (`place.day`, `task`). This is REVIEW10 nitpick 6, now with a rule that makes it matter.

3. **A non-digit typed into a number field: dirty or not. [read]**
   - Sentences: 0.7 "After every change the user makes to it (typing, pasting, deleting…)" and "A field is dirty from the moment the user changes its content".
   - Scenario: the length field shows "30"; the user types "x" (content stays "30"). The phone sets the length to 45. The user closes the view.
     - Reading A (the content did not change, so the field is not dirty): the field shows 45; nothing is written.
     - Reading B (typing is a change): the field keeps "30" and the commit writes `len = 30`, undoing the phone's edit.
   - Under B, with a raw invalid `len`, the same keystroke writes `len = 0` and shows "Changed from no length · Undo".

4. **The other action when the commit removed its control. [read]**
   - Sentence: 0.7 "the other action then runs on what the commit left". Only 5.6 says what a tap does when its target is gone.
   - Scenario: the task view of X shows the opened note "Use 50" / "Keep 30". The user types "50" in the length field and taps "Keep". The commit writes `len = 50`; 8.4 now gives no note, so 8.5 closes the opened note.
     - Reading A (the control is gone, the tap does nothing): one line.
     - Reading B (the tap that was made is carried out): a second line, `kept = 50`.

5. **A dirty step-title field whose step disappears. [read]**
   - The discard list of 0.7 has "when the app itself closes its view (10.7)" only. A step deleted on another device vanishes from the list (2.6) while the task view stays open.
   - Scenario: the user is typing in the title field of step S; a read pass brings `deleted = true` for S; the user taps elsewhere.
     - Reading A (literal: the field is dirty and is committed): a `title` write to the deleted step.
     - Reading B (the field went with its row): nothing is written.

6. **HARNESS says 0.7 is tested in the core, but no layer drives it. [read]**
   - HARNESS "Not covered": "The rules for fields (`SPEC.md` 0.7) are in the core and are tested there."
   - Layer 3's generator lists "user actions (section 3, 5.6, 6, 7.3, 8.5) and read passes". Layer 4 lists faults. Neither names content changes, Enter, Save, implicit commits or discards.
   - Minors 1 to 5 sit exactly where a second implementation (the layer 3 reference model) would be needed to notice a difference. Rest of REVIEW10 minor 4.

---

## NITPICK

1. **`_jumpsD` row lists T6. [TLC]** `BoundD` lets the second install publish no run, so `OneTimer` cannot fail. Mutant `tN99` (rule 3 never fires) passes `_jumpsD` with the same 613,341 states. Other rows say "cannot fail here"; this one should.
2. **`_jumpsR.cfg` still lists `LearnEndsAtWinner`, `TickEndsOnlyOwn`, `CorrectEndsAtM`.** The first two cannot fail with no done-changes; section 11 names four other configs for the third. REVIEW10 nitpick 1, half fixed (the row now says "2 starts").
3. **Same-day `place` write that fails in step 5.** 1.12 says "no undo slot is filled"; 7.1 says such a write "empties the slot instead". Not said whether a failed one empties it. "Treats the action as not done" suggests no.
4. **Fields in "Folder unavailable" mode.** 1.10 disables "every control that would make an edit". Not said outright that this includes fields; if typing is allowed, a commit there never reaches 1.12 and 0.7 gives "not dirty".
5. **6.5 field and long timers.** A number field holds four digits; elapsed minutes pass 9999 after a week. A correction above 9999 cannot be entered.
6. **3.10 there and back.** Each round trip adds a `.from-` copy of the own log to both folders; nothing ever removes one. Harmless for the cache, not mentioned under "Logs are never compacted".

---

## Mutation coverage

Configs: the shipped small configs, plus mine in `cfgs/` (the base model passes all four):
- `tA`: 2 installs (skew 0, 2), 1 task, time 0–2, 1 start, 1 done-change, all properties; 103,195 states.
- `tB`: 2 installs (skew 0, 2), 2 tasks, time 0–1, 1 start, no done-change; 9,378 states.
- `tC`: as `tB` with 1 done-change; 264,966 states.
- `tJ1`: 1 install, jumps, 1 task, time 0–1, 2 starts; 5,241 states.

| Planted bug | Config | Result |
|---|---|---|
| tK `E` ignores segments written by rule 1 (REVIEW10 survivor, to verify the fix) | _jumpsD / _jumpsR, _ticks | caught, NoOverlap / pass |
| tN1 `E` ignores segments written by a correction | tJ1, _jumpsR, _jumpsS / _untick | caught, NoOverlap / pass (equivalent without jumps) |
| tN84 `E` ignores segments written by a switch | _jumpsS / _switch, _jumpsD | caught, NoOverlap / pass |
| tN90 `E` ignores segments written by a local tick | _jumpsD / _twotasks, _untick | caught, NoOverlap / pass (equivalent without jumps) |
| tN57 `E` is the greatest start, not the greatest end | tJ1, _jumpsR / _untick | caught, NoOverlap / pass (equivalent without jumps) |
| tN76 `E` off by one (start one unit before the last end) | tJ1, _jumpsR, _jumpsD / _untick | caught, NoOverlap / pass (equivalent without jumps) |
| tN52 a segment ended by rule 3 is booked on the other install | tA, tB / _jumpsR | caught, Exact / caught, NoOverlap |
| tN31 rule 1 ends at the latest tick by time, not the winning one | _ticks / tA | caught, EndsAsRuled / pass (one done-change) |
| tN62 the winning `done` value is chosen by time, not stamp | tA, _ticks, _untick, _twotasks | survives (the properties use the same `Winner`; merge order is the store model's job, S1) |
| tN60 a switch starts the new run one unit late | _switch, _twotasks / _jumpsS | caught, Exact / pass (T4 not claimed with jumps) |
| tN81 rule 3 ends at now when the other run is on another task | tB, tC / tA | caught, EndsAsRuled / pass (one task) |
| tN86 rule 3 skipped when the other run's task is known done | tC / tA, _ticks, _jumpsD | caught, OneTimer / pass (one task, or no second run) |
| tN98 rule 1 never fires (is T1 live in `_jumpsD`?) | _jumpsD | caught, RunningNotDone |
| tN99 rule 3 never fires (is T6 live in `_jumpsD`?) | _jumpsD / _jumpsR | **pass** (T6 vacuous there, nitpick 1) / caught, OneTimer |
| sL an own line always overwrites the cache entry | Store, clones | survives (equivalent under R1 and R2: an own line is always the greatest when applied) |
| sN `C` is the greatest `c` of any entry, not that of the greatest `(l, c)` | Store, clones | survives (stamps stay fresh, S1–S4 hold; only the bytes differ, which the golden files pin) |
| sX R2 relaxed: foreign lines for other fields may be read before an own line is applied | Store, clones | survives (S3 is per field and still holds; no S row is broken) |
| mN1 a task with no length counts 1 minute in the load | Move, 3days | caught, LoadCountsAll |
| mN7 changing a length un-ticks the task | Move, 3days | survives (no M row speaks about it; 3.3 only) |
| mN24 offers also made when the next day has room, over or not | Move, 3days | caught, OfferSound |
| uN20 the `place` slot stores only the day as `after` | Undo | caught, OfferedAfterChange |
| uN26 the `place` slot stores only the day as `before` | Undo | caught, UndoFresh |

In total 22 planted bugs, 21 of them not in REVIEW3–10 (`tK` is a repeat, run on purpose). No survivor changes behaviour a guarantee row speaks about. `tN99` on `_jumpsD` is a liveness probe of the table, not a product bug.

---

## REVIEW10.md status

| # | Status | Reason |
|---|---|---|
| Blocker 1: folder change leaves an unapplied own line outside the cache | Fixed as reported; neighbour case open | The limit now names the case, and S3, T3, T4 and T4b point to it. The 3.10 closing paragraph, the 1.12 step 2 parenthesis and the HARNESS exclusion agree. The same line lost by damage, shrink or a vanished log is not named: blocker 1 here. |
| Major 1: what an untouched field commits, what it shows after a remote change | Fixed | "Committing a field that is not dirty does nothing"; a clean field shows the value "at every refresh"; "A dirty field keeps its content, whatever a read pass brings". The three readings are gone. Edge left: minor 3. |
| Major 2: "loses focus" undefined | Fixed | Focus is gone from the text. A dirty editing field is committed before "any other user action", as an action of its own; background "changes nothing"; app close discards. REVIEW10's four scenarios each have one outcome. Edges left: minors 1, 4, 5. |
| Minor 1: `E` bug for rule 1 survives | Fixed | `_jumpsD` catches the mutant (rerun: `NoOverlap`). The T3 row and section 11 now say rule 3 in `_jumpsR`, rule 1 in `_jumpsD`. |
| Minor 2: T4b has no exception for a rebuild | Fixed | T4b row: "same two known limits as T4"; the section 6 limit says "T4 and T4b"; HARNESS excludes T4b. |
| Minor 3: create inputs "emptied by" Enter against "no effect" | Fixed | Not dirty after a commit, so empty; stays dirty with its content after a stop at step 2 or 3; section 3 points to 0.7. |
| Minor 4: 0.7 and the drag are interface rules | Partly | STACK now puts dirty state, filtering, commit and discard in the core and says what an interface reports. HARNESS lists faithful reporting under "Not covered". No layer is said to generate field events: minor 6. |
| Minor 5: a digit typed into a full number field | Fixed | "the content an ordinary text field would then have, with every character that is not a digit removed, cut to its first four characters": "2" before "1000" gives "2100". |

Verdict: 1 blockers, 0 majors, 6 minors, 6 nitpicks
