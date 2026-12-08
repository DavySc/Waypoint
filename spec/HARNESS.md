# Waypoint harness plan

How the implementation is held to `SPEC.md` by checks that run on every
build. Nothing here is built yet. Rule and guarantee numbers refer to
`SPEC.md`.

## Principle

A check counts only if it can fail. Every layer below is itself tested by
planting bugs (layer 5); a layer that does not catch planted bugs is fixed
before it is trusted.

## Layer 1: a pure core

All rules of `SPEC.md` live in one library, the **core**.

- The core has no clock, no access to the folder and no randomness of its
  own. Time and the local date, the folder (list, create, test for writing, read,
  append, flush; a copy for `SPEC.md` 3.10 is made by the core with read,
  create, append and flush), random bytes, and app-private storage (install id, folder path,
  snooze, lock, and deleting the cache file, which `SPEC.md` 1.9 needs
  when SQLite cannot open it; `SPEC.md` 1.2) are passed in through four small
  interfaces. The one thing the core
  opens itself is the cache, through SQLite, at a path it is given; tests
  give it an in-memory database.
- The same core (C, with SQLite; see `STACK.md`) is compiled for Windows and
  Android. The apps add only screens and the real implementations of the
  four interfaces.
- The core produces the exact strings the rule book defines ("40 min over",
  "Monday then has 50 min free"), so wording is testable.
- When the app has to exit (1.9, 1.13) or restart (3.10) the core returns
  that as a result to the app shell; it does not do it itself.
- A build check fails if the core calls any file, clock, random or
  platform API other than through SQLite.

## Layer 2: tests generated from the TLA+ models

The model checker enumerates every reachable behaviour of each model at the
sizes in `SPEC.md` section 11. Those behaviours become test cases.

- For each model, export the behaviours (TLC can dump the state graph or
  simulation traces).
- A small adapter per model maps model actions to core calls
  (`Edit`, `Take`, `Torn` for `WaypointStore`; `Place`, `SetMin`, `Toggle`,
  `Move` for `WaypointMove`; and so on) and model variables to core state.
- Replay every behaviour against the core. After each step the core's state
  must equal the model's state under the mapping.
- `WaypointMove` and `WaypointUndo` are replayed this way in full. For
  `WaypointUndo` the adapter maps `place` value 1 to a place on one day
  and values 2 and 3 to two parts of another day, and `len` values to
  three lengths.
- `WaypointTimer` is not replayed: its stamps are a logical counter and it
  delivers single values, where the core has clock-based stamps and whole
  lines. Instead a bounded exhaustive driver enumerates every sequence of
  the core's own actions (start, switch, stop, tick, un-tick, correct,
  advance or jump a clock, deliver one line) on fake interfaces, up to the
  sizes of the `WaypointTimer` configs, and asserts after every step the
  model's invariants and its step properties (`LearnEndsOnlyIfDone`,
  `LearnEndsAtWinner`, `TickEndsOnlyOwn`, `CorrectEndsAtM`), T1–T7 as
  code.
- `WaypointStore` is also replayed differently. Its `Take` action
  reads single lines in any order, which a position-based read pass (1.7)
  cannot do. So the adapter drives the merge directly: it hands the core's
  "apply one line" entry point the model's lines in the model's order and
  compares the cache with the model's `db`. Read passes over real files,
  including the resume test, repair and conflict copies, are tested in
  layers 3 and 4.

This is the direction MongoDB reported as successful (test cases from the
model), as opposed to checking logs of the running program against the
model.

Covers, at model sizes: S1, S2, S3, S4; M1b, M1c, M2, M3, M4; U1, U2, U3,
U4; T1, T2, T2b, T3, T4, T4b, T5, T6, T7; including every reading order,
torn line and shared-id case.

## Layer 3: reference model and random comparison

A second implementation of the whole rule book, in Python, written to be
obviously correct and slow: it keeps the list of all lines read and recomputes
everything from them on each query.

- A generator produces random sequences of user actions (section 3, 5.6,
  6, 7.3, 8.5), of field events (0.7: input in a field, also input that
  leaves its content as it was,
  Enter, "Save", each followed by any other action), of actions that had
to wait (0.1: a control is chosen from the screen as it is, then a read
pass or another action runs, then the chosen control is used), of navigation (10.2,
  10.7: another day or view, opening and closing a task view, the panel
  and a note, and the taps 10.2 says do nothing) and read passes, with random titles, days, lengths and
  times. An edit is also made to stop at 1.12 step 2 (the own log is
  changed behind the app), at step 3 (a line with `c` = 2^53 − 1 and an
  `l` ahead of the clock is planted) or to fail at step 5 (the fake
  folder fails the append), so that what 0.7 says about a stopped commit, the action after
  it, and fields in "Folder unavailable" mode is compared too.
- Each sequence runs on the core and on the reference model. After every
  step all visible state must be equal: lists and their order, day lines,
  offers and button colours, notes, timer state, undo offers, every string.
- Failing sequences are shrunk to a minimal case and kept as regression
  tests.

Covers what the TLA+ models leave out: fields (0.7), ordering (4.1–4.3), text formats
(0.4), "usually" (section 8), value validation (1.6), action rules
(section 3), panel ordering (5.5).

## Layer 4: seeded simulator

A single-threaded simulation of two or three installs with fake
implementations of the four interfaces, driven by one seeded random
generator. A failure is
reproduced from its seed.

Faults it injects:

- sync delivers any prefix of any log, in any order, late or twice;
- sync creates conflict copies; two installs share an install id;
- the app dies at every point inside an edit (before the append; during
  it, leaving any prefix of the line including the whole line without its
  final `\n`; after the flush and before the cache update);
- an append, a flush or a cache transaction fails (1.12 steps 5 and 6);
- lines are damaged on disk;
- the cache is deleted;
- the folder is unavailable;
- a device clock is ahead, behind, or jumps;
- a log vanishes from the folder and comes back, shrinks, is replaced by
  a different one of the same name, or cannot be read for a while (the
  resume test of 1.7 must fail and recover);
- the folder is changed (3.10), with and without unreadable logs.

After every step it asserts, as code, each guarantee in the tables of
`SPEC.md`: S1, S2, S3, S4, S5; M1, M1b, M1c, M2, M3, M4; T1, T2, T2b, T3,
T4, T4b, T5, T6, T7 (those marked "clocks do not jump" only in runs
without jumps; T7 only in runs with equal clocks); U1, U2, U3, U4. Each
is asserted only where `SPEC.md` claims it: S3 and the timer guarantees
not between installs sharing an id; T1 and T6 not for an install that
cannot make edits; U2 only for an Undo whose edit was written and applied or dropped at
1.12 step 1 (not one stopped at step 2 or 3 or failed in step 5 or 6);
U3 only for an edit written and applied (1.12 steps 5 and 6 succeeded); U1 not for
an install with a lost own line (below);
S3 and T1–T7 not for an install whose cache was rebuilt while lines
it had read could not be read from the folder (a log missing, unreadable,
shrunk, replaced or left out at a folder change, or a damaged line), nor
for one that had written a line and not yet applied it when that line
could no longer be read from its own log (the line damaged, or the log
missing, shrunk, replaced or left out at a folder change); and T6 not in
a run in which either happened to any install, nor T7 for a task such an
install has timed. The simulator does not put a cache back to an older
state. At the end of a run, after all lines are
delivered, it asserts all installs are equal (S4) and at most one timer runs
(T6); these two only in runs where no fault destroyed a line (no damaged
line, no replaced or shrunk log, no log left out at a folder change),
since `SPEC.md` claims them only when every line reaches every install.

## Layer 5: planted bugs

Mutation testing on the core (Mull): a tool makes one small change at a time
(a `<` to `<=`, a removed line, a swapped constant) and runs layers 2–4.

- The build fails if any planted bug in the core survives, except those on
  a reviewed list of changes that provably do not alter behaviour.
- Run in full before each release and on changed files on every build.

## Memory safety

The core is C, so every run of layers 2–4 is built with AddressSanitizer and
UndefinedBehaviorSanitizer and fails on any report. The log-line parser
(1.3) and the value validation (1.6) are fuzzed with arbitrary bytes.

## Layer 6: rule coverage

- Every check in layers 2–4 names the rule or guarantee numbers it
  enforces.
- A script reads `SPEC.md`, lists every rule number and guarantee id, and
  fails the build if one is named by no check.
- A fixed set of example log files with their expected cache contents
  ("golden files") is run on both Windows and Android builds, to pin the
  file format (1.3) and the merge rule (1.5) byte for byte.

## Not covered

- Layout and visual design: reviewed against the design canvas by eye.
- That each interface reports what the user did (each input in a field and the text now in it,
  Enter, a tap, a drop and its target) to the core faithfully. The rules
  for fields (`SPEC.md` 0.7) are in the core and are tested there.
- The real sync tool and the real file system: layer 4 fakes them. The
  assumption in `SPEC.md` section 1 (the sync tool does not lose lines)
  stays an assumption.
- Sizes beyond what the model checker finishes: layers 3 and 4 sample them
  at random; they do not exhaust them.

## Order of building

1. Core interfaces and the reference model (layer 3's second half), since
   it is the simplest reading of the rule book.
2. Core, developed against layer 3.
3. Layer 2 adapters, one model at a time, starting with `WaypointStore`.
4. Layer 4.
5. Layers 5 and 6 as gates.

## Background

- MongoDB, "eXtreme Modelling in Practice": https://arxiv.org/abs/2006.00915
- MongoDB, "Conformance Checking at MongoDB": https://mongodb.com/blog/post/engineering/conformance-checking-at-mongodb-testing-our-code-matches-our-tla-specs
- Howard et al., "Smart Casual Verification of the Confidential Consortium Framework" (NSDI '25): https://www.usenix.org/conference/nsdi25/presentation/howard
- "How We Built Cedar: A Verification-Guided Approach": https://arxiv.org/pdf/2407.01688
- Deterministic simulation testing: https://martinfowler.com/articles/deterministic-simulation-testing.html
- TigerBeetle VOPR: https://docs.tigerbeetle.com/about/vopr
- Mull, mutation testing for C: https://github.com/mull-project/mull
