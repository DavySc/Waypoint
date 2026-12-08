# Harness review A: reference against the rule book

**Overall:** I found no BLOCKER. On the main paths of SPEC.md sections 0–10, `harness/reference/` follows the rule book closely. What I did find falls into two groups:
- places where the reference picks one reading of an ambiguous rule without marking it, or writes something the rule book forbids on a narrow path;
- places where `waypoint.h` or the core adapter cannot express, or would misreport, what the reference does. A correct core would then fail the comparison, or show something late.

**What I ran**
- The suite passes: 1273 passed, 37 skipped.
- Both headers compile cleanly with `gcc -std=c11 -Wall -Wextra -Werror -pedantic -fsyntax-only` and with `g++ -std=c++17`.
- Each demonstrated finding has a script in `/tmp/claude-0/s/749414063744/scratchpad/hreview-a/`, run with `PYTHONPATH=/home/user/waypoint:.`. The shared setup is `/tmp/claude-0/s/749414063744/scratchpad/hreview-a/kit.py`.

## BLOCKER

None found.

## MAJOR

### M1. 1.9 "If the cache is missing …": the reference reacts to a cache deleted behind the running app, which a SQLite core cannot see
- **Reference:** `harness/reference/storage.py:151-156` (`_transaction`) and `:215` (`_read_pass`) treat `private.cache is not self.store` as a failed transaction. The next edit then fails at step 6 and the cache is rebuilt at once.
- **Core side:**
  - HARNESS layer 1 lets the core touch files only through SQLite.
  - `wp_private` has `delete_cache` but no way to ask whether the cache was deleted.
  - `core_adapter.py` (`Core.start`) models the fault by removing the file at `cache_path`. On POSIX an open SQLite connection keeps working on the unlinked file, and `:memory:` cannot be deleted at all.
- **The rule book** says what happens when the cache is missing, not when a running app must notice.
- **Scenario:** `/tmp/claude-0/s/749414063744/scratchpad/hreview-a/s06_cache_deleted_behind.py`. A line that is gone from the folder stays visible on a core, but disappears on the reference after the next edit. The generator injects this fault (`steps.py` `_delete_cache`), so a correct core will fail the comparison.
- **Fix:** do one of these:
  - say in SPEC 1.9 when a missing cache is noticed (for example "at start only") and make the reference match;
  - or add a `wp_private` call the core makes before each transaction, and make the fake and the adapter honour it.

### M2. The header gives a shell no way to know that the screen changed with time alone (6.5, 9.1, 7.4, 5.3, 1.14)
- `waypoint.h:309-310`: "It asks again after every call above, and at least once a second while `timer_display` is on screen". The header has no date-change event and no "next refresh due at" value.
- Rules the screen then fails to follow in time:
  - **6.5:** "the question 'Did you forget this timer?' is shown when elapsed minutes ≥ …". When the running card is not on screen (another day, To-do, Settings), the question can appear hours late. `waypoint.h:288-290` even says the question is shown "whether or not the running card is on the screen".
  - **9.1:** "When the local date changes while the app is open: … undo slots are emptied … everything shown is recomputed". Yesterday's offers and Undo lines stay drawn.
  - **1.14:** the clock warning shows "whenever L is more than 600000 ahead of the device clock, and at no other time".
- **The reference has the same gap** (`install.py:139-144`). `_slots()` checks the date only when asked. A clock that passes midnight and comes back before the next event leaves the slots filled. Scenario: `/tmp/claude-0/s/749414063744/scratchpad/hreview-a/s02_midnight_unseen.py` (the "Changed from no length · Undo" offer survives the date change).
- **Fix:**
  - return from `wp_screen_now` the time at which the screen next changes by itself, and/or add a `wp_tick`/`wp_date_changed` call;
  - make the reference empty slots on a date-change event rather than lazily.

## MINOR

### m1. 1.12 step 4: Undo writes a `place` object with its members in the order of a foreign line
- **Rule:** "object values with their members in the order section 2 lists them".
- **Cause:** `install.py:173-177` writes back `before`, which is the parsed `dict` from the cache. Python keeps the members in the order they had in the source line, and `line.value_text` (`line.py:347`) writes them in that order.
- **Scenario:** `/tmp/claude-0/s/749414063744/scratchpad/hreview-a/s01_undo_member_order.py`. Another install's valid line has `{"at":…,"start":…,"part":…,"day":…}`. After put on To-do and Undo, the own log gets `"place",{"at":…,"start":null,"part":1,"day":…}`.
- **Impact:** the bytes differ from a conforming core, and value bytes decide stamp ties (1.5). No conforming writer produces such a line, so the path is narrow.
- **Fix:** have `value_text` (or Undo) put object members in the section 2 order for known fields.

### m2. 0.1 / 8.5: the `SPEC?` at `views.py:307` ("Use N" of a reopened note) is answerable, and the header cannot carry N
- **Rule 0.1:** an action that waited is carried out only if its control "still stands for the same action on the same item". "Use 30 min" and "Use 1 h" write different values. STYLE.md TIME-4 says "the action must apply to what they saw".
- **Reference:** takes the current N (`views.py:227-235`, `ui.note[1]`).
- **Scenario:** `/tmp/claude-0/s/749414063744/scratchpad/hreview-a/s07_use_n_waited.py`. The user taps "Use 30 min" and the reference writes `len = 60`.
- **Header:** `wp_use_usual(core, task)` (`waypoint.h:304`) has no N, so reading 2 cannot be expressed.
- **Fix:** choose reading 2, pass N in the press and in `wp_use_usual`, and compare it in `_control`.

### m3. 0.1: the `SPEC?` at `views.py:257-266` (close controls) is only partly silent
- The task view and the note belong to a task (10.2: "A task has one note"). "The same action on the same item" then argues that a waited "close" of task view X must not close task view Y.
- **Reachable:** with two quick taps, the card of Y and then the close control of X's task view.
- **Reference:** takes reading 1.
- **Header:** `wp_close_task` and `wp_close_note` (`waypoint.h:246,253`) carry no task, so reading 2 cannot be expressed.
- **Fix:** decide in the rule book. If reading 2, add the task argument.

### m4. 0.7: input that had to wait leaves the field not dirty when its content was reached another way
- **Rule:** "Input that had to wait (0.1) is input by this test as made when the user made it, and gives the content of that moment"; "A field is dirty from the moment input changes its content".
- **Reference:** decides dirtiness against the content shown now (`fields.py:416`), not against `before`.
- **Scenario:** `/tmp/claude-0/s/749414063744/scratchpad/hreview-a/s08_waited_input_dirty.py`.
  1. The user types "45" while the field shows "30".
  2. A read pass sets `len` to 45 first, and the waited input arrives.
  3. The field is not dirty, so a later pass makes it show "50". A dirty field would keep "45" and commit it.
- This is an unmarked interpretive choice.
- **Fix:** add a `SPEC?` and settle it in 0.7. The literal reading compares with `before`.

### m5. 1.7: a log that can be read only part of the way is all-or-nothing in the reference, with no `SPEC?`
- **Reference:** `storage.py:259-268` reads each log whole in one call and applies none of it when that fails.
- **Rule book:** says the log "is left for the next pass" / "the pass stops there". It does not say whether the lines before the unreadable byte count. 3.10 says "a log is read whole before its copy is written" only for copies.
- **Why it matters:** `wp_folder.read` takes an offset and a length, so a core may read in chunks and apply the earlier lines. The comparison injects exactly this fault (`world.py:166-170`, `unreadable_from`).
- **Scenario:** `/tmp/claude-0/s/749414063744/scratchpad/hreview-a/s03_partial_read.py` (nothing of the log is applied).
- **Fix:** state it in 1.7 (or in the header contract for the core), and mark it in the reference.

### m6. Core adapter: two fake mappings that would fail a header-conforming core
1. **`create` on an existing folder** (`core_adapter.py:232-234`).
   - `FakeDisk.create` fails under `fail_create` even for a folder that exists.
   - The reference skips the call when the default folder exists (`storage.py:181-187`).
   - `wp_folder` has no `exists`, so a core must call `create` ("Create the folder if it does not exist", `waypoint.h:86-87`) and would enter Folder unavailable.
   - Scenario: `/tmp/claude-0/s/749414063744/scratchpad/hreview-a/s04_adapter_create.py` (adapter `create` returns False; the reference shows no banner).
2. **`append` of 0 bytes** (`core_adapter.py:251-255`).
   - The header's only way to "open the own log for appending, creating it empty" is `append` with `len` 0 (`waypoint.h:96-100`).
   - The adapter forwards it to `FakeFolder.append`, which uses up a pending `fail_append` or `tear_append` fault and fails.
   - The reference's repair uses `create` and leaves the fault in place.
   - Scenario: `/tmp/claude-0/s/749414063744/scratchpad/hreview-a/s05_adapter_append0.py`.

**Fix:** in the adapter, return True for `create` of an existing folder, and make `append(len == 0)` only call `create`.

### m7. `waypoint.h:206-216` (`wp_field_changed`): the surrogate wording is incomplete for Android
- JNI modified UTF-8 sends a supplementary character as two 3-byte surrogates (6 bytes). The comment names only "the three-byte form of an unpaired surrogate".
- A core that follows it literally drops both halves as unpaired. 0.3 drops only *unpaired* surrogates.
- `items.entered_text` (`items.py:72-80`) also drops every surrogate code unit, paired or not. The comparison never sends a pair (`steps.py:45` uses a real scalar), so this is untested.
- **Fix:** say that a high/low pair in 3+3-byte form is combined, and add a test case.

### m8. The header has no "Change tapped" or picker-cancel event (3.10, 0.7)
- Tapping "Change" is a user action: it should commit a dirty budget field first and clear "Cannot use this folder" ("until the user's next action, whatever that action does").
- Only `wp_change_folder(path)` exists. It runs after the shell's picker, and a cancelled picker reaches the core as nothing.

### m9. The header does not say what the core does with arguments the controls cannot produce
- Examples: `prio` 7, an unknown icon, part 4, an invalid `wp_day`, `start` 1440.
- The reference raises (`views.py:351-378`). `wp_status` has no invalid-argument value, which STYLE.md MEM-4 needs.

## NITPICK

- **`steps.py:29` `SPEC?`:** the case is unreachable from any user event. The create-step commit only follows `_usable(create_step)` after `refresh()`, and no commit before it can hide the task without `refresh()` closing the view. The comment should say "unreachable" rather than "the rule book is silent".
- **ARCH-1 duplicates in the oracle:**
  - 1.12 step 1/3/4 is coded twice (`install.py:115-135` and `storage.py:343-400`), so a planted bug in one copy goes unseen by tests of the other;
  - `_day` appears in both `install.py:35` and `lists.py:252`;
  - `_HEX16` appears in both `line.py:14` and `items.py:21`.
- **`waypoint.h:113-116`:** `get` returns false when the value "does not fit" but does not say whether `*len` reports the size needed (MEM-2: grow, do not cut). Never-put and put-empty also look the same.
- **`waypoint.h:223-232`:** the comment says every call "names what the user used … the item". `wp_close_*`, `wp_open_panel` and the three 6.5 controls name nothing. This follows from reading 1 of m3, but the comment should say so.

## Checked and found correct

- 0.1: the clock clamp; one "now" per action and per read pass, and 6.3 uses the pass's "now"; the commit runs first and the control test runs after it; tick vs un-tick; the Undo stamp; step-move visibility; `chosen` and `_complete` take the control from the screen before the commit.
- 0.3: control characters become spaces; unpaired surrogates are dropped (for Python strings); entered text is cleaned before the input test.
- 0.4 N as text; 0.5 White_Space set (matches Unicode 15.1); 0.6 integer grammar and equality (`-0`, `1.0`, `1e3` are not integers; numbers compare by text; booleans are distinct from integers).
- 0.7: number filter (digits only, first four); input test; input whose characters are all dropped counts as input but does not make the field dirty; at most one existing-value field dirty; commit before any action, also for actions that then "do nothing"; a stop at step 2 or 3 keeps the field dirty and the other action is not carried out; discard on task-view close, hidden step, question gone and Folder unavailable; Enter in the 6.5 field does nothing; create inputs belong to their place.
- 1.1 log-name regex; 1.3 (a)–(g) including the surrogate escapes, duplicate names after decoding, the byte order mark and invalid UTF-8; 1.4; 1.5 ranking by `l`, `c`, `d` and then value bytes; 1.6 effective value.
- 1.7 read order, resume test, pos/head; 1.8 repair; 1.9 delete, rebuild and exit conditions, N counted only from an empty cache, rebuild deferred in the mode and in a last step; 1.10 entry causes, attempt steps, the mode ending before the last step.
- 1.11; 1.12 steps 1–6 (caught-up test with a missing own log, the stamp limit, line format and escaping, failure outcomes, catch-up after the action or pass); 1.13; 1.14.
- Section 2: allowed values and defaults; 2.4 run task strings; 2.6 visibility.
- 3.1–3.9: write orders, clamps, partOf, "do nothing" cases, step `pos` and move renumbering; 3.10: steps 1–3, copy names with k, left-out logs, cache fault on forgetting pos/head.
- Section 4 ordering.
- 5.1–5.6: offer conditions (today or later, own run, 9999-12-31); texts; blue rule; sort order; Move re-checked at tap.
- 6.1 switch in one edit and `max(now, E)` including this edit's segment; 6.2 `e`; 6.3 rule order and rule 3 tie-break; 6.4 union; 6.5 elapsed, T, snooze, Save range, field emptied.
- 7.1 slot fill and empty (same-day and 3.2 place writes empty it; dropped writes leave it); 7.2; 7.3 empties the slot on written or dropped only; 7.5 texts and greatest-stamp choice.
- 8.1 key (NFC, white-space runs, simple lowercase incl. U+0130); 8.2–8.5 including note closing rules and N fixed at opening.
- 10.1–10.7: views, the day kept, the opening and closing rules, card texts and their order, the running card, the M:SS display, "took N", the task view contents.
- `waypoint.h` covers every user action of sections 3, 5.6, 6, 7.3, 8.5 and 10.2. `wp_undo` carries task, field and stamp; `wp_move_step` carries the `before` step; fields carry their task. The struct sizes and enums match the ctypes mirror.

## Not checked

- Layers 2, 4, 5 and 6 (sim, TLA export and replay, plants, rule coverage), except where named above.
- The `.tla` models and section 11.
- Whether the generator in `harness/compare/steps.py` reaches each rule.
- Runtime behaviour of the C core (it does not exist).
- The Unicode table differences between Python's `unicodedata` and utf8proc.
- The design canvas and token files.
