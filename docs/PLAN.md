# Waypoint build plan

How Waypoint gets built from `spec/` by several models, so that the result
is held to the rule book, costs few tokens and runs mostly in parallel.
Nothing here is product code. Rule numbers refer to `spec/SPEC.md`,
layers to `spec/HARNESS.md`, style ids to `docs/STYLE.md`. "Erga" in older
files is Waypoint's old name.

Status: accepted 2026-12-07. Davy asked for autonomous work, so the
recommendations of section 6 are the decisions; they are written into
`docs/STYLE.md` as CONV-1 to CONV-12. Building starts only when the
harness gate of section 5 is green.

## 1. The idea in one paragraph

Expensive models make decisions and check; cheap models write volume. A
planner cuts the rule book into **work orders**: small, closed tasks with
an exact C interface, the spec text they implement, and the harness checks
that prove them. A builder never reads `SPEC.md` or `STYLE.md` whole; it
reads one work order. The harness, not a reviewer, decides whether code is
done: tests come from the Python reference model and the TLA+ models, and
are written before the code, by someone else. A model is only asked to
judge what the harness cannot see.

## 2. Who does what

Prices per million tokens, input/output (Anthropic API list prices,
2026-11): Haiku 5.5 $0.10/$0.50, Sonnet 5.5 $2/$10, Opus 5.5 $4/$20,
Fable 5.2 $8/$40. Haiku is 20 times cheaper than Sonnet, so a Haiku retry
is almost free; what a retry really costs is wall-clock time and, if the
work order was vague, a wrong answer that still passes. That is why the
money goes into the work orders and the checks.

| Role | Model | Does | Does not |
|---|---|---|---|
| Architect | Fable 5.2 | Milestone decomposition for the hard milestones (M2 storage, M5 timer); answers spec questions with Davy; re-plans a work order that failed on Sonnet | Write product code |
| Planner | Opus 5.5 | Writes the work orders from the architect's decomposition (all of M1, M3, M4, M6); keeps `docs/workorders/` consistent with the header | Write product code |
| Test author | Sonnet 5.5 | Writes each work order's checks from the reference model before the code exists; proves each check fails on planted bugs (TEST-5) | Touch `core/src/` |
| Builder | Haiku 5.5 | Implements one leaf work order, in its own worktree, loops on `wo-check` until green | Touch tests, headers it was not given, or files outside the work order |
| Second builder | Sonnet 5.5 | Takes a work order after two failed Haiku tries; writes glue and modules that span several leaves (the read pass, the edit pipeline, the screen builder) | Change a check to get green (TEST-13) |
| First reviewer | Sonnet 5.5 | Reads the diff and the work order only: STYLE checklist, scope, evidence tags (section 8 of STYLE) | Re-run what the harness already proved |
| Milestone reviewer | Opus 5.5 | Once per milestone, reads the modules together: undefined behaviour, ownership, error paths, things that cross modules; signs off the equivalent-mutant list (layer 5) | Review per PR |

**Escalation ladder.** A *try* is one builder session that ends green or
gives up; inside it the builder may run `wo-check` up to 6 times.

1. Haiku, try 1.
2. Haiku, try 2, given only the failure digest of try 1 and its diff, not
   the transcript.
3. Sonnet, one try, same input.
4. Architect (Fable). A work order that beat Sonnet is almost always
   unclear, too big or has a wrong check. The architect fixes the work
   order or the check (with the test author), never the code.

**Rules that keep quality up and tokens down.**

- **Tests before code, by someone else.** The builder cannot weaken a
  check: a scope check rejects any diff outside the work order's file list.
- **A work order carries everything.** The spec text it implements is
  pasted in verbatim, with its rule ids. The STYLE rules that apply are
  pasted in as a short card. The builder reads nothing else, so it cannot
  guess from the wrong section.
- **One stable prompt prefix.** The conventions (section 6 decisions) and
  the STYLE card come first and are identical for every work order, so
  prompt caching pays for them once per batch. Caches are per model, which
  is another reason to send runs of the same tier together.
- **Short failure output.** `wo-check` prints a digest of at most 40
  lines: the first failing vector with expected and actual value, the
  rule id it checks, the top 5 frames of a sanitizer report. A retry reads
  the digest, not logs.
- **Reviews read diffs, not repos.** Only the milestone reviewer reads
  whole modules.
- **Calibrate early.** In M1, run 3 work orders with both Haiku and Sonnet
  at low effort and compare cost per *merged* work order (tries included).
  If Sonnet-low is cheaper per merge on some kind of work, give it that
  kind. Decide from measurement, not from this table.

## 3. Milestones

Each milestone ends with a gate: the harness layers named, sanitizers on,
gcc and clang (TEST-4), the Windows runs of section 3 (Wine and MSVC)
and, from M2, the Android emulator run (WIN-2), `rule_coverage.py --strict` for the rules the milestone covers,
Mull on the milestone's files with no surviving mutant outside the
reviewed list, and the Opus milestone review.

**Windows and Android testing.** Three levels, so nothing waits on one
machine:

1. **Every build, in the cloud.** The core and its C tests are
   cross-compiled for Windows with MinGW (gcc and clang) and run under
   Wine; the MSVC compile runs on GitHub's `windows-latest` runner, which
   also runs the C tests natively (WIN-2). For Android, the core and its C
   tests are built with the NDK and run on an Android emulator (x86_64
   system image, KVM-enabled Linux runner).
2. **Shell builds, in the cloud.** The Windows shell runs under Wine for
   smoke checks (it starts, draws, accepts input); the Android app runs on
   the emulator with Compose UI tests and screenshots compared against
   `design/`.
3. **Real hardware, occasionally.** WIN-1 says Wine is a first check
   only (in Homeros, tests that caught every plant under Wine missed 3 of
   4 on real Windows). TheAlien is used for occasional intensive runs, not
   as a gate on every change: the full layer 4 simulator and mutation run
   on real Windows at M2, M7 and before each Windows-shell release, and
   whenever a Wine-only difference is suspected. Only in Waypoint's own
   subfolder of `C:\Users\dvdsc\Claude code`. TheAlien is offline until
   about Wednesday 9 December; nothing before M2's sign-off needs it.

**Builds for Davy's work device.** Every merge to `main` produces a
Windows build in the cloud (MinGW cross-compiled, smoke-tested under Wine,
also built with MSVC on `windows-latest`), published as a GitHub
pre-release named by date and commit, so a build can be downloaded at any
time without waiting for a TheAlien run. Until the Windows shell exists
(M8) this is the core's test runner only; from the first M8 work order on
it is the app. Pre-release builds are unsigned, so Windows SmartScreen
will warn on first start; signing is a decision for later.

| | Milestone | Rules | Gate (harness layers) | Planner | Main builders |
|---|---|---|---|---|---|
| M0 | Harness ready | | Section 5 of this plan | Fable, with the harness session | Sonnet |
| M1 | Leaves: pure functions, no SQLite, no host | 0.1–0.7, 1.3, 1.4, 1.5 (comparison), 2.1–2.6 (values), 3.1, 8.1 | Vectors from the reference; fuzzing of the parser | Opus | Haiku (15 of 18) |
| M2 | Store: cache, read pass, edits, startup | 1.1–1.14, 3.10 | Layer 2 `WaypointStore` replay; golden files; layer 4 subset (crashes, torn lines, failed appends) | Fable | Sonnet, Haiku for leaves |
| M3 | Items, actions, lists, fields, views | 2, 3 (without timer parts), 4, 0.7, 10.2 | Layer 3 differential for these rules | Opus | Haiku and Sonnet |
| M4 | Day fit, undo, midnight | 5, 7, 9 | Layer 2 `WaypointMove` and `WaypointUndo`; layer 3 | Opus | Haiku and Sonnet |
| M5 | Timer | 6, 10.3, 10.4 | Layer 2 bounded exhaustive driver, T1–T7; layer 3 | Fable | Sonnet, Haiku for 6.4, 6.5 arithmetic and texts |
| M6 | "Usually" and the screen | 8, 10 | Layer 3 for every visible string | Opus | Haiku and Sonnet |
| M7 | Hardening, core release candidate | all | Layer 4 full fault list; layer 5 in full; layer 6 strict; golden files under Wine, on the emulator and on real Windows (TheAlien); a large-folder timing (PERF-2, TEST-8) | Fable | Sonnet |
| M8 | Windows shell (Win32, Direct2D, DirectWrite) | none in the shell (STACK.md) | Builds on MSVC and MinGW; smoke checks under Wine; checked by eye against `design/` on TheAlien | Opus | Sonnet |
| M9 | Android shell (Kotlin, Compose, JNI) | none in the shell | Builds with the NDK; Compose UI tests and screenshots on the emulator; checked by eye on a device | Opus | Sonnet |
| side | Design tokens generator | 10.6 | Generated C and Kotlin match a fixture | Opus | Haiku |
| side | Android folder spike (STACK open point 1) | 1.1 | A note: can Waypoint and Syncthing-Fork share a folder on current Android? | | Sonnet |

The Android spike runs first among the side tasks, because if shared
folder access does not work, it changes the product, not just the code.

### Dependency graph

```mermaid
graph LR
  M0[M0 harness ready] --> M1[M1 leaves]
  M1 --> M2[M2 store]
  M2 --> M3[M3 items, actions, lists, fields]
  M3 --> M4[M4 day fit, undo, midnight]
  M3 --> M5[M5 timer]
  M4 --> M6[M6 usually, screen]
  M5 --> M6
  M6 --> M7[M7 hardening]
  M3 -->|API frozen| M8[M8 Windows shell]
  M3 -->|API frozen| M9[M9 Android shell]
  M7 --> R[release]
  M8 --> R
  M9 --> R
  T[design tokens] --> M8
  T --> M9
  S[Android folder spike] --> M9
```

Critical path: M0 → M1 → M2 → M3 → M5 → M6 → M7. M4 and M5 run side by
side. The shells start once the public header is frozen at the end of M3,
against a stub core that returns fixed `wp_screen` values, so UI work does
not wait for M4–M7.

Pure functions of later milestones (6.4 interval union, 8.3 "usually",
5.4 offer arithmetic, 10.4 texts) have no dependency on M2. When builders
are idle during M2 they can be pulled forward; their work orders are
written in the milestone they belong to.

## 4. Work orders

### 4.1 Template

Each work order is one file, `docs/workorders/<id>.md`. The planner fills
every field; a field that does not apply says "none". A builder that
finds a contradiction between the work order and a check stops and
reports it (STYLE: "when a rule and the work order disagree, stop and
ask").

````markdown
---
id: WO-1.06
title: JSON parser
milestone: M1
builder: haiku            # haiku | sonnet
depends_on: [WO-1.02, WO-1.03]
files:                    # the only files the diff may touch
  - core/src/json.c
  - core/src/json.h       # given; may not change its declarations
check: wo-check WO-1.06
---

## Goal
One sentence: what exists afterwards.

## Interface
The exact header text, pasted in. The planner writes the header; the
builder fills in the .c file. Every function: what it returns on success,
on each failure, and what its out-parameters hold on failure.

## Spec
The clauses implemented, verbatim from SPEC.md, each with its rule id.

## Requirements
Numbered, testable, each tagged with a rule id or STYLE id. Includes every
edge case the checks exercise (empty input, maximum sizes, the
2^53 boundary, invalid UTF-8, ...), so nothing in a check is a surprise.

## Not in this work order
What a builder might be tempted to do and must not (for example "do not
validate field values; WO-1.16 does").

## Style card
The conventions block (identical in every work order), then the STYLE
rules that apply here, one line each.

## Checks
Which vector files, fuzz targets and mutation scope `wo-check` runs, and
which rule ids they cover. Already written and seen to fail.

## Traps
Known ways to get this wrong (from the reference model, reviews, Homeros
lessons).
````

### 4.2 First pass: M1 work orders

All of M1 is pure functions over bytes, integers and plain structs. No
SQLite, no host interfaces. Every work order is checked against vectors
that the Python reference (`harness/reference/`) generates, plus fuzzing
where input comes from outside.

| Id | Work order | Rules | Depends on | Builder | Checks |
|---|---|---|---|---|---|
| WO-1.01 | CRC-32 (IEEE 802.3), incremental | 1.3 (a), 1.7 head | | Haiku | Known vectors; reference on random bytes; incremental equals one-shot |
| WO-1.02 | Growable byte buffer and arena: the one owner of growth | MEM-1, MEM-2, MEM-6, MEM-7 | | Sonnet | Growth across sizes with ASan; zero-length and NULL cases; allocation failure injected |
| WO-1.03 | UTF-8 decode and validate: scalar values only, no BOM at start | 1.3 (b), 0.3 | 1.02 | Haiku | Reference vectors; all overlong, surrogate and truncated forms; fuzz |
| WO-1.04 | Clean typed text: drop unpaired surrogates, control characters to U+0020 | 0.3 | 1.03 | Haiku | Reference vectors; see open question Q1 |
| WO-1.05 | White space and "clean a title" (trim, cut to 200 characters, trim again) | 0.5, 3.1 | 1.03, white-space table (H3) | Haiku | Reference vectors at 199/200/201 characters; every White_Space code point |
| WO-1.06 | JSON parser: strict RFC 8259, iterative (no recursion), keeps each value's bytes and each number's text, rejects duplicate names after decoding | 0.6, 1.3 (b, b2, c) | 1.02, 1.03 | Sonnet | JSONTestSuite cases; reference on generated documents; fuzz with exact-size buffers (TEST-3); deep nesting |
| WO-1.07 | JSON equality | 0.6 | 1.06 | Haiku | Reference vectors (`1` vs `1.0`, member order, `"a"` vs `"\u0061"`) |
| WO-1.08 | JSON writer in the form 1.12 step 4 fixes | 1.12 step 4 | 1.02, 1.06 | Haiku | Byte-for-byte against the reference writer |
| WO-1.09 | Parse one line into an edit, or "invalid" | 1.3 (d–g), 1.4 | 1.01, 1.06 | Haiku | Reference `parse_line` on generated valid and invalid lines; fuzz |
| WO-1.10 | Build one line from an edit | 1.3, 1.12 step 4 | 1.01, 1.08 | Haiku | Round trip with 1.09; byte-for-byte against reference `write_line` |
| WO-1.11 | Compare two `(stamp, value)` pairs | 1.5 | 1.06 | Haiku | Reference vectors including equal stamps with different value bytes and a prefix value |
| WO-1.12 | Days: validity, clamping of today, weekday, next and previous day, "7 December 2026" | 0.1, 2 (day), 10.2 | | Haiku | Every day of 1970–9999 against Python `datetime` (exhaustive, it is only 2.9 million days) |
| WO-1.13 | Text formats: minutes (0.4), `HH:MM`, `M:SS`, "N damaged lines skipped" | 0.4, 1.9, 10.4, 10.7 | 1.02 | Haiku | Exhaustive over 0–1440 minutes; reference vectors |
| WO-1.14 | Number field filter | 0.7 | 1.03 | Haiku | Reference vectors; non-ASCII digits are not digits |
| WO-1.15 | Item ids: generate from 8 random bytes, recognise kinds | 0.3, 2 | | Haiku | Vectors; every kind letter; wrong lengths and upper case |
| WO-1.16 | Allowed values and effective value for every field of section 2 | 1.6, 2.1–2.5 | 1.06, 1.07, 1.12 | Sonnet | Reference `items` on generated values, allowed and not; the `partOf(start)` rule |
| WO-1.17 | Title key: NFC, white space runs to one space, simple lowercase | 8.1 | 1.03, 1.05, utf8proc (H3) | Haiku | Reference vectors, including characters whose full and simple lowercase differ |
| WO-1.18 | Ids and days as fixed-size values in the public header, conversion helpers | 0.3, 0.1 | 1.12, 1.15 | Haiku | Round trips; refusal of wrong lengths |

Waves (each wave runs in parallel):

1. 1.01, 1.02, 1.12, 1.15
2. 1.03, 1.13, 1.18
3. 1.04, 1.05, 1.06, 1.14
4. 1.07, 1.08, 1.09, 1.17, then 1.11 and 1.16 (they need 1.09 and 1.07)
5. 1.10

### 4.3 One work order written out in full

So the level of detail is concrete, here is WO-1.09 as the planner would
deliver it (header names follow the recommendations of section 6).

````markdown
---
id: WO-1.09
title: Parse one line into an edit
milestone: M1
builder: haiku
depends_on: [WO-1.01, WO-1.06]
files: [core/src/line.c, core/src/line.h]
check: wo-check WO-1.09
---

## Goal
`wp_line_parse` decides whether one line of a log is valid (SPEC 1.3) and,
if it is, gives the edit it holds (1.4).

## Interface (core/src/line.h, given)
typedef struct wp_write {
    wp_span item, field, value;   /* offsets into the line: value is the
                                     raw JSON bytes as they appear */
} wp_write;
typedef struct wp_edit {
    int64_t l, c;
    char d[17];                   /* 16 hex digits and NUL */
    wp_write *writes;             /* in the order of the line */
    size_t write_count;
} wp_edit;
/* `line` is the bytes up to and including '\n'.  On WP_OK, *valid says
   whether the line is valid; if it is, *edit is filled and its writes
   live in `arena`.  WP_ERR_NO_MEMORY: nothing is filled. */
wp_err wp_line_parse(const uint8_t *line, size_t len, wp_arena *arena,
                     bool *valid, wp_edit *edit);

## Spec (verbatim)
1.3 ... [the whole of 1.3 and 1.4, pasted]

## Requirements
1. (1.3) A line without a final '\n' is invalid. Bytes after the first
   '\n' are an error of the caller: assert.
2. (1.3) The first 8 bytes are lowercase hex; byte 9 is a space. Upper
   case hex is invalid.
3. (1.3 a) CRC-32 of J, as wp_crc32, equals the 8 hex digits.
4. (1.3 b, b2, c) J parses with wp_json_parse; any parse refusal is
   "invalid", not an error. Only WP_ERR_NO_MEMORY from the parser is
   passed on.
5. (1.3 d) J is an object with members l, c, d, w; other members ignored.
6. (1.3 e) l and c are integers by 0.6 with 0 <= value < 2^53: decide from
   the number's text (no leading zero, no '-0', at most 16 digits, then
   compare), never by converting a longer text (MEM-4).
7. (1.3 f) d is exactly 16 lowercase hex digits, after decoding escapes.
8. (1.3 g) w is a non-empty array of 3-element arrays, item and field
   strings, no repeated (item, field) after decoding escapes.
9. Duplicate detection must not be quadratic in the number of writes
   (PERF-2): sort pairs, then compare neighbours.

## Not in this work order
Applying the edit (1.5). Checking whether values are allowed for their
field (1.6, WO-1.16): any JSON value is accepted here.

## Style card
[conventions block] MEM-3, MEM-4, MEM-6, PERF-2, ARCH-1 (use wp_crc32,
wp_json_parse; write no second parser or hex reader).

## Checks
- vectors/line_parse.jsonl, 40,000 lines from harness/reference/line.py,
  generated valid and invalidated one rule at a time; covers 1.3, 1.4
- fuzz/line_parse.c, 10 minutes in CI with exact-size buffers
- Mull on core/src/line.c: no surviving mutant

## Traps
- "\u0064" is a valid spelling of the member name "d".
- A line whose CRC is right but whose JSON has a trailing comma is invalid.
- `9007199254740991` is allowed, `9007199254740992` is not.
````

## 5. What the harness must provide before building starts (M0)

The harness session's branch `claude/harness-scaffold` already has the
CMake skeleton with sanitizers and gcc/clang, the draft API header, the
reference model for line format, merge, items, actions, day fit and undo,
the model export and replay adapters, the Python fakes and the rule
coverage script. Still needed, in order of need:

| Id | Prerequisite | Needed by | Why |
|---|---|---|---|
| H1 | Merge `claude/harness-scaffold` | M1 | Everything below builds on it |
| H2 | `.clang-format` (CONV-3) checked in, a format check in CI | M1 | Builders write in one idiom; formatting is never a review comment |
| H3 | Vendored, pinned SQLite amalgamation and utf8proc in `third_party/`, built without our warning flags; a White_Space table generated from the `PropList.txt` of the Unicode version that utf8proc pins | M1 (utf8proc), M2 (SQLite) | utf8proc 2.12 has no White_Space property (checked in its header: only the bidi class "WS", which is a different set), so 0.5 needs this table |
| H4 | Vector pipeline: the reference writes `harness/vectors/*.jsonl`; one small C runner per module reads them and compares; every vector names its rule id | M1 | Leaf checks run natively under ASan and UBSan, with no Python in the process (simpler than ctypes under ASan) |
| H5 | `wo-check <id>`: builds, runs exactly the work order's checks, the scope check, and prints the 40-line digest | M1 | The builder's only loop; the main token saver |
| H6 | Scope check: a diff touching files outside the work order's list fails | M1 | Builders cannot edit tests or headers |
| H7 | Layer 1 check: the core's undefined symbols are compared with an allowlist (C library memory and string functions, SQLite); any file, clock, random or platform call fails | M1 | HARNESS.md layer 1, enforced from the first line |
| H8 | Fuzz targets template (libFuzzer, clang), with exact-size buffers | M1 | TEST-3; WO-1.03, 1.06, 1.09 |
| H9 | Mull on changed files, with a reviewed list of equivalent mutants | M1 | TEST-5, layer 5 |
| H10 | Windows in CI: MinGW cross-build of the core and C test runners, run under Wine; MSVC build and native run on GitHub `windows-latest` | M1 | WIN-2, without TheAlien |
| H10b | Android in CI: NDK build of the core and C test runners, run on an x86_64 emulator | M2 | The same core must pass on Android; golden files (layer 6) on both platforms |
| H10c | Pre-release job: on every merge to `main`, a Windows zip (MinGW build, Wine smoke test passed) attached to a dated GitHub pre-release | M8 (set up in M0) | Regular builds for the work device |
| H11 | C fakes of the four host interfaces (clock, random, folder, private storage), with fault injection points | M2 | The core's C tests and the layer 4 simulator |
| H12 | Python binding of the public API (ctypes or cffi) for layer 3 and the replays | M2 | Replays and the differential run the real core |
| H13 | Layer 3 generator and differential runner (Hypothesis), shrinking failures into regression files | M3 | |
| H14 | Timer bounded exhaustive driver | M5 | Planned in HARNESS.md layer 2 |
| H15 | Layer 4 seeded simulator | M2 (subset), M7 (full) | |

M1 can start when H1–H10 are done. H10b, H10c and H11–H15 are built while M1 runs.
Harness work orders are built by Sonnet and reviewed by Opus: a weak check
lets every later builder through, so this is not the place to save.

## 6. Decisions

STYLE.md's former "Gaps" section, and two questions the plan raised. All
were decided on 2026-12-07 as recommended below and are now in
`docs/STYLE.md` (CONV-n). The draft header on `claude/harness-scaffold`
already follows them.

| # | Question | Decision |
|---|---|---|
| D1 | C standard and compilers | C11 (as STACK.md says) with gcc, clang, MSVC and the NDK's clang. `-Wall -Wextra -Wpedantic -Werror` plus `-Wconversion -Wsign-conversion` on the core only |
| D2 | Naming | Public: `wp_` prefix, lower snake case for functions and types, `WP_UPPER` for constants and macros, no `_t` suffix (POSIX reserves it). Internal: `wp_<module>_<verb>` (`wp_json_parse`). One file pair per module: `core/src/json.c`, `json.h` |
| D3 | Formatting | Checked-in `.clang-format`: 4 spaces, opening brace on the function's own line and on the same line elsewhere, 100 columns. CI fails on any difference |
| D4 | Error convention | Functions that can fail return a status, results go through out-parameters, out-parameters are untouched on failure. Public `wp_status` as in the draft header; internally one `wp_err` enum (`OK`, `NO_MEMORY`, `FOLDER`, `CACHE`). "Invalid input" is not an error: a validator returns OK and sets `bool *valid` |
| D5 | Ownership and freeing | Init/free pairs (`wp_x_init`, `wp_x_free`, free accepts NULL). One `goto done` cleanup label for functions that hold more than one resource. Text the core returns lives in a per-call arena reset at the next call, as the draft header says. Growth only through the buffer of WO-1.02; offsets, not pointers, across growth (MEM-1) |
| D6 | Integer types | `size_t` for sizes, counts and indices; `int64_t` for times and the stamp's `l` and `c`; `int` for minutes, times of day and parts (they can go negative in arithmetic, such as free = budget - load); `uint8_t` for bytes; `uint32_t` for CRC. No unsigned type for a quantity that is subtracted |
| D7 | Headers | Include guards `WP_<MODULE>_H`. Each .c includes its own header first, then the C library, then third party, then other core headers. Every header compiles on its own (the build check exists) |
| D8 | `const`, `static`, `assert` | `const` on every pointer that is not written through; every function not in a header is `static`. `WP_ASSERT` stays on in release builds and aborts: the log design makes a crash lose nothing applied (1.8 repair), while running on after a broken invariant can write a wrong line that syncs everywhere. Never assert on outside input (MEM-4) |
| D9 | Logging | None in the core (it has no I/O of its own, layer 1). Tests observe through `waypoint_test.h`. Shells log as their platform does |
| D10 | Android | The core is compiled unchanged by the NDK. JNI glue lives in the Android shell, one thin C file, and follows STYLE. See D11 for threads |
| D11 | Threads in the shells | ARCH-3 says one thread, and the ARCH-4 exception lets folder and cache calls block. Recommendation: on both platforms the core lives on **one dedicated core thread**; the UI thread posts actions to it and draws the last `wp_screen` it sent back. Android forbids disk I/O on the main thread, and on Windows a slow synced folder would freeze the window. The core itself stays single-threaded; the exception is written down in STYLE as ARCH-3 requires |
| D12 | Storage and sync format (last gap) | Closed: SPEC section 1 defines it |
| Q1 | Unpaired surrogates (0.3) | The API takes UTF-8, which cannot carry an unpaired surrogate, yet 0.3 says the core drops them. Recommendation: shells pass WTF-8 (UTF-8 that may encode lone surrogates); the core drops them and also drops any invalid byte. Windows text arrives as UTF-16 and is converted with a lossless WTF-8 encoder in the shell. Needs a line in SPEC 0.3 or the header |
| Q2 | Who writes tests | Recommendation as in section 2: the test author (Sonnet) writes checks before the builder starts, and the scope check keeps builders out of them |

## 7. Order of the next steps

1. Done: the decisions of section 6 are in STYLE.md.
2. The harness session merges its scaffold (H1) and builds H2–H10.
3. The 18 M1 work orders are drafted in `docs/workorders/` (generated by
   `tools/workorders/gen.py`); Opus reviews them once the harness lands; Sonnet writes their checks and
   proves them against planted bugs.
4. M1 runs in five waves, with the cost calibration of section 2.
5. Fable decomposes M2 while M1 runs.

## M1 review follow-ups (for the M2 architect)

The Opus milestone review of M1 (2026-12-08) found these; the quick ones were fixed in the same PR, these are left for M2 to decide:

1. JSON parse memory: about 80 times the input at peak (56-byte nodes plus a copy into the arena). One huge line with a good CRC could fail every read pass on 32-bit Android. Either set a line-length limit in the spec (MEM-2: refuse with a message) or parse straight into the arena with smaller nodes.
2. Naming and shape: out-parameters come first in fmt, day, json_write, line_build and last in input, title, key, json, line; several names break `wp_<module>_<verb>` (wp_key, wp_is_hex16, wp_entry_cmp, wp_part_of, wp_value_*, wp_api_*). Settle one rule before M2 adds callers.
3. wp_stamp, wp_edit and wp_write live in line.h though stamp.h uses them; ids and days use char, values and line use uint8_t.
4. buf.c's WP_ALIGN is the union's size, not max_align_t's alignment (fine on all targets, wrong on i386).

## Leaves of M4–M6 (pulled forward during M2)

Built by their own thread while M2 runs (Davy, 2026-12-08: parallel
threads on isolated features). Pure functions, no store, new files only:

| Work order | Module | Rules | Builder |
|---|---|---|---|
| WO-4.01 | `fit.c`: day line, offer lines and button, offer order | 5.2, 5.4, 5.5 | Haiku |
| WO-5.01 | `measured.c`: union of intervals, measured minutes | 6.4 | Haiku |
| WO-5.02 | `timertext.c`: elapsed minutes, running card text, large timer display, "took N" | 6.5 (elapsed), 10.4, 10.5 | Haiku |
| WO-6.01 | `usually.c`: U from three samples, which note and its text | 8.3, 8.4 | Haiku |

The M4, M5 and M6 planners number their work orders after these and
call them instead of writing the formulas again (ARCH-1). Their callers
compute the inputs: free (5.1), which tasks are offered (5.3), a task's
segments, the samples (8.2).

Decided with them: `wp_fmt_minutes` takes `int64_t` (0.4 has no upper
limit; a day's free time, an elapsed timer and measured minutes can
pass 2^31 in theory, and the old `int` clamped them silently, MEM-2).
Free values and minutes counts are `int64_t` in these modules for the
same reason; lengths stay `int` (0–1440, section 2).
