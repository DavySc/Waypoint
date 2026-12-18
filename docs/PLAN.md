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
| side | Android folder spike (STACK open point 1) | 1.1 | A note: can Waypoint and Syncthing-Fork share a folder on current Android? Done 2026-12-12: `shell/android/tools/folder_spike.sh` on the CI emulator; docs/SYNC.md | | Sonnet |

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
5. Fable decomposes M2 while M1 runs (done: "M2 decomposition" below).
6. Opus decomposes M3 (done: "M3 decomposition" below).
7. Opus decomposes M4 (done: "M4 decomposition" below); its wave 1 and
   the M4 harness start before the M3 gate.

## M1 review follow-ups (for the M2 architect)

Decided in "M2 decomposition" below (D-M2-1 to D-M2-3; item 1 waits on Q1).

The Opus milestone review of M1 (2026-12-08) found these; the quick ones were fixed in the same PR, these are left for M2 to decide:

1. JSON parse memory: about 80 times the input at peak (56-byte nodes plus a copy into the arena). One huge line with a good CRC could fail every read pass on 32-bit Android. Either set a line-length limit in the spec (MEM-2: refuse with a message) or parse straight into the arena with smaller nodes.
2. Naming and shape: out-parameters come first in fmt, day, json_write, line_build and last in input, title, key, json, line; several names break `wp_<module>_<verb>` (wp_key, wp_is_hex16, wp_entry_cmp, wp_part_of, wp_value_*, wp_api_*). Settle one rule before M2 adds callers.
3. wp_stamp, wp_edit and wp_write live in line.h though stamp.h uses them; ids and days use char, values and line use uint8_t.
4. buf.c's WP_ALIGN is the union's size, not max_align_t's alignment (fine on all targets, wrong on i386).

## Early Windows build after M4 (Davy, 2026-12-08)

Davy chose a usable Windows build on his work device before the full
release: tasks, lists and day planning, without the timer (M5) or
"usually" (8.3). It changes the order, not the scope:

1. The Windows shell (M8) starts against the public header as soon as M3
   freezes it, in its own thread, with the stub core of the dependency graph.
2. The parts of M6 the early build needs (the screen model of section 10 for
   lists, the day and fields; not the timer bar or "usually") are pulled
   forward and built right after M4.
3. "M8a" is the first shell release: the M8 checks (MSVC and MinGW builds,
   Wine smoke test, a look on TheAlien) on the core as of M4, shipped as the
   H10c pre-release zip. Timer and "usually" controls are hidden, not stubbed.
4. M5, the rest of M6, and M7 continue as planned; the full M8 release follows M7.

Parallel threads (see "Parallel work" below) make this possible without
slowing the critical path.

## M2 decomposition

Architect's plan for M2 (store: SPEC 1.1–1.14 and 3.10), 2026-12-08.
The work orders are `WO-2.01` to `WO-2.14` in `tools/workorders/gen.py`
(regenerate `docs/workorders/` with `python3 tools/workorders/gen.py`).

### Shape

Section 1 becomes one stateful struct, `wp_store` (`core/src/store.h`,
its text fixed in WO-2.09), and modules that act on it. Leaves first,
glue last; nothing below the line calls anything above it.

| Layer | Module (work order) | What |
|---|---|---|
| API | `api_store.c`, `core.h` (2.13); `test_entries.c` (2.14) | `wp_open`, `wp_close`, the two read-pass triggers, the folder change; the store parts of `waypoint_test.h` |
| Life | `store.c` (2.11), `folderchange.c` (2.12) | Startup, read pass with its last step, rebuild, exits, "Folder unavailable" and attempts; 3.10 |
| Steps | `readpass.c` (2.09), `edits.c` (2.10) | The logs of one pass; the six steps of an edit |
| Cache | `cache.c` (2.05), `entries.c` (2.07), `effective.c` (2.08) | SQLite file, schema, positions, N, counted transactions; the merge, (L, C); 1.6 and 1.12 step 1 |
| Leaves | `logname.c` (2.03), `hlc.c` (2.04), `files.c` (2.06) | Log names and order; clock clamp, new stamp, clock warning; the host folder calls |

An edit never runs a read pass itself: it sets `store->due` (catch up or
rebuild) and the action layer calls `wp_store_after_action` when the
action ends; inside the last step of a pass the pass runs it when it
ends (1.9, 1.12 step 2). The last step of a read pass is a function
pointer in the store that M5 sets (6.3); in M2 it is NULL.

### Decisions

| # | Decision |
|---|---|
| D-M2-1 | M1 follow-up 2, naming and parameter order. One rule, now in STYLE CONV-2 and CONV-4: `wp_<module>_<verb>` with `<module>` the file name, or `wp_<module>` alone for a module's one function (`wp_crc32`, `wp_key`); a `wp_buf` appended to comes first, other out-parameters last. That leaves three signatures (`wp_input_clean`, `wp_title_clean`, `wp_key`) and nine names to change (WO-2.01). The M1 work order files keep their old interface text as a record. |
| D-M2-2 | M1 follow-up 3. `wp_stamp` is defined once, in `waypoint.h` (it already is, identically); `stamp.h` includes it, `line.h` includes `stamp.h`. Without this no file can include both `waypoint.h` and `line.h`, which the API layer must. `uint8_t` for byte strings of any content, `char` for fixed NUL-terminated ASCII (ids, days, a stamp's `d`) and host paths: the M1 code already does this; written into CONV-2. The three private copies of 2^53 become `WP_INT_LIMIT` (ARCH-1). |
| D-M2-3 | M1 follow-up 4. `WP_ALIGN` becomes `_Alignof` of the scalar union (WO-2.01; MSVC has no `max_align_t` in C). |
| D-M2-4 | M1 follow-up 1, parser memory: see Q1. No parser rewrite in M2. The read pass resets its arena before every line (MEM-7), so peak memory is one line's parse (about 80 times the line), not the pass's. With the proposed limit that is about 5 MB at most. |
| D-M2-5 | Cache file: SQLite with `journal_mode=WAL`, `synchronous=NORMAL`. Per-line transactions are what 1.7 and the fault counts of `waypoint_test.h` need, and NORMAL in WAL mode does not sync on every commit, so a rebuild of thousands of lines is not thousands of fsyncs. Safe because the logs are the truth: step 5 flushes the line before step 6 commits, so a power cut that loses the newest commits is the "died between steps 5 and 6" case the design already covers. Measured in M7 (PERF-3). Consequence: `wp_private.delete_cache` must delete SQLite's side files too (`-wal`, `-shm`, `-journal`), or a new cache can pick up a stale log of the old one; WO-2.13 changes that comment in `waypoint.h`, H11 and the shells implement it. |
| D-M2-6 | Objects that outlive a call (`wp_core`, `wp_cache`) are allocated from an arena of their own and freed with it, so all allocation still goes through `buf.c` (CONV-5, ARCH-1). |
| D-M2-7 | The cache's generation (for `wp_test_read_cache_file`) is SQLite's `randomblob(8)`: it is used only to tell caches apart in tests, so it may not draw on the host's random interface (whose draws are fixed by the header for the comparison). |
| D-M2-8 | `waypoint_test.h` gets two entry points (WO-2.14): `wp_test_edit` (one edit of raw writes, so layers 4 and 6 can make edits before M3 has actions; mirrors `App.edit` of the reference) and `wp_test_store_shown` (banner, damaged lines, clock warning, folder error, before M6 has the screen). The test entry points are compiled into every build until the shells exist; leaving them out of app builds is an M8 work item. |
| D-M2-9 | Private storage is outside input (MEM-4): a stored install id that is not 16 lowercase hex digits counts as none (a first run); a folder path that is empty or holds a NUL counts as none. See Q2 for failing calls. |

### Harness items, in the order they are needed

| Order | Item | Needed before | What M2 needs of it |
|---|---|---|---|
| 1 | H3 (SQLite part) | Wave 1 (WO-2.05) | Pinned SQLite amalgamation in `third_party/sqlite`, built without our warning flags with `SQLITE_THREADSAFE=0` and `SQLITE_OMIT_LOAD_EXTENSION`, for gcc, clang, MinGW, MSVC and the NDK; `sqlite3_*` added to the layer 1 symbol allowlist |
| 2 | H11 | Wave 1 (WO-2.06) for the fakes; wave 3 (WO-2.09) for the scenario runner | C fakes of the four interfaces in `harness/fakes/c/`, the same faults as `harness/fakes/interfaces.py` (folder away, read-only, unreadable files and from-offset, fail append, short write, fail flush, die at a point: every later callback fails and touches nothing, lock held, clock set and jumped, forced random bytes; `delete_cache` removes the side files). Plus `harness/ctests/scenario.h`: reads scenarios from `storage.tsv` and replays them on the fakes, and a `storage` generator in `harness/vectors/gen.py` that runs the same scripts on `reference/storage.py App` and records the expected state |
| 3 | H10b | The M2 gate; best as soon as WO-2.05 merges, so SQLite under the NDK is seen early | NDK build of the core and every C check, run on the emulator, including `golden_test.c` |
| 4 | H5b (new: extend `wo-check`) | Wave 6 (WO-2.14) | A work order may name extra checks (ctest names and pytest node ids) that `wo-check` runs; the pytest ones against the shared library of H12, built without sanitizers |
| 5 | H12 | Wave 6 (WO-2.14) | Shared library target with the test entry points; `harness/compare/core_adapter.Core` loads symbols lazily (M2 has no `wp_screen_now`) and gains the store calls of `waypoint_test.h`; an adapter for `harness/replay/store.py` (`clone`, `apply_line`, `entry`, `next_stamp`, the install id forced per model device); a CI job that sets `WAYPOINT_CORE_LIB` |
| 6 | H15 (subset) | The M2 gate | Store-only runs of `harness/sim`: user ops are raw edits only (`App.edit` on the reference, `wp_test_edit` on the core); faults: die before, during and after the append, append fails, short write, flush fails, cache transaction fails, cache deleted or unreadable, folder away or read-only, log unreadable, vanish and come back, damaged line, power cut, shrink, replace, folder change; checks S1–S5 only. A `CoreHost`/`CoreInstall` pair over H12 |

### Waves

A wave starts when the work orders it depends on are merged and the
test author has written and planted its checks.

| Wave | Work orders | Builders |
|---|---|---|
| 1 | 2.01 M1 conventions; 2.03 log names; 2.05 cache file; 2.06 folder calls | Sonnet, Haiku, Sonnet, Haiku |
| 2 | 2.04 clock and stamps; 2.07 entries and merge; 2.02 line limit (Q1 answered yes) | Haiku, Sonnet, Haiku |
| 3 | 2.08 effective value; 2.09 read pass | Haiku, Sonnet |
| 4 | 2.10 edits; 2.11 startup and life; 2.12 folder change | Sonnet ×3 |
| 5 | 2.13 public API | Sonnet |
| 6 | 2.14 test entry points | Sonnet |

Gate after wave 6: layer 2 `WaypointStore` replay on the core (both
configs), the golden lines and golden files on Linux, Wine, MSVC and the
emulator, the H15 subset over many seeds, `rule_coverage.py --strict` for
1.1–1.14 and 3.10, Mull on the M2 files, the Opus milestone review.

### Checks the test author writes, per work order

All C checks are `harness/ctests/<module>_test.c` (what `wo-check` runs);
vector files are `harness/vectors/<name>.tsv` written by
`harness/vectors/gen.py` from the reference. "Scenarios" means the H11
runner over `storage.tsv`.

| Work order | Check to write | Rules |
|---|---|---|
| 2.01 | None new: the M1 checks with the renames applied (the builder renames identifiers in the tests; the first reviewer rejects any other test change) | |
| 2.02 | Three vectors in `line.tsv` at WP_LINE_MAX − 1, WP_LINE_MAX, WP_LINE_MAX + 1 bytes, after the reference's `parse_line` has rule (h); an allocation-hook check that the long line takes no memory | 1.3 |
| 2.03 | `logname_test.c`, `logname.tsv`: `is_log`, `by_name`, the order of `_read_logs`, `_copy_name`'s format | 1.1, 1.7, 3.10 |
| 2.04 | `hlc_test.c`, `hlc.tsv`: `next_stamp`, `Install.now`, `clock_warning` at their boundaries | 0.1, 1.11, 1.12, 1.14 |
| 2.05 | `cache_test.c` (no vectors): open/usable cases, create, reopen, positions, N, faults `{good, failing}`, commit failure, copy, peek; ASan and the allocation hook | 1.7, 1.9, S5 |
| 2.06 | `files_test.c` on the H11 folder: list sizes and failure, read in pieces, shrink during read, append as one call, repair cases, every allocation failing in turn | 1.8, 1.12 |
| 2.07 | `entries_test.c`, `entries.tsv`: line sequences in two orders against `merge.fold` and `greatest_lc` (shared stamps, value-byte ties, prefixes, escapes, NUL in names) | 1.5, 1.6, 1.11, S1, S2 |
| 2.08 | `effective_test.c`, `effective.tsv`: `Install.value` and `Install._kept` for every field and kind, no entry / allowed / not allowed, unknown fields, 0.6-equal but byte-different values | 1.6, 1.12 |
| 2.09 | `readpass_test.c`, scenarios: damaged and torn lines, partial last line, growth, resume test failing (shrunk, replaced, first line changed), unreadable own-id and other logs, list failing, counting N, transaction *n* failing for every *n* | 1.7, 1.9, 1.10, S1 |
| 2.10 | `edits_test.c`, scenarios: every outcome; own log missing, grown, shrunk, unreadable, replaced at equal length; stamp limit; append, short write, flush failing; step 6 failing in and out of a rebuilding last step; bytes equal `write_line` | 1.10, 1.12, S3, S5 |
| 2.11 | `store_test.c`, scenarios: first run, id without folder, non-hex id, lock held, cache missing/junk/other id, default folder missing or not creatable, torn own log, read-only folder, transaction *n* failing in a pass, a rebuild and an attempt, `due` after an action and after a last step | 1.1, 1.2, 1.8, 1.9, 1.10, 1.13 |
| 2.12 | `folderchange_test.c`, scenarios: same path, new folder not listable or not writable, same-name equal/different/unreadable, taken `.from-` names, unreadable source log, unlistable source, copy failing half-way, forget failing | 3.10 |
| 2.13 | `api_store_test.c` on the H11 fakes: open/close cycles, every exit status, lock held, change folder through the API, `WP_INVALID_ARGUMENT`, allocation failures without leaks | 1.8, 1.13, 3.10 |
| 2.14 | `test_entries_test.c`: every scenario of 2.09–2.12 through the public and test API. `golden_test.c` with `harness/golden/` (log folders and their expected caches, from the reference; runs without Python, so also on Wine and the emulator). Through H5b and H12: `test_golden_lines.py` with the core, the `WaypointStore` replays with the core | 1.3, 1.5, 1.6, 1.9, 1.11, 1.12, 1.14, S1–S5 |

### Questions for Davy (behaviour)

- **Q1. A line-length limit.** Decided yes by Davy (2026-12-08); now SPEC 1.3 (h). Proposal was: add to 1.3 "(h) the line,
  with its final `\n`, is at most 65,536 bytes". The app's own lines
  are under 2 KB (a title is at most 200 characters), so nothing it
  writes is affected; without a limit one huge line with a good CRC
  (damage, or a buggy other version) makes every read pass fail for
  lack of memory on a small phone, which the rule book does not
  describe at all. Being a validity rule, it is the same on every
  install, so S1 still holds. WO-2.02 implements it once the rule is in
  the spec and the reference. If no: we shrink the parser's memory
  instead, but a big enough line still needs a rule for what a pass
  does when memory runs out.
- **Q2. App-private storage that fails.** Decided by Davy (2026-12-08) as proposed; now SPEC 1.2. The rule book does not say
  what happens when reading or writing the install id or the folder
  path fails (the reference's fake cannot fail). Proposal, as WO-2.11
  and WO-2.12 now say: at start, "Cannot open local data" and exit;
  when storing the new folder in 3.10, "Cannot use this folder" (the
  copies stay, as for a failed copy). Also D-M2-9: a stored id that is
  not 16 hex digits counts as no id (a first run with a new id).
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

## M3 decomposition

Architect's plan for M3 (items, actions, lists, fields, views: SPEC 0.7,
sections 2, 3 without timer parts, 4, 10.2), 2026-12-09, Opus. The work
orders are `WO-3.01` to `WO-3.12` in `tools/workorders/gen.py`
(regenerate with `python3 tools/workorders/gen.py`). Template: "M2
decomposition" above.

### Shape

M2 made the store. M3 puts the state of the screen next to it in
`wp_core` and adds the modules that read the cache as items and turn user
events into edits. Nothing below the line calls anything above it.

| Layer | Module (work order) | What |
|---|---|---|
| API | `api_ui.c` (3.12); `api_fields.c`, `api_store.c` changes, `test_entries.c` clone (3.11) | Every entry point of `waypoint.h` that M2 did not make, `wp_screen_now`, `wp_time_passed` |
| Frame | `ui.c`, `core.h` (3.11) | What every user action does around its rule: checks, refresh, folder error, the commit of 0.7 before it, the commit itself |
| Screen | `screen.c` (3.10) | `wp_screen` from store, views, fields and snapshot |
| Rules | `actions.c` (3.08), `fields.c` (3.09) | 3.2–3.9 as one edit each; dirty contents, what a field shows, the input test, discards |
| Model | `items.c` (3.05), `lists.c` and `labels.c` (3.06) | The snapshot of effective values; the orders of section 4; fixed texts |
| Leaves | `record.c` (3.03), `newvalue.c` (3.07), `views.c` (3.04), the store's change token (3.02) | Decoding one value; the arithmetic and JSON of section 3; the 10.2 state machine |

`wp_core` gains: `items` (the snapshot), `ui` (view, day, task view,
panel, note), `fields` (dirty contents), `act` (an action's arena),
`shown` and `screen` (the last screen). Views and fields are plain state;
rules about whether a control is shown live in `api_ui.c` (one table,
after `views.py _control`).

### Decisions

| # | Decision |
|---|---|
| D-M3-1 | **M3 builds the screen of what its rules show** (views, days, lists, cards with start, length and step texts, the task view with fields and steps, Settings, the banner), not M6. Layer 3 compares screens, so M3 cannot be checked without one, and it gives the Windows shell a real core to link at the end of M3. Later milestones add their parts to `screen.c` (M4 day line, panel, undo lines; M5 timer control and display, question, its `next_change`; M6 notes). This shrinks item 2 of "Early Windows build after M4" to what M4 itself adds. |
| D-M3-2 | **Item snapshot.** Every task's and step's effective values and the budget are read in one pass over the entries (`wp_entries_each`), decoded into records, and kept until the cache changes (`items.c`). A query per field per card would make every keystroke cost a scan of the cache after a year of use (PERF-2). The cache changes only by committed transactions or by being replaced, so a token (`cache_serial`, commits of the open cache: WO-3.02) tells when to reload. M7 measures it on a large folder. |
| D-M3-3 | **Arenas and ownership** (M2 lesson). `store->arena` is scratch reset by every entry point, by `wp_edits_make` and by every read pass: M3 keeps nothing there across a call into `edits.c` or `store.c`. `core->act` holds one user action's writes (reset at each user action; the commit of 0.7 is one). The snapshot owns two arenas of its own; a reload invalidates record pointers, so code holds `wp_id` values across any call that can reload (an edit, a read pass). `core->shown` holds the screen and is reset only by `wp_screen_now`; the screen copies every text, so it never points into the snapshot. Each dirty field owns its content in a `wp_buf`. Every interface in the work orders says which of these a pointer lives in. |
| D-M3-4 | Every edit is followed at once by `wp_store_after_action` inside the one edit helper of `actions.c`, as the reference runs what is due as soon as `edit` returns (`storage.py _after_this`). So a commit of 0.7 that leaves a rebuild or catch-up due has it run before the action after it. M4 adds undo slots and M5 the timer rule to that same helper. |
| D-M3-5 | **Out of memory after a side effect** (M2 lesson). What a call finished stays done: an edit written stays written and its field is clean; an action that ran out of memory in `wp_store_after_action` after its edit reports its result and `WP_ERR_NO_MEMORY`. The view state changes only through `views.c`, which cannot fail, after the step that can; a dirty content is replaced by building the new one first and swapping. `waypoint.h` says this (H-3 below). |
| D-M3-6 | **After an exit status** (M2 lesson) every entry point returns the same status and does nothing; `wp_screen_now` returns NULL. M2 already did this for its entry points; the header now promises it (H-2). |
| D-M3-7 | **Every entry point exists from M3 on.** The controls of M4–M6 (`wp_move_to_next_day`, the timer controls, the question, `wp_undo`, `wp_use_usual`, `wp_keep_length`, `wp_open_panel`, `wp_open_note`) run the frame (checks, commit of 0.7, folder error) and then find their control not shown, which is true of the M3 screen. Their milestones replace the control test and add the rule. `wp_time_passed` refreshes. So the shell can link and run the real core at the end of M3. |
| D-M3-8 | A cache error met while reading for a call (snapshot, screen) is 1.9 as for an edit (M2 took the same line for reads in steps 1–3 of 1.12): a rebuild is due and runs at once; the user action in progress is not carried out; the call returns `WP_OK` or the exit status. |
| D-M3-9 | Arguments are checked before anything, also before the refresh, so an invalid call changes nothing. The checks for ids, fields and stamps that the header did not list are written into `WP_INVALID_ARGUMENT` (H-4). |
| D-M3-10 | The timer rule of 3.4 and 3.5 (M5) and the undo slots of 7.1 (M4) are not in M3. Nothing in M3's vocabulary for layer 3 starts a timer, so no M3 check depends on them. |
| D-M3-11 | `values.c` stays the one owner of the icon list and of reading an integer of 0.6; it exports them (WO-3.03). The fixed texts of section 1 move to `labels.h` and `test_entries.c` uses them (ARCH-1). |
| D-M3-12 | **Data files** (M2 lesson, CRLF on Windows). Vector files are generated at build time and never committed. Any committed test data (regressions, `waypoint_h.frozen`, golden screens if any) is listed with `-text` in `.gitattributes`, and C readers open in binary mode and reject `\r`. |
| D-M3-13 | Layer 3 for a milestone runs under a **scope** (H13b): the operations of later milestones are left out, the reference has the features of later milestones switched off, and the parts of the screen they own are projected away on both sides. Each later milestone widens the scope; at M6 it is the whole comparison. |

### Changes to `waypoint.h`, all in one place

All of them are comment changes, made by WO-3.01 in wave 1. No
declaration, type, member, enum value or macro changes, so the ABI, the
shell's `stub_core.c` and `snapshot.c` stay as they are.

| # | Where | Change |
|---|---|---|
| H-1 | Top comment | "DRAFT" and "proposals until confirmed" go; conventions point at STYLE CONV-1–12; a new "Memory: who owns what" paragraph: what a shell passes is copied if kept; the screen and its pointers are valid until the next call on the same core or `wp_close` (a shell drawing on another thread draws a copy, as `shell/windows/src/snapshot.c` does); callback arguments are valid during the callback only; `wp_exit_message` text is static |
| H-2 | `WP_EXIT_*`, `WP_RESTART` | After an exit status every later call returns the same status and does nothing, `wp_screen_now` returns NULL, until `wp_close` (was: "the only call allowed is `wp_close`") |
| H-3 | `WP_NO_MEMORY` | Rewritten (D-M3-5): what the call finished stays, including an edit and the clean field it committed; what it had not begun is not done; what is shown is never half changed; the core stays usable (was: "Nothing was changed, except …", untrue once a commit of 0.7 precedes an action) |
| H-4 | `WP_INVALID_ARGUMENT` | Adds: an id with no NUL or of the wrong kind (task, step, `before`); a stamp whose `d` is not 16 hex and a NUL; a field's index out of range or an `item` of the wrong kind; `item` and `index` are not looked at where the kind uses none |
| H-5 | `wp_screen_now` | Says it applies what happens by itself first, how long the screen lives, and that it is NULL also after an exit status (and that a NULL leaves no earlier screen valid) |
| H-6 | `wp_screen` | Members of what is not shown or not open are zero |
| H-7 | `waypoint_test.h` top | Not "DRAFT, not compiled into the apps" but: compiled into every build until the shells exist (D-M2-8), not frozen, ownership and exit rule as in `waypoint.h` |

**When it is frozen.** The text lands with WO-3.01 in wave 1; the shell
threads build against it from then on (it is the freeze candidate). It is
frozen at the M3 gate, when the Opus milestone review signs it off. From
WO-3.01 on, `harness/tests/test_header_freeze.py` compares the header's
comment-stripped tokens with `harness/build_checks/waypoint_h.frozen`:
any declaration change fails CI unless that file changes in the same PR,
which only the architect approves, and the shell threads are told.

### Harness items, in the order they are needed

| Order | Item | Needed before | What M3 needs of it |
|---|---|---|---|
| 1 | Freeze guard | WO-3.01 | `harness/tests/test_header_freeze.py` and `harness/build_checks/waypoint_h.frozen` (-text) |
| 2 | Vector generators | Each wave | New generators in `harness/vectors/gen.py`: record, views, items, lists, newvalue, actions, fields, ui, screen (the test author's normal work, named in the table below) |
| 3 | `screen_json.h` | Wave 4 (WO-3.10) | A C serialiser of `wp_screen` to the canonical JSON of the M3 projection, so C checks compare screens with the reference |
| 4 | **H13b: the M3 scope for layer 3** | Wave 5 (WO-3.12) | `harness/compare/scope.py`: (a) operations filter: no press of `move_to_next_day`, `start_timer`, `stop_timer`, `still_working`, `stop_now`, `save_minutes_spent`, `undo`, `use_usual`, `keep_length`, `open_panel`, `close_panel`, `open_note`, `close_note`, no field event of `minutes_spent`; steps that make only such operations are left out of the scope's vocabulary; (b) a reference `App` subclass with later features off: `note` gives None, `took_text`, `running_card`, `timer_control`, `timer_display` give None, `offers` gives [], `question` False; (c) the projection, on both sides: drop `day.line`, `day.moved`, `todo.moved`, `deleted`, `panel`, `note`, `question`, and in every card `timer`, `timer_display`, `len_undo`, `len_undo_stamp`; (d) texts compared up to their first U+0000, as a C string reaches the shell. `record`, `check` and `compare` take a scope. Self-tests in `harness/tests/test_compare.py`: the scope's corpus reaches every M3 event, field kind, edit outcome (behind, refused, failed, rebuilt included) and view state; the plants of `plants.py` on M3 rules are found under the scope within the budget. Then `test_m3_on_the_core` in `harness/tests/test_compare_core.py` (corpus, regressions the scope admits, Hypothesis budget) and its line in `harness/build_checks/core_pytests.txt` |
| 5 | Settings before a folder change | Wave 5 (WO-3.12) | WO-3.12 gives `wp_change_folder` its control test (Settings shown, 0.1). `harness/sim/core.py change_folder` presses `show_view("settings")` first, and the test author makes `api_store_test.c` and `test_entries_test.c` call `wp_show_view(WP_VIEW_SETTINGS)` first |
| 6 | Symbol completeness | Wave 5 | `test_every_function_of_the_header_is_in_the_library`: every function declared in `waypoint.h` is defined in the shared library (nm) |

H11, H12 and H5b from M2 are used as they are. The store simulator (H15
subset) keeps running raw edits; giving it the actions of section 3 is an
M4 item, together with `wp_test_user_action`, whose first users are the
`WaypointMove` and `WaypointUndo` replays.

### Waves

| Wave | Work orders | Builders |
|---|---|---|
| 1 | 3.01 header; 3.02 change token; 3.03 records; 3.04 views | Haiku, Sonnet, Haiku, Haiku |
| 2 | 3.05 item snapshot; 3.06 lists and fixed texts; 3.07 values of section 3 | Sonnet, Haiku, Haiku |
| 3 | 3.08 user actions; 3.09 fields | Sonnet, Sonnet |
| 4 | 3.10 screen; 3.11 frame and field events | Sonnet, Sonnet |
| 5 | 3.12 controls, `wp_time_passed`, `wp_screen_now` | Sonnet |

Gate after wave 5: `test_m3_on_the_core` (layer 3 under the M3 scope),
every M1 and M2 check still green, `rule_coverage.py --strict` for 0.7,
2.1–2.6, 3.1–3.9, 4.1–4.4, 10.2, the C checks on Linux (gcc, clang),
Wine, MSVC and the emulator, Mull on the M3 files, the Opus milestone
review, which also signs off the header freeze.

### Checks the test author writes, per work order

C checks are `harness/ctests/<module>_test.c`; vectors are
`harness/vectors/<name>.tsv` written at build time by
`harness/vectors/gen.py` from the reference. "H11 fakes" are the C fakes
of the four interfaces. Every check that can run out of memory makes
every allocation fail in turn (`wp_buf_fail_after`) and checks for leaks
under ASan.

| Work order | Check to write | Rules |
|---|---|---|
| 3.01 | `test_header_freeze.py` with `waypoint_h.frozen` (tokens of today's header); the existing struct layout and event tests of `test_compare_core.py` | |
| 3.02 | Added cases in `cache_test.c` (commit count: +1 per commit, +0 for refused, failed, rolled back) and `store_test.c` (token after a pass that applied or counted a line, after a rebuild, unchanged after a pass that found nothing) | 1.7, 1.9 |
| 3.03 | `record_test.c`, `record.tsv`: every allowed candidate value of every field from `items.py`, decoded; defaults; icon index and name; `wp_values_int` boundaries | 1.6, 2.1, 2.2, 2.5, 10.6 |
| 3.04 | `views_test.c`, `views.tsv`: random transition sequences on the reference's `Ui` (refresh off), expected state and "task view closed" after each | 10.1, 10.2 |
| 3.05 | `items_test.c`, `items.tsv`: lines into a real cache; every record against `Install.value`, visibility, step counts; reuse without allocation; reload after a commit and after a remade cache | 1.6, 2.1, 2.2, 2.5, 2.6 |
| 3.06 | `lists_test.c`, `lists.tsv`: `todo_list`, `day_parts`, `steps` on task sets full of ties; labels; step text | 0.3, 4.1, 4.2, 4.3, 10.7 |
| 3.07 | `newvalue_test.c`, `newvalue.tsv`: clamps, put on day for every part and start, start set and cleared, place and budget JSON byte-equal to `write_line`, step pos at the 2^53 cap, step order exhaustive for n ≤ 6 | 1.12, 3.3, 3.6–3.9 |
| 3.08 | `actions_test.c`, `actions.tsv` on the H11 fakes: each rule method of `storage.py App` on the same setup, now and random bytes; own-log bytes, outcome and random calls equal; every "does nothing"; behind, refused, failed, rebuilt; a cache read error | 1.12, 3.1–3.9 |
| 3.09 | `fields_test.c`, `fields.tsv`: input test, dirty content, shown content, plain, discards from `fields.py` on random states; the 0.7 edge cases | 0.3, 0.7 |
| 3.10 | `screen_test.c`, `screen.tsv` with `screen_json.h`: reference states and their `screen()` under the M3 projection | 1.14, 4.1, 4.2, 4.4, 10.2, 10.6, 10.7 |
| 3.11 | `ui_test.c`, `ui.tsv` on the H11 fakes: field event sequences with read passes and the faults that stop a commit, against `fields.py`; every invalid field; the M2 API, store simulator and replay checks again | 0.1, 0.7, 10.1 |
| 3.12 | `api_ui_test.c`: every invalid argument of every entry point; every entry point after each exit status; allocation failures across a session. Through H12: `test_m3_on_the_core`, symbol completeness, the store simulator | 0.1, 0.7, 2.6, 3.2–3.9, 4.1–4.4, 10.1, 10.2, 10.6, 10.7 |

### Ambiguities named for builders and the test author (M2 lessons)

- **Memory across arena resets:** D-M3-3; each interface names its arena.
  The two traps: `wp_edits_make` resets `store->arena`, and an edit or a
  read pass may reload the snapshot.
- **Out of memory after a side effect:** D-M3-5; `wp_act_result` is set
  even when `WP_ERR_NO_MEMORY` comes after the edit.
- **Entry points after an exit status:** D-M3-6.
- **CRLF:** D-M3-12.
- **A title holding U+0000** (`\u0000` is allowed in a title): the
  snapshot keeps lengths; the screen gives a NUL-terminated copy, so a
  shell draws it cut there. The reference shows it whole; the M3
  projection compares the text up to the first NUL. Not a rule question:
  the header's text convention (NUL-terminated) decides it.

### Questions for Davy (behaviour)

- **Q3. A pre-release at the end of M3?** Decided by Davy 2026-12-09:
  yes. After the M3 gate, publish a Windows test build (the pre-release
  zip from main, shell wired to the M3 core): tasks, To-do, days, steps,
  fields and Settings; no "N free" day line, panel, undo or timer yet.
  The M4 build stays as planned.

## M4 decomposition

Architect's plan for M4 (day fit, undo, midnight: SPEC sections 5, 7
and 9), 2026-12-09, Opus. The work orders are `WO-4.02` to `WO-4.09` in
`tools/workorders/gen.py` (regenerate with `python3
tools/workorders/gen.py`); `WO-4.01` (`fit.c`, the texts of 5.2 and 5.4
and the order of 5.5) was built during M2 and is called, not rewritten.
Template: "M3 decomposition" above. M4 is what stands between M3 and
the first Windows build for Davy's work device ("Early Windows build
after M4"), so the waves are cut for speed: what can start before the M3
gate does, and the harness and shell work runs in threads of its own.

### Shape

| Layer | Module (work order) | What |
|---|---|---|
| API | `api_ui.c` (4.09); `test_entries.c`, `waypoint_test.h` (4.08) | `wp_open_panel`, `wp_move_to_next_day`, `wp_undo` become real; the test entry points of the Move and Undo replays and the simulator |
| Frame | `ui.c` (4.05: today and 7.4; 4.09: the panel closing) | What happens by itself at every entry point |
| Screen | `screen.c` (4.07) | Day line, panel and offers, the three undo lines |
| Rules | `actions.c` (4.05) | 7.1 in the one edit helper; 5.6 Move; 7.3 Undo |
| Model | `undoline.c` (4.06) | 7.5: which offer is shown where, and its text |
| Leaves | `offers.c` (4.02), `ownrun.c` (4.03), `undo.c` (4.04); `fit.c` (4.01, built) | 5.1 and 5.3 over the snapshot; 2.4 this install's run; the slots of 7.1, 7.2, 7.4 |

`wp_core` gains `undo` (the slots) and `today` (the local date of the
last refresh). Nothing below the line calls anything above it.

### Decisions

| # | Decision |
|---|---|
| D-M4-1 | **Offers are computed, not kept.** `offers.c` is pure over the snapshot's records: free of a day is one pass over the tasks, the offers of a day one more. The screen, the refresh (panel closing), the Move control and its rule each compute them when needed. O(tasks) per call, no square (PERF-2); M7 measures it on a large folder with the rest. |
| D-M4-2 | **This install's run is read in M4** (`ownrun.c`, 2.4), although no M4 action starts a timer: 5.3 excludes the own run's task, and the layer 3 corpus and the replays can hold run lines. M5 uses the same module for the timer and `wp_test_own_run` (ARCH-1). |
| D-M4-3 | **Slots** (`undo.c`): a sorted array in a `wp_buf`, each slot owning its `before` and `after` JSON in a `wp_buf` of its own (so replacing a slot frees the old bytes; an arena would grow all day). Memory only (7.4). Found by binary search, so a screen with many cards does not scan all slots per card. |
| D-M4-4 | **7.1 lives in the one edit helper** of `actions.c` (D-M3-4). `before` is read with `wp_effective_value` before `wp_edits_make` (which resets `store->arena` and may rebuild); slots are filled only for outcome WRITTEN and kept writes, before `wp_store_after_action`. Undo's own edit fills none. `wp_test_edit` (raw writes, `App.edit` of the reference) fills none, as the reference. 8.5 (M6) goes through the same helper and so fills the `len` slot without new code. |
| D-M4-5 | **Out of memory while filling a slot** after a written edit: the slot is emptied (that cannot fail), the edit stands, `WP_NO_MEMORY` is returned (D-M3-5). Undo is then not on offer for that change: the only way to miss U3, and only when memory ran out. |
| D-M4-6 | **Today and midnight (9.1, 7.4).** Every refresh (so every entry point, `wp_time_passed` and the test entry points included) reads the local date once into `core->today` and empties the slots when it changed (TIME-2: not only when the shell reports the change). Offers (5.3 "today or later") use `core->today`. The view's day never changes by itself. A panel whose day has no offers any more closes in the refresh (5.3), which is how "offers of a day now in the past go away". |
| D-M4-7 | `wp_test_user_action` gets `const char **result_json` (the new id of create_task and create_step), because the Move and Undo adapters and the simulator name the tasks they create. `waypoint_test.h` is not frozen (H-7). Names of M5 (timer) return `WP_INVALID_ARGUMENT` until M5. It runs the rule without the commit of 0.7 and without a control test, as the reference `App` methods the simulator calls. |
| D-M4-8 | `wp_screen_in` gains `undo` and `today` in WO-4.05 (declaration and `wp_screen_now` filling it), so the screen (4.07), the test entry points (4.08) and the controls (4.09) build side by side in wave 3 without sharing a file. |
| D-M4-9 | The panel open with no offers when a screen is built is a programmer error (`WP_ASSERT`), as an open task view of an invisible task is in M3: the refresh closes both before. |
| D-M4-10 | Titles inside undo lines and offers are copied up to their first U+0000, as every screen text (M3 "A title holding U+0000"); the M4 projection compares texts the same way. |

### Harness items, in the order they are needed

| Order | Item | Needed before | What M4 needs of it |
|---|---|---|---|
| 1 | Vector generators | Each wave | `offers`, `ownrun`, `undo`, `undoline` in `harness/vectors/gen.py`; `actions` and `screen` extended with Move, Undo and the slots (the test author's normal work, table below) |
| 2 | **H12b: M4 on the core adapter** | Wave 3 (WO-4.08) | `harness/compare/core_adapter.py`: `wp_test_day`, `wp_test_offers`, `wp_test_undo_offered`, `wp_test_user_action` with its result; a `Core` that has the methods `MoveAdapter` and `UndoAdapter` call (`free`, `offers`, `value`, `entry`, `apply_line`, `newest_lc`, `undo_offered`, the rule methods, `clone`, its fake clock). `test_move_3days_on_the_core`, `test_move_zero_on_the_core`, `test_undo_on_the_core` in `harness/tests/test_replay.py` and `core_pytests.txt`; the full `test_move` and `test_undo_2tasks` on the core nightly |
| 3 | **H15b: M4 simulator kinds** | Wave 3 | `harness/sim/run.py` kinds `m4`, `m4-rough`, `m4-shared`: the user ops of sections 3, 5.6 and 7.3 and local date changes, no timer and no "usually" ops; checks S1–S5, M1–M4, U1–U4 (already in `checks.py`). `harness/sim/core.py CoreInstall` gets the rule methods, `day_line`, `offers`, `undo_offered`, `todo_list`, `start_shown` through H12b. `test_sim_core.py` runs the M4 kinds over a seed budget |
| 4 | **H13c: the M4 scope for layer 3** | The gate (after wave 3) | `harness/compare/scope.py` widened: operations `move_to_next_day`, `undo`, `open_panel`, `close_panel` admitted; the reference keeps `offers` (still no `took_text`, `running_card`, `timer_control`, `timer_display`, `note`, `question`); the projection keeps `day.line`, `day.moved`, `todo.moved`, `deleted`, `panel`, `len_undo`, `len_undo_stamp`; local date changes in the corpus. Self-tests: the scope's corpus reaches every offer form, Move blue and outlined, each undo line, an Undo with a stale stamp, a date change with an open panel; the plants of `plants.py` on rules 5 and 7 are found within the budget. Then `test_m4_on_the_core` and its line in `core_pytests.txt` |

Items 2 to 4 need only the reference and `waypoint_test.h`, so a harness
thread builds and self-tests them now, while the core waves run; they
are switched on for the core as the waves land.

### Waves

| Wave | Work orders | Builders | Can start |
|---|---|---|---|
| 1 | 4.02 free and offers; 4.03 own run; 4.04 undo slots | Haiku, Haiku, Sonnet | **Now**, before the M3 gate: new files only. Base it on the M3 integration branch (4.02 needs `record.h`); merge after M3 |
| 2 | 4.05 slots in the core, Move, Undo; 4.06 undo lines | Sonnet, Haiku | 4.06 as soon as 4.04 is green (new files, needs `items.h`); 4.05 after the M3 gate (it changes M3's files) |
| 3 | 4.07 screen; 4.08 test entry points; 4.09 controls and the panel in the refresh | Sonnet ×3 | After wave 2; the three share no file |

Gate after wave 3: `test_m4_on_the_core` (layer 3 under the M4 scope);
the WaypointMove and WaypointUndo replays on the core (3days, zero and
undo in CI; the full graphs nightly); the M4 simulator kinds over many
seeds; every M1–M3 check still green; `rule_coverage.py --strict` for
5.1–5.6, 7.1–7.5, 9.1, M1–M4, U1–U4; the C checks on Linux (gcc, clang),
Wine, MSVC and the emulator; Mull on the M4 files; the Opus milestone
review. Then the M8a pre-release ("Early Windows build after M4").

### Parallel threads

| Thread | Work | Starts | Waits for |
|---|---|---|---|
| M4 core (Build thread, or its own thread while Build finishes M3) | Waves 1–3 | Wave 1 now | M3 gate for 4.05 |
| M4 harness | H12b, H15b, H13c and their self-tests against the reference | Now | Nothing; switches the core checks on as waves land |
| Windows shell (M8a) | Draw the day line (tap opens the panel), the panel with Move (blue or outlined, the amber lines), the three undo lines with their Undo, hide the timer and "usually" controls; against the stub core, whose `wp_screen` already has every member | Now | The M4 gate for the release, not for the work |

The test author writes each wave's checks from the reference before its
builders start, as in M2 and M3; with wave 1 able to start now, its
checks (offers, ownrun, undo vectors and ctests) come first.

### Checks the test author writes, per work order

| Work order | Check to write | Rules |
|---|---|---|
| 4.02 | `offers_test.c`, `offers.tsv`: `Install.free` and `Install.offers` on random task sets full of ties, done, deleted, untitled, start set, len 0, budgets 0 and 1440, today before/on/after, 9999-12-31, own run on an offered task and on a non-task string | 5.1, 5.3–5.5, M1b, M1c |
| 4.03 | `ownrun_test.c`, `ownrun.tsv`: null, missing, a task, a non-task string, `""`, `\u0000`, not allowed, another install's run, cache read failing | 2.4, 1.6 |
| 4.04 | `undo_test.c`, `undo.tsv`: `_act`'s slots, `undo_offered`, `undo` on random sequences with other-install lines (greater stamp; same stamp, greater value) and date changes; copy | 7.1, 7.2, 7.4, 9.1, U1, U4 |
| 4.05 | `actions_test.c` (slots after every action, Move, Undo; every outcome), `ui_test.c` (a date change empties the slots, the day stays) | 5.6, 7.1, 7.3, 7.4, 9.1, U2, U3 |
| 4.06 | `undoline_test.c`, `undoline.tsv`: `len_undo_line`, `moved_line` per day and To-do, `deleted_line`, with stamps | 7.5, 0.4 |
| 4.07 | `screen_test.c` with `screen.tsv` extended under the M4 projection: day lines, panel, undo lines in each view | 5.2–5.5, 7.5, 10.2 |
| 4.08 | `test_entries_test.c` (new entry points: invalid arguments, after exit, allocation failures); through H12b and H15b the replays and the simulator | 5.1–5.6, 7.1–7.4, M1–M4, U1–U4 |
| 4.09 | `ui_test.c`, `api_ui_test.c`: the panel closing (last offer moved, another install's edit, midnight), stale Undo stamps, lines not shown, invalid arguments; `test_m4_on_the_core` on the wave's integration branch | 0.1, 5.3, 5.6, 7.3, 7.5, 9.1 |

### Ambiguities named for builders and the test author

- **The moved line's day** is the day the task left (`before`), the text
  names where it went (`after`): 7.5, reference `moved_line`.
- **A place write within one day** (another part, a start time) empties
  the slot (7.1), so an earlier move off that day is no longer offered.
- **An Undo that 1.12 stops** (behind, refused) or that fails (step 5 or
  6) keeps its slot; one whose write step 1 drops empties it (section 3,
  first paragraph; 7.3).
- **The day line is tappable** whenever the day has offers, also while
  the panel is open (a tap then does nothing, 10.2).

### Questions for Davy (behaviour)

None. Sections 5, 7 and 9 and the reference answer every case the
work orders needed; the decisions above are about the code only.

## M5 decomposition

Architect's plan for M5 (timer: SPEC section 6, 10.3, 10.4, and the
"took N" of 10.5), 2026-12-12, Fable. Davy cannot start a timer on
Android until the core has it, so the milestone is cut for speed: the
architect builds it in one thread, in the order below, with no work
orders (the leaves `measured.c` WO-5.01 and `timertext.c` WO-5.02 exist;
`ownrun.c` reads the run since M4; `items.c` measures since the notes).
Template: "M4 decomposition" above.

### Shape

| Layer | Module | What |
|---|---|---|
| API | `api_ui.c`, `api_fields.c`; `test_entries.c` | `wp_start_timer`, `wp_stop_timer`, `wp_still_working`, `wp_stop_now`, `wp_save_minutes_spent` become real; the field of 6.5; `wp_test_after_read_pass`, `wp_test_own_run`, `wp_test_measured_minutes`, the timer names of `wp_test_user_action` |
| Frame | `ui.c` | The question of 6.5 in the refresh (its field goes when it does); the last step of a read pass (6.3) |
| Screen | `screen.c` | Timer control and display of a card, text 2 of the running card (10.4) and of a done card (10.5), the question and its field, its time in `next_change` |
| Rules | `actions.c` | 6.1 start, 6.2 end with a wanted `x`, the timer rule of 3.4 and 3.5 in the edit of tick and delete, 6.3, 6.5 "Still working", "Stop now", "Save" |
| Model | `timer.c` (new) | Pure: `e` of 6.2, `T` and the question of 6.5, the snooze and its stored form, the newer run of 6.3 rule 3 |
| Leaves | `measured.c`, `timertext.c`, `ownrun.c` (built); `items.c` gains E of 6.1 | |

`wp_core` gains `snooze` and `pass` (the arena of the last step).

### Decisions

| # | Decision |
|---|---|
| D-M5-1 | **Every timer edit goes through the one edit helper** of `actions.c` (D-M3-4): the segment write of 6.2 and the `run` write are writes of the same edit as the tick, delete or start they belong to, in the order of the reference (`timer.py _end_writes`: the task's write, the segment, `run`). User actions fill undo slots as any action (`_act`: a delete with the timer rule fills the `deleted` slot); the edit of 6.3 fills none (the reference's `edit`). |
| D-M5-2 | **E of 6.1** (the greatest `end` of this install's segments) is kept by the snapshot (`wp_items.own_last_end`, computed with the measured minutes at load), so a start costs no scan. `wp_seg_rec` gains `by`. |
| D-M5-3 | **6.3 is `store->last_step`**, set by `wp_open` before the store opens, so the startup pass and the pass that ends "Folder unavailable" mode evaluate it (1.8, 1.10). It runs with the pass's "now", in an arena of its own (`core->pass`: the action that caused the pass may still hold `core->act`), reloads the snapshot, and makes its edit with `in_last_step` set, so what the edit leaves due runs when the pass has ended (1.9, 1.12). A cache read error there is 1.9 for "an edit made in the last step": exit in the rebuilding pass, else a rebuild due. Out of memory there: the timer is not ended in this pass; the pass reports `WP_ERR_NO_MEMORY` (`store->last_step_no_memory`) and the next pass tests again. |
| D-M5-4 | **Rule 3 of 6.3** scans the cache's `run` entries (`wp_entries_each`) only when a timer runs and rules 1 and 2 did not hold: one scan per read pass while a timer runs. M7 measures it with the rest (PERF-2). |
| D-M5-5 | **The snooze** is kept in `wp_core` and in app-private storage (`WP_KEY_SNOOZE`, the reference's form `[start, minutes]`). It is read from storage once, by `wp_open` (so `wp_screen_now` calls no host; at first need if memory ran out then); "Still working" stores it and then keeps it in memory. A value that cannot be read or is not that form is no snooze. A `put` that fails keeps the memory copy: the question is snoozed until the app closes (no rule covers a storage that cannot be written; nothing is shown). `wp_test_clone` copies it. |
| D-M5-6 | **The question is computed, never kept**: this install's run, the task's `len`, the snooze and one clock reading; not in "Folder unavailable" mode (1.10). The refresh discards the field of 6.5 when it is not shown (0.7). "Save" is the commit of that field (reference `views.py _save`): not dirty or empty, nothing; a value above the elapsed minutes makes no edit and empties the field; an edit stopped at step 2 or 3 of 1.12 keeps it dirty. |
| D-M5-7 | **`waypoint.h` is unchanged.** `wp_card.timer`, `timer_display`, `wp_screen.question`, `minutes_spent`, `next_change` and the five controls were declared in M3 and are now filled. `waypoint_test.h` (not frozen) loses "until M5" in its comments only. |
| D-M5-8 | **A run on a string that is no visible task** (2.4) has no card and no control: only 6.3 rule 2 ends it, at the next read pass, or a start on another task. The question can show for it (the reference's `_question`), with `len` 0. |
| D-M5-9 | **Layer 3 under an M5 scope** (H13d): M4 plus the presses `start_timer`, `stop_timer`, `still_working`, `stop_now`, `save_minutes_spent`, the field `minutes_spent`, their steps, and the projection keeps `question`, `timer`, `timer_display`; the reference keeps everything but the opened note (8.5, 8.6) and the suggestions, whose comparison is M6's. |
| D-M5-10 | **Vectors.** The M4 references of `gen.py` (`_M4Off`) get the timer on and the M4 projection gains `timer`, `timer_display` and `question` (`screen_json.h` writes them), so `screen.tsv`, `api_ui4.tsv`, `ui4.tsv` and `entries4.tsv` check the timer wherever their states hold a run; `api_ui4` gains timer scripts (start, switch, stop, tick and delete with the rule, the question and its three controls, 6.3 by delivered lines). `actions.tsv` gains 420 timer rows (`_t_rows`: clock steps, other installs' lines and passes before the action, every fault, allocation sweeps), which check `timer.c` through the rules; a `timer.tsv` of its own was not needed. A sequence event that gives no random bytes forces the clock's 8 bytes on both sides, since a read pass can now draw a segment id. |
| D-M5-11 | **Layer 2 on the core**: `TimerDriver` over `CoreReplayInstall` (H12c: `log`, `after_read_pass`, `own_run`, `question_shown`, `measured_minutes`, `save_minutes`), every config of `test_timer_driver.py CONFIGS` in CI (`test_timer_driver_on_the_core`), `SLOW` nightly. The full simulator kinds on the core (timer and "usually" ops) stay with M6/M7. |
| D-M5-12 | **`test_m5_on_the_core` takes the place of `test_m3_on_the_core` and `test_m4_on_the_core`** in `core_pytests.txt` (CHECK-CHANGE). The references of the M3 and M4 scopes have no timer (D-M3-10: no rule in a tick, no 6.3), and the core has one from M5 on: a run that another device's line gives this install is now ended by the core and left alone by those references, so the two differ at once. The M5 scope compares everything those scopes did and the timer; the M3 and M4 scopes stay with their tests on the reference. |

### Order of work (each step a commit)

1. This section.
2. `timer.c`; `items.c` E.
3. `actions.c` rules, `ui.c` last step and question, `api_ui.c` controls, `screen.c`, `test_entries.c`; vectors of D-M5-10.
4. H12c and the timer driver on the core.
5. H13d: the M5 scope, its self-tests, hints (`measure.py`), `KNOWN_MISSES` judged by `WAYPOINT_SLOW=1 test_compare.py`; `test_m5_on_the_core`.
6. The gate: both compilers, sanitizers, `core_pytests.txt`, the shells' builds.

### Status (2026-12-12)

Steps 1 to 6 are done on the branch. Under the M5 scope 549 of 583
plants are found within the budget; the 34 that stay
(`scope.M5_KNOWN_MISSES`) are 31 of the note (M6), `TextsAsObjects`, and
two the corpus reaches after sequence 1000. Every miss of M4 for the
timer, its rule, the question and "took" is now found. The timer
driver's twelve CI configs give the reference's state and step counts on
the core. The harness's cache files now go with their storage object
(`core_adapter.cache_file`): a driver run kept one per state until its
end.

### Ambiguities named

- **`stop_timer` names the task** of the running card (0.1); an empty id
  is a Stop pressed while none was shown (the header says so): only the
  commit of 0.7.
- **Start on the running card's task** does nothing (6.1); the control
  test already fails, since that card shows Stop.
- **A done task with this install's run still on it** (the tick came
  from another device and no pass has run, or the edit of 6.3 was
  stopped): no running card, no control (10.3); the card follows 10.5.
- **"Take it back" (3.11)** deletes with the timer rule per task
  (reference `suggest.py`): the end writes follow the delete of the
  task the run is on.

### Questions for Davy (behaviour)

None that block. One to confirm: when app-private storage cannot be
written, "Still working" snoozes the question only until the app closes
(D-M5-5).

## M3 review follow-ups for M4

Opus milestone review, 2026-12-09 (must-fix items done before the freeze).

- actions.c guesses that an edit was written from `due == WP_DUE_CATCH_UP`
  after an error; D-M4-4 fills undo slots only for WRITTEN, so
  `wp_edits_make` should report "line appended" itself (set the outcome
  before step 6). Add the missing check of D-M3-5: out of memory at step 6
  leaves the field clean and the result edited.
- One decimal writer (ARCH-1): labels.c `put_decimal`, fmt.c and logname.c
  each have one; `wp_labels_steps` belongs in fmt.c.
- items.c reloads the whole snapshot after every commit; measure at M7
  (PERF-2) and allow patching in place.
- Shells copy `wp_screen` themselves to draw on another thread (Windows:
  snapshot.c); no core copy function is added.

## Design views (after M4)

Davy, 2026-12-09: the apps follow the design. On Windows the design shows
the To-do list beside the day, and three days (the "3 days" and "Agenda"
boards of `design/`), not only one day with the To-do list in a tab of
its own. The Windows shell thread proposed the API; the architect
refined it against the design and SPEC. SPEC changes: 0.1 (a day total
only of the same day), 0.7 (a create input per part of each place for a
day), 3.2 (a day shown), 5.3 (the panel of a day D), 10.1 (a start shows
one day), 10.2 (one or three days, the To-do list beside them, the
control for the number of days, the panel of a day). This changes the
frozen `waypoint.h`; the shells are told (below).

| # | Decision |
|---|---|
| D-V-1 | **Days shown.** `wp_set_day_count(core, n)`, `n` 1 or 3 (else `WP_INVALID_ARGUMENT`), is a control of the Day view (0.1: in another view it does nothing but the commit of 0.7). The core keeps the number in memory only (`wp_ui.day_count`), as it keeps the day; every start shows 1 (10.1). The shell stores the user's choice and calls `wp_set_day_count` right after `wp_open`; it is a user action like a view change. A change closes the task view, the panel and a note, as going to another day does; the number already set does nothing. "3 days" and "Agenda" differ only in the shell's layout. |
| D-V-2 | **The screen.** `wp_screen.day`, `weekday`, `date`, `day_line` and `parts` moved into `wp_shown_day days[WP_DAYS_MAX]` (`WP_DAYS_MAX` 3) with `size_t day_count`; each day also has its own `move_undo` (7.5: "the top of the day"). `days[0]` is the Day view's day; the others follow it up to 9999-12-31, so `day_count` is less than the number set only at the end of the calendar. Previous and next move the first day by one, Today makes today the first day. `wp_screen.move_undo` is now the To-do list's only (7.5), and `groups`, `group_count`, `create_todo` and `move_undo` are set in the Day view too: the To-do list is always beside the days (the phone shows it in its own view; `WP_VIEW_TODO` stays). Reference `screen()`: `day` is still the first day, the new `next_days` holds the others, `todo` is set in the Day view too. |
| D-V-3 | **The panel of a day.** `wp_open_panel(core, wp_day day)` names the day whose total was tapped (0.1: the same control only on the same day; an invalid day is `WP_INVALID_ARGUMENT`); it acts only while `day` is a day shown with an offer. The day total of another day opens that day's panel and closes the open one. `wp_screen.panel_day` names the open panel's day; Move moves to the day after it. The refresh closes the panel when its day has no offer or is no longer shown. |
| D-V-4 | **Create inputs.** `WP_FIELD_CREATE_TASK` keeps the layout of `wp_field`: `index` is `day * WP_PART_COUNT + part` (0..11), `day` the place of the day among the days shown. Day 0 keeps the indexes 0..3 it had, so a one-day shell needs no change there. Each of the twelve inputs belongs to its place (0.7) and keeps its content while it is not shown; Enter acts only while its place shows a day (with one day shown, 4..11 are not shown). A separate member was not added: it would change the size of a struct every shell passes by value, for no gain. |

What a shell changes: `s->parts[p]` becomes `s->days[i].parts[p]` (and
likewise `day`, `weekday`, `date`, `day_line`) for `i < s->day_count`;
the day's moved line is `s->days[i].move_undo`; `s->move_undo` is the
To-do list's in both views; draw the To-do list from `groups` in the Day
view too; `wp_open_panel(core)` becomes `wp_open_panel(core, s->days[i].day)`;
a create input of day `i` is `index = i * WP_PART_COUNT + p`; call
`wp_set_day_count` after `wp_open` with the stored choice and on the
Day/3 days/Agenda switch (Agenda passes 3). The stub core of
`shell/windows/stub` follows the same members.

## Agenda shows two weeks

Davy, 2026-12-10: Agenda shows more than three days (Tiimo's desktop
planner as the example); he chose two weeks, scrolling.  SPEC 10.2 and 0.7:
the number of days shown is 1, 3 or 14.  `WP_DAYS_MAX` is 14, so the
create inputs of D-V-4 are indexes 0..55 and `wp_screen.days` holds 14;
`wp_set_day_count` takes 1, 3 or 14 (else `WP_INVALID_ARGUMENT`).  The
shells: Day passes 1, 3 days passes 3, Agenda passes 14 (shell/windows
`wpw_days_view_count`); the Windows Agenda draws a row per day and the main
column scrolls.  The phone still shows one day.  The compare corpus
(harness/compare/steps.py) keeps its 1/3 toggle so its sequences stay the
same; the reference tests (`test_two_weeks`) and vectors cover 14.

## Hand order (after M4)

Davy, 2026-12-09: tasks can be put in order by hand, by drag and drop,
inside a part of a day and inside a group of the To-do list.  SPEC
changes: 0.1 (a drop that had to wait), 2.1 (the field `pos`), 3.6 (a
drop at a position, the hand list), 4.1 and 4.2 (the order with `pos`),
5.6 (`pos = 0`), 7.3 (Undo of `place` leaves `pos`), U3 (no Undo for the
hand order).  This changes the frozen `waypoint.h` (two functions added,
nothing else); the shells are told (below).

| # | Decision |
|---|---|
| D-O-1 | **A task field `pos`, as a step has.** Integer 0 ≤ pos < 2^53, default 0 = no hand position.  It is a field of its own, not a member of `place`: a reorder rewrites the `pos` of several tasks in one edit, and a `place` write for each of them would empty their Undo slots (7.1: a `place` write on the same day empties the slot), so moving one card would take the "Moved ... · Undo" of another away; and an optional member would make the 4-member `place` of every existing line a second form of the same value.  Old lines have no `pos`, so existing data sorts exactly as before. |
| D-O-2 | **The order (4.1, 4.2).** Inside a To-do group, and among the tasks without a start time of a part: first those with `pos` > 0 by `pos`, then by the old key (`created`, `place.at`), then id; then those with `pos` 0 by the old key, then id.  So a task that arrives later (3.2, 3.6 with no position, 5.6) comes after the ones put in order by hand, and ties of two devices that reordered at once are broken as before.  Tasks with a start time stay sorted by `start`; `pos` does not count for them. |
| D-O-3 | **A drop (3.6).** The **hand list** is the visible tasks of the task's group (same `prio`) on the To-do list, or the tasks without start of that part.  A drop before card B (or at the end) puts the task right after the hand-list tasks the target shows before B; one edit writes `place` (unless the task is already there) and then `pos` = 1, 2, 3, ... to the whole new hand list, as 3.8 does for steps (1.12 step 1 drops the unchanged ones).  A drop that leaves place and order as they were does nothing.  Before a card of another group or of a task with a start, the task goes to the nearest end of its own hand list: a drop never changes `prio` or `start`.  A task whose new place has a start time is put as with no position. |
| D-O-4 | **No position: the task view's controls and Move.** `wp_put_on_todo`, `wp_put_on_day` (3.6) and 5.6 write `place` and then `pos = 0` when the place changes, so a task that changes place lands after the hand-ordered tasks, as a newcomer.  For a task with `pos` 0 the second write is dropped by 1.12 step 1: lines are byte for byte what they were (every existing vector holds).  Already there: nothing, so the task view's "To-do" control no longer resets anything on a task already on the To-do list.  3.3 (priority) and 3.7 (start) leave `pos`: a task taken off a start time comes back to its hand position. |
| D-O-5 | **Undo (U3 kept).** `pos` has no Undo slot; a reorder inside a day gives no Undo and leaves every slot as it was (no `place` is written).  A drop onto another day or to/from the To-do list fills the `place` slot as before; its Undo writes `place` only and leaves `pos` (7.3), so the task goes back to its day at the hand position it was given, or after the hand-ordered tasks there when it had none. |
| D-O-6 | **API.** `wp_drop_on_todo(core, task, const wp_id *before)` and `wp_drop_on_day(core, task, day, part, const wp_id *before)`; `before` NULL is the end.  The shell passes the card under the pointer and the target, nothing else: the core works the position out from the order of 4.1/4.2.  0.1: the drop acts only while `before` is a visible task on that target (like `wp_move_step`); the dragged card must be shown as for `wp_put_on_day`.  A `before` that is not a task id is `WP_INVALID_ARGUMENT`. |
| D-O-7 | **Checks.** Reference: `Install._put`, `drop_on_*`, `target_list`, `Lists._hand_key`; `harness/tests/test_hand_order.py` with its plants.  Core: `values.c` (`pos`), `record`, `lists.c`, `newvalue.c` `wp_newvalue_hand_order`, `actions.c` `wp_actions_put`, `api_ui.c`.  Vectors (new phases, TEST-11): `lists` rows with `pos`, `newvalue` `hand_order` from the reference's `drop_on_day`, `actions` drops and puts on states with `pos`.  Layer 3: the step `drop` (steps.py; weight 5) under both scopes, with a start time set or cleared or a priority after it; a drop that had to wait (`waited`); hand positions written elsewhere, tied in one list (`remote`).  The corpus changed, so the hints of every scope were measured again.  Not found within the budget, and listed with the reason: under M3 `ReorderHasUndo` and `UndoOfPlaceAlsoResetsPos` (the moved lines are M4), `PosThenId` and `NothingClosesBetweenTheCommitAndTheAction` (rare); under M4 `PosOrdersTasksWithAStart` and `compare.TheRunningTaskIsOffered` (rare); in the whole comparison `test_steps.PosNotCapped`, `PosCappedTooLow`, `test_fields.SaveWithoutTheCommitBefore` and `test_views.FolderErrorGoneWhenNothingIsInput`, found before at sequences 105 to 455 and now after 1000 (CHECK-CHANGE). |

What a shell changes: on a drop, call `wp_drop_on_day(core, task, day,
part, &before)` or `wp_drop_on_todo(core, task, &before)` with the card
the pointer was over in that target (NULL below the last card), instead of
`wp_put_on_day` / `wp_put_on_todo`; keep those two for the task view's
controls.  The order of `cards` in the screen is already the new order;
nothing else in `wp_screen` changed.  The stub core of
`shell/windows/stub` gains the two functions (with a simpler hand order of
its own).

Questions for Davy: (1) should a drop onto another group of the To-do
list change the task's priority (now it never does: the task goes to the
nearest end of its own group)? (2) should the Undo of a move also take
back the hand position it was given (now `pos` stays)?

## Steps on cards

Davy, 2026-12-10: a card shows its task's steps, folded or unfolded from
the card, and a step can be ticked and un-ticked from the card.  SPEC
changes: 0.1 (a fold control that has become an unfold control; a step's
tick control on a card), 3.8 (tick / un-tick from an unfolded card, the
same action), 10.1 (every start shows every card folded), 10.7 (steps on
a card, the fold controls; the task view has neither).  This changes the
frozen `waypoint.h` (one enum, one struct, three members at the end of
`wp_card`, two functions; nothing else); the shells are told (below).

The design (`design/canvas/Main.dc.html`, `Desktop.dc.html`; images
`Main.png`, `Desktop.png`) shows a card with steps in one way only: a
progress bar and "2 / 3 steps" under the card's texts, no list of steps.
That is the folded card, so a card is folded by default; the rule book's
step text "k/n" (10.7, text 4) stays what the folded card says (the
design's README: the rule book decides every text; the bar is drawn from
k and n).  No board shows an unfolded card: its layout is the shell's,
inside the design's card.

| # | Decision |
|---|---|
| D-S-1 | **Folding is view state.** Kept per task in memory only, like the open task view and the number of days (D-V-1): not written to the log, not synced, not stored by the shell.  Every start shows every card folded (10.1).  The state belongs to the task, not to the place of its card: the card stays unfolded when it is shown in the other view, on another day or in the To-do list beside the days, and when its last visible step goes and a new one comes.  Nothing but the two controls changes it (no navigation, no edit, no read pass); the core keeps the unfolded tasks in a growing list (`core/src/folds.c`) that only the controls change. |
| D-S-2 | **What a card shows.** A card of a task with no visible step: no fold control, no steps (as before).  With at least one: `fold` says folded or unfolded; folded shows the step text "k/n" as before; unfolded shows that text too and, below, the visible steps of 4.3, each with its title (the stored title: a dirty step-title field of the task view does not change the card) and a tick control.  The card of the open task view (`wp_screen.task`) has neither: the task view lists the steps with all of 3.8.  No step control of the card other than tick / un-tick (no rename, delete, move, create). |
| D-S-3 | **A tick from the card is the tick of 3.8.** `wp_tick_step` and `wp_untick_step` are pressed from the card as from the task view and write exactly the same edit (`done = true / false`), so lines, Undo (none) and 0.1 are as before; 0.1 now finds the step's tick control on an unfolded card of the view too.  No new function and no new event. |
| D-S-4 | **API.** `wp_fold_steps(core, task)` and `wp_unfold_steps(core, task)`, `enum wp_fold { WP_FOLD_NONE, WP_FOLD_FOLDED, WP_FOLD_UNFOLDED }`, `struct wp_card_step { wp_id step; const char *title; bool ticked; }`, and at the end of `wp_card` the members `fold`, `steps`, `step_count` (`steps` NULL and `step_count` 0 unless unfolded).  Two functions, as `wp_tick`/`wp_untick`: 0.1 asks that a fold control that has become an unfold control does not act.  They act only while the task's card is in the view (the days shown, the To-do list) with that control; they make no edit, so they work in "Folder unavailable" mode, and like every control they commit a dirty field first (0.7) and close nothing.  A `task` that is not a task id is `WP_INVALID_ARGUMENT` (comment (D) unchanged: "not an id of the kind asked for"). |
| D-S-5 | **Checks.** Reference: `Ui.unfolded`, `Views.fold`, `Views.step_shown`, `Views._control` (`fold_steps`, `unfold_steps`, the step's tick control on a card), `Screen.shown_card` (`fold`, `steps`); `harness/tests/test_card_steps.py` with its plants.  Core: `folds.c` (`folds_test.c`), `screen.c` (`card_make`), `api_ui.c` (`ui_fold`, `ui_tickable_step`).  Vectors (new phases, TEST-11): `screen` rows with unfolded cards (a sixth field of UI), and in `api_ui4` a scripted sequence of the two controls and of a step's tick on a card, also where they are not shown, with a dirty field and in "Folder unavailable" mode.  Layer 3: the steps `fold` (weight 3; for n 7 the control a card does not show) and `card_step` (weight 3; unfolds first; for m 3 the press waits while Settings opens), under the whole comparison and both scopes.  The corpus changed, so the hints of every scope were measured again (every plant from sequence 0).  Every plant of test_card_steps.py is found.  The new corpus finds five plants the old one missed in the whole comparison, which come off `plants.KNOWN_MISSES`: `test_fields.SaveWithoutTheCommitBefore`, `test_steps.PosNotCapped`, `test_steps.PosCappedTooLow`, `test_views.ANoteOfAnyTaskInTheTaskView`, `test_views.FolderErrorGoneWhenNothingIsInput`.  Under the scopes they count again: the first two plants of the question and the note go back on the M3 list (and so M4's) with the reasons they had before the hand order (`_QUESTION`, `_NOTE`); `FolderErrorGoneWhenNothingIsInput` is found under M4 but not within 1000 sequences of the M3 corpus.  Not found within the budget now, and listed with the reason (CHECK-CHANGE): under M3 `FolderErrorGoneWhenNothingIsInput`, `test_card_steps.FoldIsAToggle`, `test_card_steps.FoldForgottenWithoutSteps` and `test_hand_order.PosOrdersTasksWithAStart`; under M4 `test_fields.NothingClosesBetweenTheCommitAndTheAction`, `test_hand_order.PosThenId`, `test_hand_order.WaitedDropBeforeAMissingTaskGoesToTheEnd` and `test_views.MoveBeforeAStepThatIsGone` (each found by the whole comparison and its own test file).  `compare.TheRunningTaskIsOffered` is found under M4 again (sequence 27) and comes off its list. |
| D-S-6 | **Folding a card is not folding a group.** Main's To-do list (#52, SPEC 4.1) lets an interface show the "Done" group folded, its heading only; the Windows shell folds any To-do group by its heading (kept in HKCU `TodoFolded`), Android the Done group.  That is the shell's presentation of a whole group: not in the core, not in `wp_screen`, no `wp_` name, no control of 0.1.  The folding of 10.7 is of one card's steps, core view state (D-S-1) with `wp_fold`, `wp_fold_steps` and `wp_unfold_steps`.  Both keep their words: in the rule book and the API, "fold", "folded", "unfolded" and "fold control" with no other noun mean a card's steps (10.7); the group's is always said with the group ("the Done group folded", "fold a group").  The two are independent: a card in a group the shell shows folded is still in the view for the core (4.1 lists it, 0.1 finds its controls), and keeps its own fold state; the shell simply draws none of its controls, so none is pressed.  Folding or opening a group changes no card's fold state, and a card's fold control does not fold its group.  No change to SPEC 4.1 or 10.7 was needed. |

What a shell changes: nothing is required.  To show the feature: when
`k->fold != WP_FOLD_NONE` draw a fold control that calls
`wp_unfold_steps(core, k->task)` (folded) or `wp_fold_steps(core,
k->task)` (unfolded); when unfolded draw `k->steps[0..k->step_count)`,
each with its title and a tick control that calls `wp_tick_step` or
`wp_untick_step` with `steps[i].step` as `ticked` says.  A shell that
copies the screen copies `steps` and each `title` as it copies `texts`
(the Windows `snapshot.c` does).  The stub core of `shell/windows/stub`
gains the two functions (they do nothing there).

Questions for Davy: (1) should the folding be kept across starts (stored
by the shell, as the number of days is)? (2) should a card unfold by
itself when its task gets its first step, or when a step is ticked from
the task view? (3) should an unfolded card also offer rename or delete of
a step, or only the tick (now only the tick)?

## Step icons

Davy, 2026-12-10: every step has an icon, shown beside its title in the
task view's list of steps and in the steps of an unfolded card, as the
task's icon is shown beside the task's title (his screenshot of the
reference app, a task "Morning routine" with five steps, each with its
own icon).  SPEC changes: 2.2 (the field `icon` of a step), 3.8 (edit a
step's icon), 10.6 (the icon names are those of a task and of a step),
10.7 (an unfolded card and the task view show each step's icon).  This
changes the frozen `waypoint.h` (one function, one member at the end of
`wp_card_step` and of `wp_step`; nothing else); the shells are told
(below).

| # | Decision |
|---|---|
| D-I-1 | **A step field `icon`, exactly as a task's.**  Allowed: one of the twelve names of 10.6; default `"task"`.  So a step line that writes no icon (every existing line), or writes a value that is not a name of 10.6, shows `task` (1.6), as for a task; a step has no "no icon".  It is written as any field is (1.12): a line with the write `[step, "icon", name]`, merged per field (S1-S4), with no Undo (steps have none, 3.8, U3).  Davy's screenshot draws emoji; the task's icon in it is drawn the same way, so a name of 10.6 drawn from the design tokens (`STACK.md`) is what both are, and no free text or emoji is stored. |
| D-I-2 | **Set and clear: the edit of 3.8, as 3.3 is for a task.**  "Edit title or icon: write that field"; the step's icon control offers only the icons of 10.6.  Setting it back to `task` is how it is "cleared", as for a task (there is no other way to clear a task's icon either).  3.8 Create writes no `icon`: a new step shows `task` until the user picks one (the lines of a create are byte for byte what they were). |
| D-I-3 | **Where it is shown and set.**  Shown: in the task view, beside each step's title field, as its icon control (as the task's icon in the task view); on an unfolded card, beside each step's title.  Set: only from the task view (10.7: the card keeps only the tick of a step, D-S-2).  0.1 needs no new words: the icon control of a step is shown while that step is a step of the open task view, as its delete control is. |
| D-I-4 | **API.**  `wp_status wp_set_step_icon(wp_core *core, wp_id step, const char *icon)`, beside the other step actions of 3.8; at the end of `wp_card_step` and of `wp_step` the member `const char *icon` (a name of 10.6, never NULL).  As `wp_set_icon`: an icon that is not a name of 10.6, or a `step` that is not a step id, is `WP_INVALID_ARGUMENT` (comment (D) unchanged: "an icon that is not a name of 10.6", "`s` and 16 for a step"); it acts only while the step is a step of the open task view, and is disabled in "Folder unavailable" mode (an edit). |
| D-I-5 | **Checks.** See "Checks of the step icons" below. |

What a shell changes: nothing is required (`icon` is a new member at the
end of two structs; a shell that does not read it draws what it drew).
To show the feature: draw `steps[i].icon` of the task view and of an
unfolded card with the icon drawing the task's card uses for its own
`icon`; in the task view make it a control offering the twelve icons
that calls `wp_set_step_icon(core, steps[i].step, name)`.  A shell that
copies the screen copies the two `icon` pointers (they are static names
in the core, but the stub core's are not).  The stub core of
`shell/windows/stub` gains the function.

Questions for Davy: (1) the twelve icons of 10.6 have nothing for "wake
up", "brush teeth" or "drink water" in the screenshot: should the list
grow (for tasks and steps alike), or should a step take any emoji? (2)
should a new step start with its task's icon instead of `task`? (3)
should the icon also be settable from an unfolded card?

### Checks of the step icons

Reference: the field `icon` of a step (`items.FIELDS`, default `task`),
`set_step_icon` and its control in `Views._control` (a step of the open
task view, not in "Folder unavailable" mode), `Screen.shown_card` and the
task view (`icon` of each step); `harness/tests/test_step_icons.py` with
seven plants.  Core: `record.c` (the step's `icon`), `values.c`,
`actions.c` (`wp_actions_set_step_icon`, the icon write shared with
3.3), `api_ui.c` (`wp_set_step_icon`), `screen.c` (`icon` of
`wp_card_step` and `wp_step`).  Vectors (new phases, last in their
generators, TEST-11): `actions` set_step_icon on states with step icons
and with the faults of 1.12; `screen4` rows with step icons on unfolded
cards and in the task view; an `api_ui4` script of the icon control, also
where it is not shown and in "Folder unavailable" mode.  Layer 3: the
step `step_icon` (weight 3; for a quarter of the presses the step's title
is dirty first, so the commit of 0.7 comes before the icon is written; for
the last `icon` the press waits while the task view closes and the card
unfolds, where a step has no icon control), and two `odd` rows (a step's
icon written elsewhere, allowed and not allowed), under the whole
comparison and both scopes.  `core_adapter` maps the two `icon` members
and the press.  The corpus changed, so the hints of every scope were
measured again (every plant from sequence 0, budget 1000).  Every plant of
test_step_icons.py is found by the whole comparison and both scopes.  Off
the known misses, now found: under M3
`test_views.FolderErrorGoneWhenNothingIsInput` and
`test_card_steps.FoldIsAToggle`; under M4
`test_fields.NothingClosesBetweenTheCommitAndTheAction`,
`test_hand_order.PosThenId`,
`test_hand_order.WaitedDropBeforeAMissingTaskGoesToTheEnd` and
`test_views.MoveBeforeAStepThatIsGone`.  On them, with the reason
(CHECK-CHANGE): in the whole comparison
`test_fields.SaveWithoutTheCommitBefore`,
`test_hand_order.PosOrdersTasksWithAStart` and
`test_views.ANoteOfAnyTaskInTheTaskView` (each found by its own test
file; so they leave the M3 list, which holds only plants the whole
comparison finds); under M4 `test_views.MoveFromTheFirstDay` and
`test_views.DeleteOnTheCard` (found by the whole comparison and
test_views.py).

After merging main (undo offers of 10 seconds, the Done group of 4.1,
Agenda 14 days) the hints of every scope were measured again (every plant
from sequence 0, budget 1000).  The whole comparison misses the same three
as above and finds `test_views.FolderErrorGoneWhenNothingIsInput`
(sequence 915) and `test_hand_order.PosThenId` (sequence 308), which main
had listed, so both stay off `plants.KNOWN_MISSES`.  `PosThenId` counts
under the scopes again: the M4 scope finds it (sequence 525), the M3 corpus
does not within 1000 sequences, so it is back on the M3 list.  The M4 list
is unchanged.

## Month view and add sheet

Davy, 2026-12-12 (thread "Match Tiimo's add flow and month view"): the
reference app's add flow on Today and its full month overview are better
than ours.  Tiimo is the example (its iOS "Add task" sheet on Mobbin: title
card with icon, time of day, date picked from a month calendar, duration,
sub-tasks, then a check mark), not copied: no branding.  SPEC changes:
0.1 (a day of the Month view, a draft step's delete control), 0.7 (the
three inputs of the add sheet), 3.12 (new: add a task with the add sheet),
10.2 (the Month view among the views; the "Add task" controls and what
closes the sheet), 10.9 (new: the Month view).  This changes the frozen
`waypoint.h` (one view, three field kinds, fourteen functions, four
structs, one macro, five members at the end of `wp_screen`; comment (D)
names a draft step key below 1).

| # | Decision |
|---|---|
| D-MA-1 | **The add sheet is a draft, written by one edit on Save.**  Nothing is written while it is open (icon, priority, place, start, steps are held in the core, `wp_addsheet`, not in the log); Save writes created, title, icon, prio, len, place and each step (task, title, pos 1..n) as one edit of 1.12, ids drawn task first.  No Undo (a create has none, 3.2).  Cancel, going elsewhere, a change of day count or month, and opening a task view, panel or note discard it.  Up to 100 draft steps; a draft step has a key (1, 2, ...), never reused while the sheet is open, which `wp_add_delete_step` names. |
| D-MA-2 | **Save in "Folder unavailable" mode is disabled; the rest of the sheet is not.**  Choosing an icon or a day changes no data, so those controls stay enabled; Save is an edit.  `can_save` tells the shell whether Save would write (enabled and the cleaned title not empty). |
| D-MA-3 | **The Month view is a view (WP_VIEW_MONTH) with the To-do list beside it**, as the Day view has.  It shows whole Monday-first weeks (28 to 42 places, `WP_MONTH_HEADINGS`); places before 1970-01-01 or after 9999-12-31 are empty.  Chips: every visible task on the day, in part order then 4.2's.  "+N more" is the shell's (it knows its space).  The month is kept only while the view is shown; going there shows the month of the Day view's first day. |
| D-MA-4 | **API.**  `wp_show_previous_month`, `wp_show_next_month`, `wp_show_this_month`, `wp_show_day(day)` (a day of the grid: Day view with that day first, day count kept); `wp_open_add(day or NULL, part)`, `wp_add_set_icon`, `wp_add_set_priority`, `wp_add_put_on_todo`, `wp_add_put_on_day(day, part)`, `wp_add_set_start`, `wp_add_clear_start`, `wp_add_delete_step(key)`, `wp_add_save`, `wp_add_cancel`; fields `WP_FIELD_ADD_TITLE` (Enter = Save), `WP_FIELD_ADD_LENGTH` (number, Enter does nothing), `WP_FIELD_ADD_STEP` (Enter adds a draft step).  Chips use the card controls: `wp_open_task`, `wp_put_on_day` (3.6 without a position), `wp_put_on_todo`. |
| D-MA-5 | **The compare corpus is unchanged.**  The new controls are not steps of layer 3 (`steps.OUTSIDE_THE_CORPUS`): a new step changes every random sequence, and with it the corpus and the hints (about an hour to measure again), as "Agenda shows two weeks" kept its toggle out.  They are checked on the core by the vectors of `api_ui_ma` (220 sequences: every control, the inputs, Save with steps and with faults, both ends of the calendar), replayed by `api_ui_test.c` with `screen_json_ma`; their plants are in `MONTH_PLANTED` and `ADD_PLANTED` (test_month.py, test_add_sheet.py), caught by those tests.  `core_adapter` maps the new presses, fields and screen members, so a later step can add them to the corpus. |

What a shell changes: nothing is required to keep working (new members at
the end of `wp_screen`; a shell's switch over `wp_field_kind` gains three
cases, as the stub core's did).  To show the features: a "Month" entry in
the view switch drawing `month_days` (number, today, in_month, chips with
"+N more") under `month_title` with previous, next and "Today"; a tap on a
place calls `wp_show_day`, on a chip `wp_open_task`, dragging a chip or a
To-do card onto a place `wp_put_on_day(task, day, part or 3)`.  An "Add
task" control on Today (first day, Anytime), in the Month view (today), on
each part ("+": that day and part) and on a Month place calls
`wp_open_add`; while `screen.add` is set draw the sheet: title input with
the icon control, a date control (a month calendar), time of day or a
start, the length input with quick picks, the priority, the draft steps
with their delete and the step input, × (`wp_add_cancel`) and ✓
(`wp_add_save`, enabled when `can_save`).  The To-do group inputs stay as
they are (quick add).  The stub core of `shell/windows/stub` gains the
functions when a shell draws them.

## Glance, next task, usual length (edge batch)

Davy: "We need it to be easy to start and finish tasks in waypoint."  SPEC
changes (commit 8e86e8f): 10.8 (the glance, in every view, for widgets and
notifications), 10.10 (the next task and its line "Next: <title>" with a
Start control), 3.2 and 3.11 (a new task takes the usual length of its
title's key), 8.4 and 8.5 (a task with no length gets the usually note,
and its Keep reads "Keep no length"), 0.1 (the controls of the glance and
of the next line).  Merged after PR 75, which took 10.9 for the Month
view: the next task is 10.10 (it was 10.9 in commit 8e86e8f), the glance
stays 10.8.  This changes the frozen `waypoint.h` only by new
members at the end of `wp_shown_day` and `wp_screen` and two new structs;
the shells are told (below).

| # | Decision |
|---|---|
| D-E-1 | **The glance is in every screen.** `glance[0]` is today, `glance[1]` the day after (`glance_count` 1 on 9999-12-31), whatever the view, the days shown or the open task view; reading it changes nothing and it is rebuilt at every `wp_screen`.  Each day has the weekday and date texts and the day line of 10.2 and 5.2, and the cards of its visible tasks, done ones too, in the order of the Day view (parts 0 to 3, 4.2), each with its `part`, `start` (-1 for none) and `len`. |
| D-E-2 | **A glance card is the card of 10.7 with two differences:** `fold` is `WP_FOLD_NONE` and `steps` are all the task's visible steps (4.3), folded or not.  Everything else (texts with the note, `timer`, `length_undo`) is what the card shows in a view, so a shell can draw it with its card code; the Undo of `length_undo` and the note's tap are not controls of the glance (10.8 names tick, a step's tick, Start/Stop and open). |
| D-E-3 | **The day line of the glance is never tappable**: the panel of 5.3 is of the Day view, and opening it from a widget would need a view the widget does not have. |
| D-E-4 | **Glance controls go through the functions a view uses** (`wp_tick`, `wp_untick`, `wp_tick_step`, `wp_untick_step`, `wp_start_timer`, `wp_stop_timer`, `wp_open_task`).  0.1 finds the control on the glance as on a view: the task is on today or the day after (or is the running card) and its card shows that control at the time of the press.  A step's tick is taken on a folded card of today or tomorrow, since the glance shows the step; on a later day it is refused as before.  Open from the glance opens the task view over any view, Settings included. |
| D-E-5 | **The running card is on the glance wherever its task is** (10.3: the own run's task, visible and not done), with its run's `start`, so Stop and tick reach it from any view and any day.  The control check reads the own run only when the task is not on today or tomorrow, so a press needs no extra read of the clock. |
| D-E-6 | **The next task (10.10)** is computed from the glance's today: the first visible task with `done` null through parts 0 to 3, none while a running card exists.  `wp_screen.has_next/next` carry it in every view; the Day view's today (and only today) has `has_next/next/next_text` with "Next: " and the raw title.  Its Start is `wp_start_timer(core, next)`: no new function. |
| D-E-7 | **Usual length on create (3.2, 3.11).**  Create computes U of the title's key (8.2, 8.3) before the edit, over the tasks as read, and writes `len = U` in the same edit as `created` and `title`; with no U it writes no `len` (0, as before).  The `len` write fills no Undo slot (7.1: a create fills none).  Add of a suggestion writes the U of its key, else the suggestion's own length.  In the core the U is read before the id is drawn (`act_key_usual`), which changes no id: the random bytes are the same. |
| D-E-8 | **The note of a task with no length (8.4, 8.5).**  With a U and `|U - 0| >= 10` the task gets "usually N" (amber, tappable) like any task; with no U and no length there is no note (no "guess" for a task with nothing to guess).  The note's Keep reads "Keep no length" for `len` 0; keeping writes `kept = U` as before. |
| D-E-9 | **API.**  `wp_glance_card {wp_card card; int part; int start; int len;}`, `wp_glance_day {wp_day day; const char *weekday; const char *date; wp_text day_line; const wp_glance_card *cards; size_t card_count;}`; at the end of `wp_shown_day`: `bool has_next; wp_id next; const char *next_text;`; at the end of `wp_screen`: `wp_glance_day glance[2]; size_t glance_count; const wp_card *running; int64_t run_start; bool has_next; wp_id next;`.  No new function, event or status. |
| D-E-10 | **Checks.**  Reference: `Screen._glance`, `glance_card`, `_next_line`, `keep_text`; `Views.glance_days`, `glance_tasks`, `glance_shown`, `next_task` and the glance in `_control`; `Usually.key_samples`, `key_usually`, `note`; `Install.create_task`, `Suggest.add_suggestion`.  `harness/tests/test_glance_next.py` (24 plants) and `test_usual_length.py` (8 plants).  Core: `screen.c` (`glance_make`, `next_find`, `day_make`), `api_ui.c` (`ui_on_glance`, `ui_card_or_glance`, `ui_run_glance`), `ui.c` (`wp_ui_running_card`), `views.c` (`wp_views_glance_days`, `wp_views_on_glance`), `notes.c` (`wp_notes_key_usual`), `usually.c`, `actions.c` (`act_key_usual`).  Vectors (new phases, last in their generators, TEST-11): `api_ui4` scripts of every glance control in Settings and To-do, a step tick from the glance, the running card on a far day, "Folder unavailable" mode, presses that waited, the screen of 9999-12-31, and a create with U, length 0, "Keep no length"; `actions` create_task over timed tasks of the title's key with the faults of 1.12; `api_ui_sug` sequences whose suggested keys have a U.  The M4 projection (`_project4`, `sj_m4`) carries the day's `next` and the glance.  Layer 3: the steps `glance_tick` (weight 4; m 0 tick, 1 a step's tick, 2 Start/Stop, 3 open) and `start_next` (weight 3), in the whole comparison and the M5 scope; the M3 and M4 scopes leave both out and project the glance and the next line away (`scope.GLANCE_STEPS`), so their corpora are unchanged.  `test_usual_length` is a plant file of every scope, `test_glance_next` of M5. |
| D-E-11 | **Hints and misses.**  The whole and M5 corpora changed (new kinds), and the reference shows and accepts more in every view, so the hints of every scope were measured again (every plant from sequence 0, budget 1000).  Every plant of test_glance_next.py is found by the whole comparison and M5.  Off `plants.KNOWN_MISSES`, now found: `test_fields.SaveWithoutTheCommitBefore` (717) and `test_views.ANoteOfAnyTaskInTheTaskView` (191); under the scopes they count again (`_QUESTION`, `_NOTE` under M3/M4; M5 lists them).  On it (CHECK-CHANGE): `test_values.StartWithAFraction` (now raises before it differs: the glance formats the start of every card of today and tomorrow in every view), `test_sim_plants.MoveActsWithoutAnOffer`, and the two suggestion plants of test_usual_length.py (a suggested key with a U is rare in the corpus; the api_ui_sug vectors reach it).  Scope lists gain `test_card_steps.TickOnAFoldedCard` (the glance takes a step's tick on a folded card of today or tomorrow, D-E-4) and the three no-length note plants (M6); under M5 also `PosThenId`, `DeleteOnTheCard`, `DeleteOnlyInTheTaskView`, `DeleteOnAListedTaskNotShown` and `SaveWithoutTheCommitBefore` (each found by the whole comparison); `test_hand_order.PosOrdersTasksWithAStart` leaves the M5 list, as it is on `plants.KNOWN_MISSES`.  The new M5 corpus found a bug of 3.10 in the core (a `.from-` name taken by an empty copy of the same change), fixed with its regression `copy_after_an_empty_copy.py`. |

What a shell changes: nothing is required (new members at the end of two
structs, two new structs).  To show the feature: a widget or a
notification draws `glance[0..glance_count)` (weekday, date, `day_line`,
and each `cards[i].card` with the shell's card drawing, its `start` and
`len` if wanted) and `running` with `run_start` for a live timer; its
controls call `wp_tick`/`wp_untick`, `wp_tick_step`/`wp_untick_step`,
`wp_start_timer`/`wp_stop_timer` as `card.timer` says, and `wp_open_task`
(then bring the window forward).  The Day view draws, on the day with
`has_next`, the line `next_text` below `move_undo` with a Start button
that calls `wp_start_timer(core, next)`.  The note's Keep button shows
`note_keep` as before (it now says "Keep no length" for length 0).  A
shell that copies the screen copies the glance's cards, steps and texts
as it copies a day's.  The stub core of `shell/windows/stub` needs no new
function.

After merging main (#75 Month view and add sheet, which adds no step to
the corpus, D-MA-5) the hints of every scope were measured again (every
plant from sequence 0, budget 1000): the whole comparison and the M3, M4
and M5 scopes find every plant at the sequence they did, and every plant of
`plants.KNOWN_MISSES` and of the scope lists is still missed, so
hints*.json and the lists are unchanged.

Questions for Davy: (1) should the glance's day line open the panel when
the day is over (now it is plain)? (2) should "Next:" skip a task with a
start time later than now, or one of a later part, in favour of an
earlier untimed one (now strictly the order of 4.2)? (3) should a widget
offer "Undo" of a length it shows (now not a glance control)?

## Repeating tasks

Davy, 2026-12-11: a task can repeat.  His reference (a screenshot of the
reference app): the task view of "Morning routine" has a row "Repeat"
with a dropdown showing "Every weekday", beside "Time of day", "Date",
"Duration" and the sub-tasks; the same task, with its five steps
unticked, is in the Morning part of Thu 10 and of Fri 11 (one folded,
one unfolded).  `design/` has no repeat board, so the menu below is the
reference's set.  SPEC changes: 0.1 (the repeat control, a step's tick
control of an occurrence), 2.1 (the fields `repeat` and `occ`, a step's
tick on an occurrence), 2.6 and the new 2.7 (series, occurrences, rule
days, the occurrence id), 3.3, 3.4, 3.6, 3.7, 3.8 (which item an action
writes), the new 3.13 (set the repeat), 4.1 (never on the To-do list),
7.5 (the length offer of a series), 10.7 (the repeat control).  This
changes the frozen `waypoint.h` (one enum, three functions, a member at
the end of `wp_card` and two at the end of `wp_screen`); the shells are
told (below).

The one requirement that shapes everything: two devices must never make
two tasks of the same day's occurrence, whatever they do offline.  So no
device ever *creates* an occurrence: occurrences are a function of the
series (its rule and its first day), and the id of each one is a function
of the series id and its day.  What a user does to one occurrence is an
edit of the item with that id, merged per field like any other (1.5).

| # | Decision |
|---|---|
| D-R-1 | **The series is a hidden task.**  A task whose effective `repeat` is not null is a **series**.  `repeat` is `null` or `{"every": e, "until": u}`, `e` one of `"day"`, `"weekday"`, `"week"`, `"month"`, `u` null or a day.  A series is never shown itself (2.6: not visible); it holds what all its occurrences share: `title`, `created`, `icon`, `prio`, `len`, `kept`, its steps (with their titles, icons and order), and its `place`, whose `day` is the **first day** and whose `part`, `start` and `at` are the time of day of every occurrence that was not moved.  A series whose `place` is null has no occurrence (changed by D-R-15: such a task is not a series). |
| D-R-2 | **Rule days.**  The occurrences of a series are on its **rule days** R: the first day F itself, and each day R > F up to `until` (when not null) and 9999-12-31 with: `day` every day; `weekday` Monday to Friday; `week` the weekday of F; `month` the day of the month of F, or the month's last day when the month is shorter (F 31 January: 28/29 February, 31 March, 30 April).  The menu offers Never, Every day, Every weekday, Every week, Every month (the reference's dropdown). |
| D-R-3 | **The occurrence id.**  The occurrence of series S on rule day R is the task item with id `occ(S, R)` = `t` + the 16 lowercase hex digits of the 64-bit FNV-1a hash (offset basis `cbf29ce484222325`, prime `100000001b3`) of the 27 bytes of S followed by R.  Every install computes the same id, so a tick of Friday's routine on the phone and one on the laptop are two writes to the same `(item, field)`, merged by 1.5: never two tasks.  FNV-1a is not a secure hash; a collision with another task id needs about 2^32 ids in one log (2^-64 for one pair), which the 150-bytes-per-edit logs never reach; a hash collision is listed as a known limit. |
| D-R-4 | **What an occurrence keeps of its own.**  Its own fields are `occ`, `place`, `pos`, `done`, `deleted`, and one tick per step: the field named by the step id (`s` + 16 hex), `true` or `false`, default `false`.  `title`, `created`, `icon`, `prio`, `len`, `kept`, `repeat` and the steps are read from its series (its own entries for them are kept and never used).  An occurrence that has no allowed `place` entry **follows its series**: its place is `{day: R, part, start, at}` of the series' `place`; it has its own place once an action moved it.  Its `pos` is its own (default 0).  New occurrences start with every step unticked, not done, not moved. |
| D-R-5 | **`occ` names the occurrence.**  Every edit that writes a field of an occurrence first writes `occ` = `{"task": S, "day": R}` to it (1.12 step 1 drops it once it is there; two devices write the same value).  An item whose `occ` names (S, R) with `occ(S, R)` equal to its own id is that occurrence wherever it was moved; the occurrences that were never written (no entry at all) are found from the rule, on the days asked for.  So a moved, ticked or timed occurrence is found anywhere (6.3, 8.2, 7.5), and the read of a day needs only the series and the entries of that day's ids. |
| D-R-6 | **Visible (2.6).**  A task that is a series is not visible.  An occurrence (S, R) is visible when S is a series with a title and `deleted` false, R is one of its rule days, and the occurrence's own `deleted` is false.  So stopping or changing the rule hides the occurrences that are no longer on rule days, with their state kept in the cache (they come back if the rule does).  A step is visible when its own title is not empty, it is not deleted, and its task is a visible task or such a series. |
| D-R-7 | **Which item an action writes ("this one or all").**  The series (all occurrences, past ones included): 3.3 title, icon, priority, length; 8.5 Use and Keep; 3.8 create, rename, icon, delete and move of steps; 3.13 the repeat; and the **time of day** of an occurrence that follows its series: 3.7 (start time) and the task view's day-and-part control when it keeps the occurrence's day (only the part changes).  The occurrence itself (`occ` first): 3.4 tick and un-tick, 3.5 delete, 3.6 every move to another day and every drag (the occurrence then has its own place, and from then on 3.7 and the part control change it alone), 5.6 Move, a step's tick (3.8, into the occurrence's field for that step), the timer (6.1: `run.task` is the occurrence; segments are the occurrence's, so "usually" (8.2) learns from past occurrences, which share the title).  Undo: `place` and `deleted` slots are the occurrence's; the `len` slot is the series' and its offer is shown on the cards of all its occurrences. |
| D-R-8 | **Never on the To-do list.**  An occurrence always has a day: its task view has no "To-do" control, a drop of its card on the To-do list does nothing (as a drop that had to wait does), and so do 3.6 calls that would put it there.  (Also why a write of `place` to an occurrence is never `null`, so 1.12 step 1 can keep comparing with the default `null`: an occurrence's derived place is not a default.)  The To-do list never shows an occurrence (4.1 lists tasks with place null). |
| D-R-9 | **Setting the repeat (new 3.13, `wp_set_repeat`).**  A control of the task view, shown for a task on a day (as 3.7) and for every occurrence.  On a plain task T on day D with a rule: one edit writes `T.repeat = {every, until: null}` and makes T's day its first occurrence: `occ` of occ(T, D), its `done` (T's), its `pos` (T's) and a tick for each of T's visible steps that is ticked; the timer rule of 3.4 for T.  T disappears and its first occurrence shows where T was; an open task view of T moves to it (the fold state too).  On an occurrence (S, R): a rule writes `S.repeat = {every: rule, until: null}` (changing the rule or starting a stopped series again); **Never** stops the repeat after this one: `until = R`.  The control shows the rule of the series, or Never when no rule day of the series comes after R; Never on a plain task does nothing.  No Undo (U3: as the hand order). |
| D-R-10 | **Delete, Move, Undo.**  Delete (3.5) on an occurrence deletes that occurrence only ("Deleted Morning routine · Undo" as for any task); the series goes with Never and Delete.  Move to next day (5.6) moves that occurrence: it is offered as any task (on D, not done, no start, `len` > 0) and lands on D + 1 with its own place, so D + 1 then has it besides its own occurrence.  Undo of a move writes the occurrence's `place` back to its derived place (as an own entry). |
| D-R-11 | **What shows where.**  The Day view, 3 days and Agenda (14 days) show on each day the visible occurrences whose place is on it, in the order of 4.2 (`at` of a following occurrence is the series' `place.at`), counted in the day's load (5.1) and offered as above.  The To-do list: never.  The panel: as any task.  The timer: on an occurrence, as on any task; a series has no card.  Each card of an occurrence shows its own tick, steps ticked on it (k/n), fold state (per occurrence id, D-S-1), timer and notes.  `wp_card.repeat` names the rule (for a repeat icon on the card), `WP_REPEAT_NEVER` for a task that does not repeat. |
| D-R-12 | **API.**  `typedef enum wp_repeat { WP_REPEAT_NEVER = 0, WP_REPEAT_DAY, WP_REPEAT_WEEKDAY, WP_REPEAT_WEEK, WP_REPEAT_MONTH } wp_repeat;` `wp_status wp_set_repeat(wp_core *, wp_id task, wp_repeat)` (the open task view's control; a value outside the enum is `WP_INVALID_ARGUMENT`; disabled in "Folder unavailable" mode); `wp_tick_step_of(core, task, step)` and `wp_untick_step_of(core, task, step)`: the tick control of `step` on the card or task view of `task`, needed because Thursday's and Friday's cards show the same step ids (`wp_tick_step(step)` is the control of the open task view when it shows the step, else of the step's own task, so it does nothing on a card of an occurrence).  At the end of `wp_card`: `wp_repeat repeat`; at the end of `wp_screen`: `bool task_has_repeat_control` and `wp_repeat task_repeat`. |
| D-R-13 | **Determinism.**  Everything is a function of the cache (S1): the rule days of a series, the ids of its occurrences and their own entries.  Two devices that tick one occurrence write the same item; one that stops the repeat while the other ticks a later occurrence: the tick is kept and hidden, and comes back if the repeat is set again.  Two devices that set different rules: 1.5 picks one `repeat` value.  Nothing is materialised in advance, so the logs grow only with what users do. |
| D-R-14 | **Checks.**  Reference: `items` (fields, `occ_id`, rule days), `install` (series and occurrences in `value`, `visible`, `tasks_on`, the writes of D-R-7), `views` (the repeat control, the step tick of an occurrence), `screen` (`repeat`); `harness/tests/test_repeat.py` with plants.  Core: `repeat.c` (rule days, `occ`), `items.c` (occurrence records: the series fields, derived place, ticks; the following occurrences of the days shown), `actions.c`, `api_ui.c`, `screen.c`.  Vectors: `api_ui4` sequences 2301 and 2302 (D-R-15; 2201 and 2202 before the merge of D-R-18) (`_a7_scripts`: every control on series and occurrences, series edits, the `len` Undo from another occurrence's card, Never, rule changes, Move, lines from elsewhere, "Folder unavailable").  Layer 3: the step `repeat` (Never, the four rules, Never from another occurrence's view, a press that waited while the view closed, a step ticked first and two weeks shown, Every month from a 31st, the card then dropped on the To-do list); `card_step` presses `tick_step_of`/`untick_step_of`; six `odd` rows (rules written elsewhere, values that are none, an occurrence's own lines, an `occ` that is not its own); M3 and M4 scopes take 2.7, 3.13 and test_repeat's plants (`LenUndoOnFirstOnly` is a known miss of M3: Undo is M4); hints measured again from sequence 0. The C core is M4: `wp_set_repeat` has no timer rule there (no timer runs in M4), as its tick has none. |
| D-R-15 | **A series needs a day (design review, changes D-R-1).**  D-R-1 said "a series whose `place` is null has no occurrence".  That state is reachable by sync alone: the phone sets Every weekday on a task while the laptop, offline, drops the same task on the To-do list; after the merge (1.5, per field) the task has a rule and no day, and it was then shown nowhere, with no control left to bring it back.  So: a task is a series only when its `repeat` is not null **and** its `place` is not null.  With a rule and no day it is a plain To-do task (its own `done` and its steps' `done` apply, no Repeat control, D-R-8/question 6); the rule is kept, and when an action puts it on day D it is a series again with first day D (its task view, if open, closes as for any task that stops being visible).  Nothing is written for this: it is the same function of the cache on every device (S1). |
| D-R-16 | **Reviewed and kept (sync safety).**  (a) No action creates an occurrence and ids are `occ(S, R)`, so 1.5 merges all devices' edits of one day into one item: checked for tick/tick, convert/convert (same day: same first occurrence; different days: 1.5 picks one `place`, the other first occurrence is off the rule days and hidden), Never/rule change (one `repeat` value wins).  (b) Rule days depend on the series' `repeat` and `place.day` only, never on today, the zone or the window shown.  (c) A series' first day never moves by a control (every move is the occurrence's), so past occurrences keep their ids.  (d) Known limits, accepted: a tick, a timer start or a move written to the plain task by a device that had not yet seen it become a series lands on the series (the tick is hidden, 6.3 rule 2 ends the timer, the move changes the first day); an id that equals `occ(S, R)` only counts as that occurrence, without an `occ` entry, while its day is among the rule days an install computes (lines from elsewhere only: every edit of the app writes `occ` first); an occurrence whose own `place` is null (a line from elsewhere only: no control writes it, D-R-8) is listed on the To-do list by 4.1 and can be put on a day again (vectors, sequence 2202). |

| D-R-17 | **A task that repeats is not suggested (4.5, asked for by the author of the suggested tasks, PR 61: "a key is taken when a visible task with that key has a repeat rule").**  Under D-R-6 the task that has the rule, the series, is never visible, and its occurrence of a day is an item only once an edit named it; so today's unwritten occurrence took no key, and the ticked occurrences of the last weeks, history tasks of 4.5, made "Usual on Mondays" of the routine that is already on Monday.  So, besides the rule of 4.5: a key is **taken** when it is the key (8.1) of the `title` of a series S (a task that is not an occurrence, with a `repeat` and a `place`, D-R-15) whose `title` is not `""` and whose `deleted` is false (the series whose occurrences can be visible, D-R-6), and S **still repeats**: `repeat.until` is null, or `repeat.until` ≥ T, or `place.day` ≥ T (T today).  It does not look at which occurrences are visible: deleting, ticking or moving today's occurrence does not bring the suggestion back, and nothing has to be computed from rule days.  A series stopped with Never on rule day R (`until` = R) takes its key up to and including R; from R + 1 its past days can be suggested again (the user stopped it; a suggestion is how it comes back as a plain task).  `until` written by the app is a rule day not before the first day, so "still repeats" is then exactly "has a rule day ≥ T, or no end"; `place.day` ≥ T covers a line from elsewhere whose `until` is before the first day (the first day is always a rule day).  A task with a rule and no day (D-R-15) is a plain To-do task and takes its key as any task of the list does.  An added task that counts has no day, so it is never a series.  In the `created` test of the next steps (4.5, candidates 1) such a series, still repeating or not, counts as a visible task with its key and `created`: its occurrences are visible tasks with the series' `created` whether or not the cache has an entry for them (2.7), and the core's snapshot holds the unwritten ones of the days shown only, so without this the suggestions would depend on the days shown.  Found with it: the next step of an occurrence (4.5, candidates 1) is read by 4.3, from the occurrence's own ticks of its series' steps; `suggest.py` read the `done` of the series' steps and `suggest.c` found no step of an occurrence at all (both now follow 4.3; a step whose `task` names an occurrence is no step of it).  Reference: `suggest.py` `_taken`, `series_created`, `open_steps`, `repeat.py` `still_repeats`; core: `suggest.c` (an entry of the key table for each such series, with its `created`, taken while it still repeats; `sg_ticked`); `test_repeat.py` `test_a_repeating_task_is_not_suggested` and `test_the_next_step_of_an_occurrence` with the plants `RepeatingTaskSuggested`, `StoppedSeriesKeepsItsKey`, `SeriesForgottenByTheNextSteps` and `NextStepByTheSeriesSteps`; vectors: `api_ui_sug` sequences 220 to 339 (histories with series, with and without an end, and written occurrences; `set_repeat` among the presses) and 340 (scripted). |
| D-R-18 | **With the timer, the glance, the Month view, the add sheet and the export (the merge with PR 77 and main up to #81).**  The add sheet of main is SPEC 3.12, so Set the repeat is **3.13**.  (a) *Timer.*  Nothing new in the rule book: a timer started on an occurrence writes its `occ` right before the `run` (2.7), `run.task` is the occurrence, so segments, measured minutes (6.4), "took" (10.5) and the samples of "usually" (8.2, by the series' title) are per occurrence (D-R-7); 6.3 rule 2 ends a timer whose occurrence stops being visible (the rule changed, Never).  `wp_set_repeat` on a plain task has the timer rule (3.13; question 5: the timer stops, it does not go on on the first occurrence); the C core now does both (`actions.c` `wp_actions_start_timer`, `wp_actions_set_repeat`).  (b) *Glance (10.8), next task (10.10), Month view (10.9).*  They show "the visible tasks on a day", which by 4.2 include the occurrences of that day, so an occurrence is on the glance, is the next task, and is a chip, on its rule days, with no new rule.  A step's tick on a card of the glance is `wp_tick_step_of(card task, step)` (for an occurrence the only form that names it, D-R-12; `wp_tick_step(step)` keeps doing a plain task's); a chip of an occurrence dragged on the To-do list does nothing (D-R-8).  The snapshot's window (`wp_items_window`) is now up to three ranges of days: the days shown and the day after, today and tomorrow (the glance, in every view), and the Month view's grid.  (c) *Export (12.2, 12.3).*  The visible occurrences of a series are without end, so the export has those the cache has an entry for (an edit named them: the first one always, and each one ticked, timed, moved or changed); a series has no line; the step lines under an occurrence are its series' steps, `task` the occurrence's id, `done` its own tick.  (d) *Add sheet.*  It makes a plain task; a repeat is set in its task view afterwards. (e) *The snapshot kept up to date by change (#76).*  Nothing in the rule book: the snapshot is the core's (docs/PERF.md).  `items.c` keeps the cache's records sorted by id, each with its own values of what an occurrence reads from its series (`wp_task_rec.own`), and after them the window's occurrences that have no entry (`unwritten`), sorted by id; after a patch or a change of the window it works out again which records are series and occurrences, the tail, and each occurrence's fields, key and visibility from its series, and orders again by key (8.1) the records whose key changed with their series.  A window change with no series does nothing.  A lookup by id goes through both runs (`wp_items_task`; `suggest.c` `sg_find`). |

Not decided by the reference and the rule book, so asked (the default
is what is built):

1. Changing the rule (say from Every day to Every week) re-plans the
   whole series from its first day, past occurrences included (their
   ticks are kept and come back if the rule does).  Default: yes.  The
   alternative, "from this day on", needs a series per rule change.
2. Editing title, length, steps or the time of day changes every
   occurrence, past and done ones too.  Default: yes ("all"); there is
   no "only this one" for them.
3. Every month on the 29th-31st: the last day of shorter months
   (default), or skip those months?
4. Delete on an occurrence deletes only that day's (default); should
   there be "Delete all" as well (now: Never, then Delete)?
5. Setting a repeat while a timer runs on the task stops the timer
   (default, the timer rule); or should it carry on on the first
   occurrence?
6. A task on the To-do list gets no Repeat control until it is put on a
   day (default), and an occurrence cannot be put on the To-do list.

### Merge with PR 77 (for a restarted agent)

`origin/claude/project-thread-79orti` (PR 77: the M5 timer, the glance and
the next task, main up to #81 with the coverage gate #69, the snapshot
kept by change #76, the Month view and add sheet #75, the export #74, CI
trains #78) is merged into this branch; decisions in D-R-18.  Renumbered
by the merge: Set the repeat is SPEC 3.13; the scripted vectors of
repeating tasks are `_a8_scripts`, `api_ui4` sequences 2301 and 2302
(2201 and 2202 are the glance's), and `api_ui_sug` 220 to 339 and 340
(160 to 219 are the timed suggestions of PR 77); `task_has_repeat_control`
and `task_repeat` are the last members of `wp_screen`, after PR 77's.
Steps, in order (tick each here when done):

1. [x] Conflicts resolved, builds, ctest passes; merge committed.  The
   snapshot (`items.c`) then loaded whole whenever a task had a `repeat`
   or an `occ`, or the window changed (stage 1).
2. [x] `items.c` stage 2: occurrences with the patches of #76 (the records
   of the cache stay sorted in `task_buf`, each with its own values of
   what an occurrence reads from its series (`wp_task_rec.own`); the
   occurrences with no entry are a tail after them, rebuilt at each load,
   patch and window change; a window change reads nothing from the cache;
   a record whose key changes with its series is ordered again);
   `items_patch_test.c` with rules, occurrence edits and segments, and
   windows that change between gets (commit 0065824).  `test_repeat.py`:
   `test_timer_glance_and_next_task` (an occurrence's timer and measured
   minutes, Set the repeat stopping a plain task's timer, the glance and
   the next task) and `test_the_glance_on_rule_days`, with three plants.
3. [x] Hints measured again for every scope (whole, M3, M4, M5) from
   sequence 0 (2026-12-14; the hints of the merged corpus all differed);
   every slow test of `test_compare.py` passes (the known misses judged by
   the same check, resumably).  Whole: `test_hand_order.PosThenId` and
   `test_sim_plants.MoveActsWithoutAnOffer` are found again and leave
   `plants.KNOWN_MISSES` (37 left).  M3 (156): gains the two timer plants
   of `test_repeat` (`_TIMER_RULE`, `_TIMER`).  M4 (73): gains them and
   `PosThenId` (now a plant of the scope, not within 1000); loses
   `test_views.DeleteOnTheCard` (184) and `MoveFromTheFirstDay` (795).  M5
   (42): gains `test_repeat.NextStepByTheSeriesSteps` (`_SUGGESTED`),
   `test_card_steps.FoldForgottenWithoutSteps`,
   `test_lists.DeletedLineOnlyWhenTheNewestIsOnOffer`,
   `test_views.StartOnACardThatIsNotShown`; loses `DeleteOnTheCard` (37).
   The scope lists no longer name `TickOnAFoldedCard`,
   `ANoteOfAnyTaskInTheTaskView`, `DeleteOnAListedTaskNotShown`,
   `DeleteOnlyInTheTaskView`: the whole comparison misses them, so they are
   no plants of a scope (two checks of `test_compare.py` failed on it).
4. [x] Coverage gate: `harness/coverage/local.sh` with 0 gaps (0 without
   an entry, 0 entries that match nothing).  `uncovered.tsv` against
   `origin/main`: 35 new reason rows (arena allocations of the snapshot's
   tail and window, the outcomes that follow from them, and the
   unreachable ones such as a today outside the clamped range); four
   `act_edit` rows now name `act_edit_writes`; the stale `order_all` and
   `sorted_refs` rows are gone.  New checks from the spec in
   `api_ui_test.c` (test_repeat_*), `actions_test.c`
   (test_repeat_nothing, read errors), `items_patch_test.c` (allocation
   sweeps of a patch and of a whole load) and `repeat_test.c`.
5. [ ] `tools/ci-local`.

### Progress (for a restarted agent)

Commits in this order: PLAN; SPEC; reference + test_repeat; header +
frozen tokens; core + vectors; shells; layer 3 + hints; the design
review (D-R-15, D-R-16).  All done.  The shells compile against the new
header and the Windows stub has the three functions; neither shell
draws the Repeat row yet (a work order for each: the row of the task
view from `task_has_repeat_control`/`task_repeat`, `wp_set_repeat`, the
repeat icon of a card from `wp_card.repeat`, and `wp_tick_step_of` for a
step's tick on a card).

`KNOWN_MISSES` (CHECK-CHANGE: repeating tasks changed the corpus of the
comparison).  Whole comparison: off the list, now found:
`test_lists.LenLineForAHiddenTask`, `test_lists.LenLineForADeletedTaskOnly`,
`test_sim_plants.UndoWithoutAnOffer`, `test_steps.StepOnAHiddenTaskRefused`,
`test_tasks.AnyIconWritten`, `test_views.DayCountInEveryView`,
`test_fields.SaveWithoutTheCommitBefore`; on the list, found late before
(sequences 469 and 308) and not within 1000 now:
`test_card_steps.TickOnAFoldedCard`, `test_hand_order.PosThenId` (their
own test files find them; they leave the M3 and M4 lists with that).
M3: `test_repeat.LenUndoOnFirstOnly`, the two `LenLine` plants (Undo is
M4) and `SaveWithoutTheCommitBefore` (the question is M6; M4 too).

After the merge of the steps on cards and the step icons (PR 57, with
#56 To-do groups and #62 the notes on the core) every scope was measured
again, every plant from sequence 0.  `items.c` builds the keys (8.1) and
the measured minutes (6.4) of #62 after the occurrences are resolved, so
an occurrence has its series' key.  Whole comparison: the known misses
of both sides, 30, are all still missed and nothing else is; against
`origin/main` the list gains `test_card_steps.TickOnAFoldedCard`,
`test_hand_order.PosOrdersTasksWithAStart` and
`test_usually.LinesSayNoneFree` (the last two from PR 57) and loses the
seven above with `test_steps.PosCappedTooLow`, `test_steps.PosNotCapped`
and `test_views.FolderErrorGoneWhenNothingIsInput` (PR 57).  M3: unchanged
by the merge.  M4 (CHECK-CHANGE): `test_fields.InputTestedBeforeCleaning`
and `test_fields.NothingClosesBetweenTheCommitAndTheAction`, found
before at sequences 395 and 106, are not found within 1000 and go on its
list (the M3 scope or the whole comparison finds each);
`test_views.MoveFromTheFirstDay` and `test_views.DeleteOnTheCard` are
found again (795 and 97) and come off.

Commit d41c303 (3.10, `folderchange.c`: a log copied under its own name
takes that name for the later `.from-` names) is not part of repeating
tasks: a bug of the folder change that the M3 comparison found once the
repeat steps changed the corpus.  Kept, with its regression.

SPEC 4.5 (suggested tasks, PR 61) came with the merge of
`claude/stepicons-1796909405` (PR 57 with `origin/main` up to #65).
Its 3.11 (add a suggested task) keeps the number, so Set the repeat is
3.13.  The key of a task that repeats is taken: D-R-17.

After that merge and D-R-17 every scope was measured again, every plant
from sequence 0 (CHECK-CHANGE).  Whole comparison: five plants go on
`plants.KNOWN_MISSES`: `test_repeat.RepeatingTaskSuggested`,
`StoppedSeriesKeepsItsKey` and `SeriesForgottenByTheNextSteps` (D-R-17:
they need a history of a series; `test_repeat.py` and the vectors of
`api_ui_sug` find them), and `test_views.DeleteOnAListedTaskNotShown` and
`test_views.DeleteOnlyInTheTaskView` (#63; found at 479 and 46 on main,
not within 1000 with the corpus of repeating tasks: no step of the corpus
presses the delete of a To-do card on purpose, `steps.py` still opens the
task view first, so main finds them by the odd presses only;
`test_views.py` finds them).  They leave the lists of the scopes with
that.  M3: hints unchanged; `test_repeat.NextStepByTheSeriesSteps`
(D-R-17; the whole comparison finds it at sequence 406) differs only in
the suggested tasks, which both scopes project away, and goes on the M3
and M4 lists with the reason `_SUGGESTED`.  M4: `test_views.DeleteOnTheCard`
is found at sequence 184 (97 before); nothing else moved.  Against
`claude/stepicons-1796909405` the lists are now: whole 35 (35 there; gains
`TickOnAFoldedCard`, `PosThenId`, the three of D-R-17 and the two of #63,
loses the seven above), M3 150 (147; gains `SaveWithoutTheCommitBefore`,
the two `LenLine` plants, `LenUndoOnFirstOnly`, `NextStepByTheSeriesSteps`;
loses `PosThenId`, `DeleteOnAListedTaskNotShown`), M4 67 (67; gains
`InputTestedBeforeCleaning`, `NothingClosesBetweenTheCommitAndTheAction`,
`SaveWithoutTheCommitBefore`, `NextStepByTheSeriesSteps`; loses
`DeleteOnAListedTaskNotShown`, `DeleteOnlyInTheTaskView`, `DeleteOnTheCard`,
`MoveFromTheFirstDay`).

## Learning beyond the timer (edge batch 2)

SPEC changes (commit f9185d4): 8.2, 8.3 and 8.6 (a "usually" from two
samples, m the greater of the two; 8.6 line 1 "Last two times: a · b"),
6.6 (time entered after the fact for a task untimed today), 2.3 (a
segment's optional `"typed": true`), 6.1 (E ignores typed segments), 7.1,
7.5 and U3 (Undo of a typed segment), 10.7 (text 5 "how long?") and 10.10
(the next task skips tasks whose start is after the current time of day).
`WaypointTimer.tla` is unchanged: typed segments are outside the model
(spec section 6).  `waypoint.h` changes only additively.

| # | Decision |
|---|---|
| D-L-1 | **Two samples.**  `wp_usually_round(samples, count)` takes 2 or 3; with two, m is the greater.  `wp_notes_key_usual` needs two (it was three), so 3.2 and 3.11 (a new task's length) and the note of 8.4 follow; `wp_notes_last` writes "Last three times: " or "Last two times: ". |
| D-L-2 | **Untimed today** (`wp_notes_untimed`): visible, `done` not null and at or after the start of today, no segment of the task at all (any device's, typed or not: `wp_task_rec.timed`, set in `items.c measure`), and not the task of this install's run.  The `done` read is the raw value of the record, as 6.6 says, not the effective one of a running card. |
| D-L-3 | **The field.**  `WP_FIELD_TYPED_MINUTES` is a number field of the task view (its `item` names the task view, as for the length field); shown while the open task is untimed today, never prefilled, discarded by 0.7 when it stops being shown (un-tick, a segment arrives, the date changes).  Enter in it does nothing; only Save commits it. |
| D-L-4 | **Save** is `wp_save_typed_minutes(core, task, done)`: `done` is `wp_screen.typed_done`, the `done` the screen showed; 0.1 takes the press only while that task view is open, the task is untimed today and its `done` is still that one.  It commits the field (0.7); a value 1..1440 writes one new item `g…` with `seg` `{task, by, start: max(0, done − m·60000), end: done, typed: true}` (one random id, drawn only when the edit is made); a value that would make start equal to end writes nothing. |
| D-L-5 | **E (6.1) ignores typed segments** (`items.c own_seg`), so a typed segment ending after the clock cannot move a timer's start into the future. |
| D-L-6 | **Undo.**  The typed write fills one slot, field `WP_UNDO_SEGMENT` of the segment's item, before null (`act_mode.typed`); Undo writes `seg` null.  `wp_card.typed_undo` (at the end of `wp_card`) is "Saved N · Undo" (N in the text of 0.4) for the newest such slot on offer of the card's task; it is on every card of the task, the task view's included, and not a control of the glance.  `wp_undo` takes the segment's id as `task` with `WP_UNDO_SEGMENT` (anything else is `WP_INVALID_ARGUMENT`), with the slot stamp as for the other fields. |
| D-L-7 | **10.10 by the clock.**  The current time of day is the minutes from the start of today to now, 0..1439 (on a day the clock changes this is not the wall-clock reading); 0 when today was replaced by 1970-01-01, 1439 by 9999-12-31 (`core.today_replaced`).  The next task is the first undone task of today through parts 0 to 3 whose start is null or not after it, else the first undone one; `next_change` gains `today_start + start·60000` of the least later start while there is no running card and today is not replaced (0.1). |
| D-L-8 | **API** (additive): `WP_FIELD_TYPED_MINUTES` (end of `wp_field_kind`), `wp_save_typed_minutes`, `WP_UNDO_SEGMENT` (end of `wp_undo_field`), `wp_card.typed_undo`, and at the end of `wp_screen` `typed_label`, `typed_minutes`, `typed_done`.  Comment (D) of WO-3.01 amended (test_header_freeze `AMENDED`). |
| D-L-9 | **Scopes.**  6.6 is M5's: the M3 and M4 references have no untimed task, their vocabularies leave the steps `typed` and `typed_undo`, the press and the field out, and their projections drop text 5, the task view's `typed` and `typed_undo` (which the core shows).  The later starts of 10.10 are in `next_change` on both sides of every scope.  M5 gains 6.6, the press, the two steps and test_learning. |
| D-L-10 | **Checks.**  Reference: `usually.py`, `timer.py` (`untimed_today`, `save_typed`, `last_end`), `fields.py`, `views.py` (`next_task`, `later_starts`, `_control`), `screen.py`, `lists.py typed_undo_line`; `harness/tests/test_learning.py` (32 plants, every one found by its tests).  Core: `usually.c`, `notes.c`, `items.c`, `values.c`, `actions.c wp_actions_save_typed`, `undoline.c`, `screen.c`, `api_ui.c`.  Vectors (new phases last, TEST-11): `usually` `round2` rows; `api_ui4` `_a8_scripts`.  Layer 3: steps `typed` (weight 3) and `typed_undo` (weight 2).  Hints of every scope measured again.  Off `plants.KNOWN_MISSES`: `test_sim_plants.MoveActsWithoutAnOffer`, `test_usually.LinesSayNoneFree`.  On it, with reasons (CHECK-CHANGE for the first two, found before): `test_views.ANoteOfAnyTaskInTheTaskView`, `test_steps.RenameCutNotCleanedAgain`, and `test_learning` `EIncludesTypedSegments`, `NextSkipsTheCurrentMinute`, `NextAtTheEndsByTheClock`, `SecondSaveWritesADuplicate`, `TypedFalseAccepted`; on the M5 list `test_learning.LastThreeTimesWithTwo` (the note is M6's). |

What a shell changes: nothing is required (new members at the ends of
`wp_card` and `wp_screen`, new enum values at the ends).  To show the
feature: the card draws its texts as before (text 5 comes as a grey
text); the task view draws, while `typed_label` is set, the label, the
number field `typed_minutes` (`WP_FIELD_TYPED_MINUTES`) and a "Save"
button that calls `wp_save_typed_minutes(core, task, typed_done)`; a card
draws `typed_undo` like `length_undo`, its Undo calling `wp_undo(core,
typed_undo.task, WP_UNDO_SEGMENT, typed_undo.stamp)`.  The Android codec
(the JNI copy of `wp_screen`) and the Windows snapshot (`shell/windows`)
need no change now and lose nothing they show; to offer the feature they
copy `typed_undo` of a card and the three task-view members.  The stub
core of the shells' own checks (`shell/windows/stub/stub_core.c`, also
built by `shell/android`) names `WP_FIELD_TYPED_MINUTES` in its two
switches over the field kinds (`-Werror=switch`) and has a
`wp_save_typed_minutes` that does nothing, as its `wp_save_minutes_spent`.

## Devices in Settings (sync health)

SPEC changes (commits 05dabd5 and 510bc73): 1.15 (the device's name,
given by the interface after a start; "This device", a line per other
device with its last change, the conflict copies of the folder), 2.5a
(the device item `d` + install id, field `name`), 10.2 (Settings shows
them), section 2's intro (the kind `d`).  `waypoint.h` changes only
additively; `wp_host` is unchanged.

| # | Decision |
|---|---|
| D-D-1 | **The item.**  `d` + 16 lowercase hex is a device (`id.c` `WP_KIND_DEVICE`, at the end of the enum), field `name` a clean title, default `""` (`values.c`).  No list, card or rule reads it but the Settings lines. |
| D-D-2 | **The name edit** is `wp_set_device_name(core, name)`: 0.3 (`wp_input_clean`) and 3.1 cleaning, then one edit of `name` on `d` + own id with its own "now" (`actions.c wp_actions_device_name`, mode: no undo slot, no field commit).  It is not a user action (`wp_ui_action` is not called): nothing closes, no dirty field is committed, the folder error stays.  An empty name writes nothing; a name equal to the effective value is dropped by 1.12 step 1, which is the spec's "differs" (the effective value of an equal name is the raw one); "Folder unavailable" mode makes no edit (`edits.c`, outcome `disabled`).  A name not written (out of memory, 1.12 stops or fails) is given again at the next start: no retry. |
| D-D-3 | **Other devices** are read in one query over every entry (`entries.c wp_entries_devices`: `d`, `max(l)` grouped by `d`, by last change descending, then id), only to build Settings (one scan per Settings screen; M7 measures it with the rest, PERF-2).  The own install is skipped after its row is checked; a `d` that is not 16 bytes or an `l` outside 0..2^53 is a cache error (MEM-4), as for every reader.  A name that is not a clean title reads as its default (1.6), and the empty name shows the first 8 characters of the id. |
| D-D-4 | **Days from the start of today.**  The clock interface has `local_date` and `today_start_ms` only, so R is counted from S = the start of today: "today" when l ≥ S (also when l is after now), else N = ceil((S − l) / 86400000), "yesterday" for N = 1, "N days ago" otherwise (`fmt.c wp_fmt_last_change`).  The days shown change when the date does, which every shell already reports (`wp_time_passed`). |
| D-D-5 | **Conflict copies** are the logs listed by the most recent read pass that could list the folder whose name is not exactly `<16 hex>.log` (length 20, `logname.h WP_LOGNAME_OWN_LEN`): sync-tool copies and the copies of 3.10.  `readpass.c` counts them right after the listing into `store.conflict_copies`; a pass that cannot list changes nothing; 0 before the first.  "1 conflict copy in the folder" or "N conflict copies in the folder"; none when 0. |
| D-D-6 | **Interfaces.**  `set_device_name(text)` is an event of the comparison (`adapter.py` PRESSES: 59), not a control of `views.py`: the reference refreshes, sets the name and refreshes, with no commit and no change to the folder error.  The shells call it once after each `wp_open`, never from a user's input. |
| D-D-7 | **API** (additive): `wp_set_device_name`, `wp_device_line`, `WP_DEVICES_HEADING`, and at the end of `wp_screen` `this_device`, `devices`, `device_count`, `conflict_copies` (NULL and 0 outside Settings; `devices` NULL when there are none).  `waypoint_h.frozen` rewritten. |
| D-D-8 | **Checks.**  Reference: `items.py`, `install.py` (`set_device_name`, `device_name`, `other_devices`, `last_change_text`, `device_lines`), `storage.py` (`conflicts`, `conflict_text`), `screen.py`, `views.py`; `harness/tests/test_devices.py` (26 plants, every one found by its tests and by the whole comparison).  Core: `id.c`, `values.c`, `entries.c`, `fmt.c`, `readpass.c`, `actions.c`, `api_store.c`, `screen.c`.  Vectors (new phases last, TEST-11): `id`, `values`, `effective` (the device item; the older phases skip the kind `d`), `fmt` (`conflicts`, `last_change`), `api_ui4` `_a9_scripts` (names typed, other devices around the start of today, the next day, conflict files, the mode, a dirty field with a folder error).  ctests: `id`, `fmt`, `screen_json`, `api_ui` (the name with no cache, every allocation failing, NULL, after an exit), `entries` (SQLite failing in turn, broken rows, UTF-16).  Coverage: two reviewed rows in `devices_make` (appends of at most 50 bytes to a scratch buffer that holds its first 64-byte block).  Layer 3: the step `device_name` (weight 3, last in VOCABULARY): the name after a restart, twice, in Settings, and in "Folder unavailable" mode after a conflict copy was read; an install that only names itself (`00000000000000dc`) writes its name now or exactly two days before the start of today.  The whole corpus changed, so `hints.json` was measured again (every plant from sequence 0, budget 1000).  The "disabled" outcome of an edit is now reached (the name in the mode).  Off `plants.KNOWN_MISSES`, now found: `test_storage_unavailable.EditsInTheMode` and `test_sim_plants.EditsInFolderUnavailableMode` (23: the name in the mode), `test_steps.RenameCutNotCleanedAgain` (553; under M3, M4, M5 at 79, 40, 154).  On it (CHECK-CHANGE): `test_storage_edit.UndoEmptiesItsSlotWhateverHappened` (was 581, now after 1000; test_storage_edit.py finds it). |
| D-D-9 | **Scopes.**  1.15 is of no milestone's scope: the M3, M4 and M5 vocabularies leave the step and the press out (`scope.DEVICE_STEPS`; their corpora and hints are unchanged) and their projections drop the three Settings members, which both sides show. |

What a shell changes: nothing is required (new members at the end of
`wp_screen`, a new function).  To show the feature: after each `wp_open`
call `wp_set_device_name` with the system's name for the device (Windows:
`GetComputerNameExW(ComputerNamePhysicalDnsHostname)` in WTF-8, given by
`core_thread.c` from `wpw_core_thread.device_name`; Android:
`Settings.Global.DEVICE_NAME`, else `Build.MODEL`, passed to
`nativeStart`); in Settings draw `WP_DEVICES_HEADING`, `this_device`,
each `devices[i].text` and `conflict_copies` like the lines of 1.9 and
1.14.  A copy of the screen must copy the new members (the Windows
snapshot does; the Android codec is version 9 and carries them after the
glance).  The stub core takes the name and shows sample lines.

## Quality evidence (agent-trust proposal, Davy, 2026-12-09)

Waypoint is built almost entirely by agents. When a milestone gate or a
pre-release says "green", Davy can check in a few minutes what was tested,
how thoroughly, and that no check was weakened to get there, without
trusting any model's summary. The bar is SQLite's testing (branch and
MC/DC coverage, independent harnesses) and DO-178C (structural coverage,
traceability, reviewed deviations). This adds measurement and evidence; it
does not change `spec/SPEC.md`.

### Decisions (Davy, 2026-12-09)

| # | Question | Decision |
|---|---|---|
| Q-E1 | What the coverage gate requires | **100% branch and MC/DC of `core/src`, with reviewed exceptions** (SQLite / DO-178C level A): every outcome no check reaches is listed in `harness/coverage/uncovered.tsv` with its reason |
| Q-E2 | Who signs off the uncovered list | **The Opus milestone reviewer**, as for the equivalent mutants of layer 5 |
| Q-E3 | CODEOWNERS on checks | **No.** The check-drift job (H20) alone guards the checks; Davy reads its list in the gate report |

### Harness items

Built by Opus in the "evidence" thread (harness work: a weak check lets
every later builder through). Nothing here is on the path of a PR except
H20, which takes about two minutes beside the `core` job.

| Id | Item | Where | State |
|---|---|---|---|
| H16 | Coverage build: clang 18 source-based coverage with MC/DC of the core only (`-DWAYPOINT_COVERAGE=ON`), separate from the sanitizer builds; every C check and every Python layer on the core (through `WAYPOINT_CORE_LIB`) writes its own profiles (`LLVM_PROFILE_FILE=...%p-%m.profraw`), merged per layer and all together | `CMakeLists.txt`, `.github/workflows/evidence.yml` jobs `coverage-c`, `coverage-py`, `report` | Built; measured, no gate |
| H17 | Gate report `evidence/<commit>/report.json` and `report.html`, built only from raw outputs (JUnit of every job, the GitHub API's job list, llvm-cov exports, fuzz logs, Mull's Elements JSON, the drift list), with the SHA-256 of each; `evidence.py verify` rebuilds it and compares byte for byte | `tools/evidence/evidence.py`; JUnit and artifacts from `harness.yml` | First version: build facts, rules with the checks that name them and their result, jobs with test and skip counts and the command to run each again, sanitizers, coverage per layer, file and function, the uncovered list, fuzzing, mutation, drift |
| H17b | Model checking in the report: states explored per TLA+ model and config, steps replayed per adapter | `harness/replay/replay.py` writes a small JSON per replay | To do |
| H18 | libFuzzer targets for the line parser (1.3) and value validation (1.6), exactly sized buffers (TEST-3), with checks of what 1.3 says a valid line is; committed corpus (seeded from the vectors by `harness/fuzz/seed.py`); replayed by gcc with sanitizers (TEST-4); 2 minutes per target after every merge, 20 minutes nightly, longer on TheAlien; any crash fails | `harness/fuzz/`, `evidence.yml` job `fuzz` | Built. Plant check: a parser that skips the CRC test (1.3 a) fails the corpus replay |
| H18b | Mull on `core/src` against every C check, nightly, 4 shards; a mutant counts as killed when any check kills it; survivors listed with their entry in `harness/mutation/equivalent.tsv` | `harness/mutation/mull.yml`, `evidence.yml` job `mutation` | Built; first runs measure |
| H19 | The gates: (1) coverage: the build fails if an outcome of `core/src` is not reached and not in `uncovered.tsv`, or if coverage drops; (2) mutation: no survivor outside `equivalent.tsv` on the milestone's files; (3) a skip not in `harness/coverage/skips.tsv` is red (TEST-7); (4) the full report attached to each pre-release | `evidence.yml`, `windows-shell.yml` pre-release | After H16 and H18b have measured: the first lists are written by the test author (Sonnet) and signed off by the Opus milestone reviewer |
| H20 | Check drift on every PR: compared with `main`, the test ids per layer, the vectors of every C check, C check files and corpus inputs, `covers:` ids, `core_pytests.txt`, the reviewed lists (`not_testable.txt`, `reference_only.txt`, `uncovered.tsv`, `skips.tsv`, `equivalent.tsv`, the `KNOWN_MISSES` of `harness/compare`), skips, budgets and seeds, `tools/`, the CI jobs and `all-green`'s needs. Fails when a check was removed or weakened unless the PR description has `CHECK-CHANGE: <why>`; the list goes into the job summary and the gate report | `tools/evidence/check_drift.py`, `harness.yml` job `check-drift` (in `all-green`) | Built. Tried on the last 12 merges: it flags the 3 that narrowed a check (each would have needed a `CHECK-CHANGE:` line) and nothing else |

### Work orders

Each work order below is for the evidence thread or, once the core is
done, a Sonnet test author with Opus review. Checks for them: the tool's
own output on a real CI run, and a planted weakening that must be caught.

1. **WO-E1 (H16, H17): first report from CI.** Run `evidence.yml` by
   hand after this lands; fix what the first real run shows (artifact
   layout, Mull's command line, profile merging across builds). Done when
   `report.html` of a nightly run has every section filled but model
   checking.
2. **WO-E2 (H20): drift in practice.** Watch the first PRs of other
   threads; tune what is listed only (noise) against what fails. Never
   loosen a failure rule without a planted weakening that it still
   catches.
3. **WO-E3 (H17b): model-checking numbers.** `replay.py` writes states,
   steps and per-adapter replays to `$WAYPOINT_EVIDENCE/tlc-*.json`;
   `evidence.py` reads them.
4. **WO-E4 (H19, part 1): the uncovered list.** From the first full
   report: for each outcome not reached, either a test (by the test author,
   from the reference) or an entry with its reason. Opus signs off. Then
   turn on the gate in `evidence.yml` (and on PRs that touch `core/src`:
   the C-checks coverage takes about three minutes beside `core`).
   **Done 2026-12-12:** of the 786 outcomes of the first report, five test
   authors reached 657 with new checks; the Opus reviewer rejected 7 reasons
   (checks written) and had 8 reworded; dead code removed and four small
   core fixes (test entry points rebuild on a cache error, 1.9;
   `check_cache` and the commits report out of memory; a non-JSON cached
   value is a cache error). 129 outcomes stay, each with a reviewed reason:
   lines 99.5%, branches 96.9%, MC/DC 96.6%. The gate is the `coverage`
   job of `harness.yml` on every run (in `all-green`) and a red item of
   the report.
5. **WO-E5 (H19, part 2): the equivalent-mutant list and the mutation
   gate** on the files of the current milestone, then all of `core/src`
   at M7.
6. **WO-E6 (H19, part 3): the report on pre-releases.** The Windows
   pre-release job attaches `report.html` of its commit (or links the
   nightly report of the nearest commit).

### How to read and use it

- A gate report: Actions, workflow `evidence`, the run for the commit,
  artifact `evidence-<commit>`; open `evidence/<commit>/report.html`. Red
  items are listed at the top. `python3 tools/evidence/evidence.py verify
  raw evidence/<commit>` on the unpacked artifact proves the report is
  what the raw outputs give.
- A PR that legitimately removes or narrows a check (a plant that the
  generator now finds, a test renamed, a list entry added after review)
  adds a line `CHECK-CHANGE: <why>` to its description and re-runs the
  failed jobs (`check-drift`, then `all-green`). The reason ends up in the
  gate report.
- A PR whose `coverage` job fails: run `harness/coverage/local.sh` (clang
  18+ and its profile runtime; about 3 minutes). `build/cov/uncovered.tsv`
  lists each outcome of `core/src` that no check reaches and that has no
  entry. Write a check for it (from the spec or the reference, asserting
  the behaviour, not only reaching the code); fault tools: `wp_buf_fail_after`,
  `harness/ctests/sqfail.h`, `sqhook.h`, the cache faults. Only when no
  check can reach it, add its line (columns 2-6, then a reason starting
  `assertion:`, `unreachable:`, `defensive:` or `dead:`) to
  `harness/coverage/uncovered.tsv` with a `CHECK-CHANGE:` line; the Opus
  milestone reviewer reviews new entries at the milestone. An entry that
  matches nothing any more (the code changed) fails too: fix its first
  five columns or delete it.
