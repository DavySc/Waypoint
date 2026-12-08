# Waypoint spec: twenty-fifth adversarial review

0 blockers, 0 majors, 3 minors, 15 nitpicks (13 carried over, 2 new).

- REVIEW24's two minors are fixed as written. The rewrite of 0.7 opens minors 1 and 2 below.
- Minor 3 is a hole in the U4 check that no earlier round planted a bug for: a close or date change that empties no slot at all passes TLC.
- I found no scenario that breaks a guarantee row (S, M, T, U) outside its stated exceptions.
- I did not re-walk the unchanged sections 1–10 in depth; the `diff` against the `*.before-r24.md` files shows only the 0.7 text and its matching sentences in STACK and HARNESS changed.

Nothing in `/home/user/erga-spec/` was modified and no trace files were left there. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review25/`:
- `/tmp/claude-0/s/749414063744/scratchpad/review25/base/`: copies of the models and configs, rerun outputs `out-<config>.txt`, `summary.txt`, and the reviewer configs `tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS`, `S3ops` from earlier rounds
- `/tmp/claude-0/s/749414063744/scratchpad/review25/m/<name>/`: one folder per mutant with its TLC output
- `/tmp/claude-0/s/749414063744/scratchpad/review25/m1.out` and `/tmp/claude-0/s/749414063744/scratchpad/review25/m2.out`: mutation summaries
- `/tmp/claude-0/s/749414063744/scratchpad/review25/probe/`: the `ExpireLive` probe for minor 3
- `/tmp/claude-0/s/749414063744/scratchpad/review25/scripts/`: `mut.py`, `m1.py`, `m2.py`

## Reproduction of section 11

| Row | Result |
|---|---|
| WaypointStore | 1,307,648 distinct, pass. Reproduced. |
| WaypointStore_clones | 152,580, pass. Reproduced. |
| WaypointStore_careless | `WriteWins` (S3) violated. Reproduced. |
| WaypointStore_wallclock | `WriteWins` (S3) violated. Reproduced. |
| WaypointMove | 27,000, pass. Reproduced. |
| WaypointMove_zero | 1,764, pass. Reproduced. |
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
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Devices, tasks, `MaxT`, `MaxStarts`, `MaxDone`, skew, `Jumps` and the invariant lists in each `.cfg` match the table rows. |

- The four models and all configs are byte-identical to the round 24 copies (`cmp`), as the brief says.
- Every "checked" row has its property in at least one `.cfg`. T7 (`NoDoubleCount`) is only in `_noskew`. The three small-config-only properties are in the configs section 11 names.

---

## BLOCKER

None.

What I tried against the changed rule without finding a break:

- **U3 with the commit before an action.** A dirty length field followed by a tap on Delete gives two edits; each fills its slot and is on offer right after it.
- **Number fields.** One outcome each for:
  - a digit typed at the end of a full field (input, not dirty, commits another dirty field);
  - a digit typed in the middle of a full field (dirty);
  - a letter typed (input, not dirty);
  - a paste of the same digits over a selection (not input);
  - select-all followed by a letter (content becomes empty, dirty).
- **A commit that stops or fails before input in another field.** If the commit stops at 1.12 step 2, the typed character is not entered. If it fails at step 5, fields are disabled and discarded.
- **REVIEW24 minor 2 (Android).** The cases an interface could not see are no longer input. Every remaining input changes the text, so the one Compose callback sees it.

---

## MAJOR

None.

- Every "checked" cell has its property in a config.
- Each property I targeted can fail (see the mutation table), with the one exception in minor 3.

---

## MINOR

**1. 0.7 now says "a key that enters no character" is not a user action; Enter is such a key. [read]**

- Rule: 0.7 second paragraph (new this round) against 0.7 fourth and sixth paragraphs; STACK "What goes where".
- Sentence A (new): "Nothing else is input: … a key that enters no character, … are not input and are not user actions."
- Sentence B: "A field is committed when the user presses Enter in it … In addition, a dirty field that edits an existing value is committed immediately before any other user action".
- Sentence C: "Wherever this book says that a user action 'does nothing' … this commit before it is made all the same", with "Committing a field that is not dirty does nothing" and "Enter in it does nothing" (the 6.5 field).
- Enter enters no character in a single-line field. The round 24 text listed only caret, selection and copy as "not user actions", so this is new.
- Scenario:
  1. The task view is open. The user types "Call bank" into the create-step input (dirty; 0.7 leaves it alone).
  2. The user fixes the title: types in the title field (dirty; the create input is not committed).
  3. The user clicks back into the create-step input (no action) and presses Enter.
- Reading 1 (A, literal): Enter is not a user action, so the title is not committed first. The log gets the step line; the title line comes later, at the next other action, or never if the app closes first.
- Reading 2 (B and C): Enter is a commit and so a user action. The title is committed first, then the step is created: title line, then step line. If the title commit stops at 1.12 step 2, the step is not created at all.
- Same split, with a line present or absent:
  - Enter in a non-dirty field while a title is dirty;
  - Enter in the 6.5 field while a title is dirty.
- STACK takes reading 2 ("Enter, and every other user action"; "With every user action (a control, a tap …, a drop, Enter)"). SPEC alone does not.
- Why MINOR: a careful reader resolves it towards reading 2, and the final state usually agrees. The logs differ in order and stamps on a plausible path.
- Fix: "a key that enters no character (other than Enter, which is the commit below and a user action)".

**2. 0.7 now counts text entering "by whatever means" as input, but 0.3 still cleans only text "typed or pasted". [read]**

- Rules: 0.3, 0.7 second paragraph (new), 2.1 `title`, 3.1.
- Sentence A (0.3): "Text that enters the app (typed or pasted) is first turned into a sequence of Unicode scalar values … every code point below U+0020 … is replaced by U+0020."
- Sentence B (0.7, new): input is a change "by whatever means: typing, pasting, deleting, cutting, the field's own undo or redo, text dropped on it, text the keyboard puts in."
- Scenario: the user drags `milk<TAB>bread` from another program onto the create-task input, or dictation inserts a line break, then presses Enter.
- Reading 1 (the parenthesis in A is an example): 0.3 applies, and the title is "milk bread".
- Reading 2 (A is literal): dropped text is neither typed nor pasted, so the title keeps U+0009. 3.1 trims only the ends, and 2.1 allows the value. The line carries `\u0009`.
- The two readings give different bytes in the log and a different title on every device.
- The same doubt decides whether a paste of a tab over a selected space is "pasting that gives the same text": is the comparison made before or after 0.3?
- Why MINOR: narrow gesture, low impact. With STACK's design (the core receives the whole field text) an implementer most likely cleans everything. SPEC alone has two literal readings.
- Fix: in 0.3, "Text that enters the app, by whatever means (0.7), is first …"; in 0.7, "the text … would then hold, after 0.3".

**3. U4's check cannot fail when closing the app or a date change empties nothing. [TLC]**

- Rule: U4, 7.4, `ExpireClears` in `WaypointUndo.tla`.
- `ExpireClears` is `[][Expire => no offer after]_vars`. A step that leaves every variable unchanged satisfies it.
- Planted bug `uExpireNoop` (`Expire == slot' = slot`, so closing empties no slot):
  - `WaypointUndo` passes with 7,650 states;
  - `WaypointUndo_2tasks` passes with 65,536 states.
- Planted bug `uExpireOnlyWhenNoOffer` (close empties slots only when nothing is on offer): passes both configs with the same counts.
- Both bugs are the direct negation of U4: after the "close", every Undo that was on offer still is.
- The property does catch partial clears: `uExpireLenOnlyIfPlaceSlot` is caught in `_2tasks`, and earlier rounds caught `uExpireKeepsPlace`.
- This is the hole REVIEW19 minor 1 found for Undo and Move, which `UndoLive` and `OfferComplete` closed. No earlier round planted it for `Expire`.
- Why MINOR and not MAJOR: the check is not vacuous, and HARNESS layer 2 replays `slot` state step by step. I chose MINOR on the REVIEW19 precedent. The argument for MAJOR is that a "checked" row passes with its action removed.
- Fix, tested in `/tmp/claude-0/s/749414063744/scratchpad/review25/probe/`: add the invariant `ExpireLive == (\E t \in Tasks, f \in Fields : slot[t][f] # None) => ENABLED <<Expire>>_vars`. It passes on the shipped model (10,440 states) and fails on `uExpireNoop`.

---

## NITPICK

1. **The conditional in `Switch` is still dead** (REVIEW24 nitpick 1). Model unchanged.
2. **The limit's parentheses are still incomplete** (REVIEW24 nitpick 2). Text unchanged.
3. **"The control it used" when the action used no control** (REVIEW24 nitpick 3). 0.1 and 0.7 unchanged; input is still an "other user action" whose control is the field.
4. **Discard principle against create-task inputs** (REVIEW24 nitpick 4). Unchanged.
5. **HARNESS excludes S3 more widely than SPEC** (REVIEW24 nitpick 5). Unchanged and harmless.
6. **The `[assumed]` paragraph cites wording 1.7 does not have** (REVIEW24 nitpick 6). Unchanged.
7. **The first-take conjunct in `WriteWins`** (REVIEW24 nitpick 7). Model unchanged and harmless.
8. **1.9 "run at once" inside a user action** (REVIEW24 nitpick 8). Unchanged.
9. **A deleted cache shown for up to 30 seconds** (REVIEW24 nitpick 9). Unchanged.
10. **1.9 "the first read pass that reads a log"** (REVIEW24 nitpick 10). Unchanged.
11. **1.10 "is ended by a cache error" against the last step** (REVIEW24 nitpick 11). Unchanged.
12. **0.1 "had to wait" has no stated boundary** (REVIEW24 nitpick 12). Unchanged.
13. **10.1 does not order "generates the install id" and "stores the path"** (REVIEW24 nitpick 13). Unchanged.
14. **"At that moment" in the new last sentence of the input paragraph has two readings (new; residue of REVIEW24 nitpick 15).**
    - Sentence: "Input acts on the text the field shows at that moment, also when it had to wait (0.1)."
    - Scenario: a non-dirty title shows "A". A running read pass brings "B". The user types "x" during the pass.
    - Reading 1: the moment the user made the input, giving "Ax".
    - Reading 2: the moment the waiting input is carried out. That gives "Bx" if the field was refreshed first, and SPEC does not say when it is.
    - STACK settles it ("reports each input … with that text"). SPEC could say "the text the field showed when the user made it".
15. **"An ordinary text field" is the reference for what counts as input, and it is not defined (new).**
    - 0.7 names "the field's own undo or redo" and "text dropped on it" without saying a field has them. STACK's Windows field is custom-drawn and has only what is built.
    - Not stated: whether the undo history survives a commit or a refresh.
    - Not stated: for text dragged from one field to another, which of the two inputs comes first. That decides which field is committed.
    - All of this sits in what HARNESS "Not covered" leaves to the interfaces. A sentence saying so in 0.7 would close it.

---

## Mutation coverage

Configs: the shipped small ones. "T small" means `_untick`, `_switch`, `_twotasks`, `_jumpsR`, `_jumpsD` and the reviewer configs `tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS`. Store bugs ran on `_clones`, `WaypointStore` and `S3ops` (3 lines, 1 key). None repeats a name from the REVIEW15–24 tables.

| Planted bug | Config | Result |
|---|---|---|
| mMovableDstOver: a task is offered when the next day is over, not its own day | Move, 3days, zero | caught, OfferComplete |
| mLoadSkipsDoneOnLastDay: the last day's load leaves out done tasks | Move, 3days, zero | caught, LoadCountsAll |
| mNotOfferedIfTodoNonEmpty: no offers while a task with a length is on the To-do list | Move, 3days, zero | caught, OfferComplete |
| mBlueSrcForgetsMovedLen: blue tests the source day with 1 minute taken off, not the task's length | Move, 3days / zero | caught, BlueExact / pass |
| mMoveKeepsDayWhenNextFull: Move puts the task on the To-do list when the next day fits exactly | 3days, zero / Move | caught, OfferSound / pass (the state cannot be reached with two days) |
| uSlotStampFromOtherField: the slot stores the task's greatest stamp + 1, not the field's | Undo, 2tasks | caught, OfferedAfterChange |
| uExpireLenOnlyIfPlaceSlot: close empties the `len` slot only when the `place` slot is filled | 2tasks / Undo | caught, ExpireClears / pass with 9,774 states (minor 3) |
| uExpireNoop: close or a date change empties no slot | Undo, 2tasks | **survives** (minor 3) |
| uExpireOnlyWhenNoOffer: close empties slots only when nothing is on offer | Undo, 2tasks | **survives** (minor 3) |
| uSameDayPlaceEmptiesLenSlot: a `place` change within a day also empties the task's `len` slot | Undo, 2tasks | survives with identical state counts. No U row says an offer lasts beyond "right after". Not a finding. |
| uUndoBeforeOffByDay: Undo of `place` restores the other place on the same day | Undo / 2tasks | caught, UndoRestores / pass (two values only) |
| sApplyCBeforeL: the merge compares `c` before `l` | clones, `S3ops`, Store | caught, CacheIsFold |
| sOwnSameLKeepsOld: an entry is not replaced by a later line of the same id and `l` with a smaller value | clones, `S3ops`, Store | caught, CacheIsFold |
| sStampLPlusOne: with the clock not above `L` the stamp is `(L + 1, 0)`, not `(L, C + 1)` | clones, `S3ops`, Store | survives. The stamp is still fresh and no S row speaks about its form; 1.12 step 3 is a definition for HARNESS layers 3 and 6. Not a finding. |
| sR2LowerForeignAllowed: between append and apply, foreign lines with `(l, c)` below `(L, C)` may be read | clones, Store / `S3ops` | pass (152,724 and 1,308,480 states) / not finished after 900 s, no error at 15.3 million states. Such a line cannot beat the pending own line, so S3 holds. Equivalent for the S rows. |
| tSeeOffNoClockMerge: reading another install's `run = null` does not raise the stamp counter | T small | survives everywhere. Rule 3 compares only "on" values, and an install's later "on" value is always above its own "off". In the app, `(L, C)` comes from the cache (S2, `ClockCovers`). Equivalent for the T rows. |
| tStartStampOwnOnly: a start is stamped from the install's own last run value, ignoring what it read | T small | caught, OneTimer (`_jumpsR`, `tA`, `tB`, `tD`, `tE2`, `t0N`). In `_untick` TLC stops with an evaluation error in `Winner` (two `done` values with one stamp). |
| tStartGapAfterLastEnd: a start is at least one unit after `E` | T small | caught, Exact (`_untick`, `_switch`, `_twotasks`) |
| tUntickDropsSegs: an un-tick removes this install's segments of the task | T small | caught, Exact (`_untick`, `_twotasks`, `tD`) |
| tCorrectRefusesFull: a correction equal to the elapsed time is refused | T small | survives, with fewer states. No T row says a correction must be accepted; 6.5's range is for HARNESS layer 3. Not a finding. |
| tSeeOnlyGreaterId: rule 3 fires only for runs of an install with a greater id | T small | caught, OneTimer (`_jumpsR`, `tA`, `tB`, `tD`, `tE2`, `t0N`) |
| tEndBelowStartMeansNow: a wanted end before `run.start` ends the timer at now | T small, `_ticks` | caught, EndsAsRuled (`_ticks`, `tA`, `tB`, `tD`, `tE2`, `t0N`) |

- In total 22 planted bugs: 15 caught, 2 survive as a finding (minor 3), 5 survive without touching a guarantee row.
- Every caught bug is caught by at least one shipped config.

---

## REVIEW24.md status

| # | Status | Reason |
|---|---|---|
| Minor 1: "input" a closed list of three verbs against "dirty" set by any change | Fixed | 0.7 defines input by effect: "anything the user does in it that changes the text an ordinary text field would then hold, by whatever means". Dirty is set by "input [that] changes its content". The REVIEW24 scenario (drag into the length field, Ctrl+Z) has one outcome: it is input and the title is committed. Residue: minors 1 and 2, nitpick 15. |
| Minor 2: no-change input that Android cannot see | Fixed | "deleting where there is nothing to delete, and pasting that gives the same text are not input". The only no-change input left is a number field dropping characters, where the raw text does change. STACK reports "that text, before number fields are filtered"; HARNESS layer 3 says "input a number field drops whole". |
| Nitpick 1: dead conditional in `Switch` | Not fixed | Model unchanged. |
| Nitpick 2: the limit's parentheses | Not fixed | Text unchanged. |
| Nitpick 3: "the control it used" without a control | Not fixed | 0.1 and 0.7 keep the wording. |
| Nitpick 4: discard principle against create-task inputs | Not fixed | Text unchanged. |
| Nitpick 5: HARNESS excludes S3 more widely | Not fixed | Unchanged and harmless. |
| Nitpick 6: the `[assumed]` paragraph cites wording 1.7 does not have | Not fixed | Text unchanged. |
| Nitpick 7: the first-take conjunct in `WriteWins` | Not fixed | Model unchanged and harmless. |
| Nitpick 8: 1.9 "run at once" inside a user action | Not fixed | Text unchanged. |
| Nitpick 9: a deleted cache shown for up to 30 seconds | Not fixed | Text unchanged. |
| Nitpick 10: 1.9 "the first read pass that reads a log" | Not fixed | Text unchanged. |
| Nitpick 11: 1.10 "is ended by a cache error" against the last step | Not fixed | Text unchanged. |
| Nitpick 12: 0.1 "had to wait" has no boundary | Not fixed | Text unchanged. |
| Nitpick 13: 10.1 order of id and path | Not fixed | Text unchanged. |
| Nitpick 14: the definition of input sat in the middle of the commit rule | Fixed | The definition is its own paragraph before "dirty" and the commit rule. The first paragraph points to it ("defined below"). "That commit is a user action of its own" again follows its antecedent. |
| Nitpick 15: 0.1 did not say what content a waiting input acts on | Partly | New sentence: "Input acts on the text the field shows at that moment, also when it had to wait (0.1)." "That moment" can be the user's or the turn's (nitpick 14 above). STACK settles it. |

Verdict: 0 blockers, 0 majors, 3 minors, 15 nitpicks
