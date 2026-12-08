# Waypoint spec: twenty-sixth adversarial review

0 blockers, 0 majors, 1 minor, 18 nitpicks (14 carried over, 4 new).

- All three REVIEW25 minors are fixed; I checked minor 3 with TLC, not by reading.
- The one new minor comes from the new sentence "texts are compared after 0.3". It needs a title holding a control character, which no conforming install writes.
- I found no scenario that breaks a guarantee row (S, M, T, U) outside its stated exceptions.
- Sections 1–10 outside 0.3 and 0.7 are textually unchanged since round 25 (`diff`). I re-read them in full but did not re-derive every earlier walk-through.

Nothing in `/home/user/erga-spec/` was modified. Experiments are in `/tmp/claude-0/s/749414063744/scratchpad/review26/`:
- `/tmp/claude-0/s/749414063744/scratchpad/review26/base/`: copies of the models and configs, rerun outputs `out-<config>.txt`, and the reviewer configs `tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS`, `S3ops` from earlier rounds
- `/tmp/claude-0/s/749414063744/scratchpad/review26/m/<name>/`: one folder per mutant with its TLC output
- `/tmp/claude-0/s/749414063744/scratchpad/review26/m1.out`, `/tmp/claude-0/s/749414063744/scratchpad/review26/m2a.out`, `/tmp/claude-0/s/749414063744/scratchpad/review26/m3.out`: mutation summaries
- `/tmp/claude-0/s/749414063744/scratchpad/review26/scripts/`: `mut.py`, `m1.py`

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
| WaypointUndo | 10,440, pass, with `ExpireLive` in the config. Reproduced. |
| WaypointUndo_2tasks | 160,000, pass, with `ExpireLive` in the config. Reproduced. |
| WaypointTimer_untick | 51,059, pass. Reproduced. |
| WaypointTimer_switch | 190,178, pass. Reproduced. |
| WaypointTimer_twotasks | 29,915, pass. Reproduced. |
| WaypointTimer_ticks | 1,305,239, pass. Reproduced. |
| WaypointTimer_jumpsS | 3,743,211, pass. Reproduced. |
| WaypointTimer_jumpsR | 34,209, pass. Reproduced. |
| WaypointTimer_jumpsD | 613,341, pass. Reproduced. |
| WaypointTimer, _skewB, _noskew, _restart, _untick2, _3dev, _jumps1, _jumps2, _jumps3, _jumpsU, _switch2 | Not rerun, as instructed. Devices, tasks, `MaxT`, `MaxStarts`, `MaxDone`, skew, `Jumps` and the invariant lists in each `.cfg` match the table rows. |

- `WaypointStore.tla`, `WaypointMove.tla`, `WaypointTimer.tla` and their configs are byte-identical to the round 25 copies (`cmp`).
- `WaypointUndo.tla` differs from `WaypointUndo.before-r25.tla` only by the four lines of `ExpireLive`. Both Undo configs list it under `INVARIANTS`.
- `HARNESS.md` and `STACK.md` are identical to their `before-r25` copies.
- Every "checked" row has its property in at least one `.cfg`. T7 (`NoDoubleCount`) is only in `_noskew`; the three small-config-only properties are in the configs section 11 names.

---

## BLOCKER

None.

What I tried against the changed rules without finding a break:

- **Enter as a user action.** One outcome each for:
  - Enter in a dirty create-step input while a title is dirty: title line, then step line; no step if the title commit stops at 1.12 step 2;
  - Enter in a field that is not dirty while a title is dirty: the title is committed;
  - Enter in the 6.5 field while a title is dirty: the title is committed, nothing else;
  - Enter in the dirty field itself: one commit, not two.
- **A waiting input.** A title that is not dirty shows "A"; a read pass brings "B"; the user types "x" during the pass. The result is "Ax", dirty, whichever way the screen was refreshed.
- **0.3 with 0.7.** Each has one outcome:
  - dropped text with a tab is cleaned;
  - a tab pasted over a selected space is not input;
  - a pasted unpaired surrogate is not input.
- **U3 and U4 with a commit before an action.** A dirty length field followed by Delete gives two edits and two filled slots; closing empties both.

---

## MAJOR

None.

- Every "checked" cell has its property in a config.
- `ExpireLive` is not vacuous: it fails on three planted bugs (see the mutation table).
- U4's new cell text matches what the model checks.

---

## MINOR

**1. "Texts are compared after 0.3" has two readings when the value a field shows already holds a control character. [read]**

- Rules: 0.3; 0.7 second paragraph (new sentence); 0.7 third paragraph ("shows that value as it is"); 2.1 `title`; 1.6.
- Sentence A (0.3): "Text that enters the app, by whatever means (0.7), is first turned into a sequence of Unicode scalar values … replaced by U+0020."
- Sentence B (0.7, new): "Input acts on the text the field showed when the user made it …; texts are compared after 0.3."
- Precondition: a title `a<TAB>b` is in the cache. 2.1 allows it (only the ends must be free of white space). No conforming install writes it; a line from another tool, a later version or a hand-edited log can. SPEC handles such lines elsewhere (1.6, 2.4).
- Scenario 1: the user puts the caret at the end of the title field and types "x", then Enter.
  - Reading 1 (0.3 cleans the text that enters, here "x"): the content is `a<TAB>bx`, and the line carries `a\u0009bx`.
  - Reading 2 (0.3 cleans the texts being compared, so the whole field text; this is also what STACK's design gives, since the interface reports the whole text and the core cleans what it receives): the content is `a bx`.
  - The log bytes and the title on every device differ.
- Scenario 2: the user selects the tab and types a space.
  - Reading 1: the text changes from `a<TAB>b` to `a b`, so it is input; the field is dirty and a commit writes `a b`.
  - Reading 2: after 0.3 both texts are `a b`, so it is "not input and not a user action". The field stays not dirty, no line is written, and the user cannot replace the tab this way. Another dirty field is also not committed.
- Why MINOR: the precondition needs a line no conforming install writes, and the impact is one title. I chose MINOR over NITPICK because the readings give different log bytes and the split was introduced by this round's fix.
- Fix: say which text 0.3 is applied to. For example: "the content of a text field after input is the whole text an ordinary text field would hold, after 0.3; input is compared with the content before it".

---

## NITPICK

1. **The conditional in `Switch` is still dead** (REVIEW25 nitpick 1). Model unchanged.
2. **The limit's parentheses are still incomplete** (REVIEW25 nitpick 2). Text unchanged.
3. **"The control it used" when the action used no control** (REVIEW25 nitpick 3). Unchanged; Enter is now one more such action, with the field as its control.
4. **Discard principle against create-task inputs** (REVIEW25 nitpick 4). Unchanged.
5. **HARNESS excludes S3 more widely than SPEC** (REVIEW25 nitpick 5). Unchanged and harmless.
6. **The `[assumed]` paragraph cites wording 1.7 does not have** (REVIEW25 nitpick 6). Unchanged.
7. **The first-take conjunct in `WriteWins`** (REVIEW25 nitpick 7). Model unchanged and harmless.
8. **1.9 "run at once" inside a user action** (REVIEW25 nitpick 8). Unchanged.
9. **A deleted cache shown for up to 30 seconds** (REVIEW25 nitpick 9). Unchanged.
10. **1.9 "the first read pass that reads a log"** (REVIEW25 nitpick 10). Unchanged.
11. **1.10 "is ended by a cache error" against the last step** (REVIEW25 nitpick 11). Unchanged.
12. **0.1 "had to wait" has no stated boundary** (REVIEW25 nitpick 12). Unchanged.
13. **10.1 does not order "generates the install id" and "stores the path"** (REVIEW25 nitpick 13). Unchanged.
14. **What is left to the interface covers which means exist, not how they behave** (rest of REVIEW25 nitpick 15).
    - The new sentence "Which of these means a field offers is left to each interface" closes the question of whether a field has undo, redo or drop.
    - Still not stated: whether a field's undo history survives a commit or a refresh. If it does, Ctrl+Z after a commit is input and a later commit writes the old value back.
    - Still not stated: for text dragged from one field to another, which of the two inputs comes first.
    - "These means" has a distant antecedent; the list right before it is the list of things that are not input.
15. **"A key that enters no character (other than Enter …)" also describes Backspace, Delete, Ctrl+V and Ctrl+Z (new).**
    - Sentence: "Nothing else is input: … a key that enters no character (other than Enter, which is a user action: the commit below), … are not input and are not user actions."
    - The first sentence of the paragraph makes "deleting", "pasting" and "the field's own undo" input, so a reader resolves it. But the new parenthesis names Enter as the only exception, which makes the literal reading (Backspace is not input) a little stronger than in round 25.
    - The list after "any other user action:" in the fourth paragraph still does not name Enter in another field; only the parenthesis makes it one.
    - Suggested wording: "a key that changes no text (other than Enter …)".
16. **"The text the field showed when the user made it" for a second waiting input (new).**
    - Scenario: a title that is not dirty shows "A"; a read pass runs; the user types "x" then "y".
    - Reading 1: when "y" was made the field showed "Ax" (an ordinary field echoes at once), giving "Axy".
    - Reading 2: the first input has not been carried out, so what the app showed is still "A", giving "Ay".
    - STACK settles it (the interface reports "that text" of an ordinary field). SPEC could say "including earlier input that is still waiting".
17. **Whether a waiting input makes a field dirty is judged against two possible "contents" (new).**
    - Sentence: "A field is dirty from the moment input changes its content …; input that leaves the content as it was does not make it dirty."
    - Scenario: the title shows "A"; a read pass brings "B"; during the pass the user selects all and types "B".
    - Reading 1: the input acts on "A" and gives "B", so the content changed and the field is dirty. A later remote "C" is then overwritten by a commit of "B".
    - Reading 2: at its turn the refreshed field holds "B", the content is as it was, and the field is not dirty. It then shows "C" and writes nothing.
    - The window is one read pass. The new sentence favours reading 1; "compared with the text it acts on" would say so.
18. **Scope of "by whatever means" in 0.3, and two leftovers (new).**
    - 0.3 now reads "Text that enters the app, by whatever means (0.7)". The reference to 0.7 limits it to fields, but taken alone the words also cover text read from a log and a chosen folder path. 1.6 ("stays in the cache as it is") shows log text is not meant; one clause would say so.
    - 3.2 still says "Create a task with typed text".
    - U4's cell says "closing empties something", while `Expire` and the row cover the date change too.

---

## Mutation coverage

Configs: the shipped small ones. "T small" means `_untick`, `_switch`, `_twotasks`, `_jumpsR`, `_jumpsD` and the reviewer configs `tA`, `tB`, `tD`, `tE2`, `t0N`, `tJ1`, `tJS`; `_ticks` was added where named. Store bugs ran on `_clones` and `WaypointStore`; the first also ran on `S3ops`. Only the first two bugs repeat an earlier round, to verify the fix.

| Planted bug | Config | Result |
|---|---|---|
| uExpireNoop: close or a date change empties no slot (REVIEW25 minor 3) | Undo, 2tasks | caught, ExpireLive |
| uExpireOnlyWhenNoOffer: close empties slots only when nothing is on offer (REVIEW25 minor 3) | Undo, 2tasks | caught, ExpireLive |
| uExpireNeedsAllFilled: close empties a task's slots only when all of them are filled | Undo, 2tasks | caught, ExpireLive |
| uExpireOneSlot: each close empties one filled slot only | Undo, 2tasks | caught, ExpireClears |
| uExpireRevertsVal: close also writes `before` back into every field on offer | Undo, 2tasks | survives with base counts. No U row says closing leaves values alone (S rows do, in another model). Not a finding. |
| uUndoRefusedOtherFieldOffered: Undo is refused while the task's other field is on offer | Undo, 2tasks | caught, UndoLive |
| uUndoRefusedOtherTaskOffered: Undo is refused while the other task has that field on offer | 2tasks / Undo | caught, UndoLive / pass (one task) |
| uLocalLenFillNeedsPlaceSlotEmpty: a `len` change fills its slot only when the `place` slot is empty | Undo, 2tasks | caught, OfferedAfterChange |
| mBlueSrcIgnoresDone: blue's source-day test leaves done tasks out | Move, 3days, zero | caught, BlueExact |
| mBlueDstIgnoresFixed: blue's next-day test leaves out tasks with a start time | Move, 3days, zero | caught, BlueExact |
| mNotOfferedIfSiblingDone: no offer when another task on the day is done | Move, 3days, zero | caught, OfferComplete |
| mMoveTakesSameLenSibling: Move also moves other offered tasks of the same length | Move, 3days, zero | caught, OfferSound |
| mMoveShortensToFit: Move shortens the task by 1 when the next day would be over | Move, 3days, zero | caught, OfferSound |
| mPlaceOnDayClearsDone: putting a task on a day un-ticks it | Move, 3days, zero | survives with base counts. The M rows are about Move, not 3.6. Not a finding. |
| sStampFromWrittenKey: the stamp is taken from the written field's entry, not the whole cache | Store / clones, `S3ops` | caught, StampFresh / pass (one key, so equivalent there) |
| sMaxLCByCFirst: `(L, C)` is the entry greatest by `c`, then `l` | Store / clones | caught, ClockCovers / pass |
| sApplyForeignNeedsGreaterLC: another id's line replaces an entry only with a greater `(l, c)` | Store / clones | caught, CacheIsFold / pass (one id) |
| sLineCarriesOtherId: an install's first line carries the other install's id | Store, clones | survives with base counts. The stamp is still fresh, so S1–S4 hold; the `d` of 1.12 step 3 is a definition for HARNESS layers 3 and 6. Not a finding. |
| sTakeOwnSecondNeedsFirst: another install's lines are read in file order only | Store, clones | survives with fewer states (830,308 and 98,512). It restricts reading orders and is what the app does; no S row is broken. Not a finding. |
| tLearnEndsAtEarliestTick: rule 1 ends at the earliest tick known, not the winning one | T small, `_ticks` | caught, EndsAsRuled (`_ticks` only) |
| tTickAtLatestKnown: a tick writes the later of now and the known `done` time | T small, `_ticks` | caught, DoneTimes (`_ticks`, `tD`) |
| tStartNotBeforeSeenRun: a start is not before the `start` of another install's run it has read | T small, `_ticks` | caught, Exact (`_ticks`, `tA`, `tB`, `tD`, `tE2`) |
| tSeeSameTaskLaterStart (folder `tSeeOffEndsOwnSameTask`): rule 3 also fires for a run on the same task with a later `start`, whatever the stamps | T small, `_ticks` | caught, EndsAsRuled (`_ticks`, `tD`, `tE2`, `t0N`) |
| tUntickWritesSegBack: an un-tick removes this install's segment of the task that ended at that moment | T small | caught, Exact (`_untick`, `_twotasks`, `tD`) |
| tSwitchPublishesOffThenOn: a switch publishes `run = null` and then the new run | T small | survives. Another install that reads the "off" value does nothing. The app cannot do this at all (1.3 g allows one write per field in a line). Equivalent for the T rows. |
| tSwitchOnlyStops: starting a timer on another task only stops the old one | T small | survives. T1–T7 are safety rows and none says a start must happen; 6.1 is for HARNESS layers 2 and 3. Not a finding. |
| tStopKeepsRunWhenOtherSeenOn: Stop is refused while another install's run is known to be on | T small | survives, with fewer states. No T row says a stop must be accepted. Not a finding. |

- In total 27 planted bugs: 20 caught, 7 survive, none of the survivors touches a guarantee row.
- Every caught bug is caught by at least one shipped config.
- `tSwitchOnlyStops` and `tStopKeepsRunWhenOtherSeenOn` show the timer model has no check that an action can be taken. This is unlike REVIEW25 minor 3: the T rows do not depend on an action happening, and earlier rounds caught switches that start wrongly.

---

## REVIEW25.md status

| # | Status | Reason |
|---|---|---|
| Minor 1: Enter is "a key that enters no character", so not a user action | Fixed | 0.7 now reads "(other than Enter, which is a user action: the commit below)". The three REVIEW25 scenarios each have one outcome: the dirty title is committed before Enter acts. Residue: nitpick 15. |
| Minor 2: 0.3 cleaned only text "typed or pasted" | Fixed | 0.3 reads "Text that enters the app, by whatever means (0.7)", and 0.7 adds "texts are compared after 0.3". Dropped or dictated text with a tab gives a space, and a tab pasted over a space is not input. Residue: minor 1 and nitpick 18. |
| Minor 3: U4's check passes when closing empties nothing | Fixed | `ExpireLive` is in the model and both configs. `uExpireNoop` and `uExpireOnlyWhenNoOffer` are now caught in both configs, as is the new `uExpireNeedsAllFilled`. State counts are unchanged (10,440 and 160,000). U4's cell names the check and calls it a check on the model. |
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
| Nitpick 14: "at that moment" had two readings | Fixed | Now "the text the field showed when the user made it". The REVIEW25 scenario gives "Ax". Residue: nitpicks 16 and 17. |
| Nitpick 15: "an ordinary text field" as an undefined reference | Partly | "Which of these means a field offers is left to each interface" settles whether undo, redo and drop exist. The undo history across a commit or refresh, and the order of the two inputs of a drag between fields, are still not stated (nitpick 14). |

Verdict: 0 blockers, 0 majors, 1 minor, 18 nitpicks
