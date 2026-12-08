# Waypoint C style guide

Every work order points here. Cite rules by id (for example `MEM-1`) in work
orders, reviews and commit messages.

**Source.** These rules are distilled from *Excellent C: Homeros lessons*
(Davy's write-up of building Homeros, a C17 editor, under per-PR review).
Each rule came from a real bug, a measurement or a failed check there; the
source is named under each rule as `Homeros PR n`. Rules are not invented
beyond that source. Where the source is silent, see
[Waypoint conventions](#waypoint-conventions-decided) at the end. Notes marked
**(extension)** are small, clearly-labelled additions that the lessons imply
but do not state; treat them as proposals until confirmed.

**How to use this file as a builder.**

1. Read the [quick checklist](#quick-checklist) before you write code.
2. Before you write any helper, search the codebase for one that already does
   it (`ARCH-1`).
3. When a rule and the work order disagree, stop and ask. Do not pick one.

---

## Quick checklist

Answer every line before you open a PR.

| Id | Question | Expected answer |
|----|----------|-----------------|
| ARCH-1 | Does this code repeat a mechanism that already exists? | No. Call the owner. |
| ARCH-2 | Is every line needed for the work order? Any branch that cannot happen? | Yes / none. |
| ARCH-3 | Did I start a thread? | No (unless the work order is the documented exception). |
| ARCH-4 | Can any call block the event loop (blocking read/write/connect)? | No, except the core's folder and cache calls (see ARCH-4). |
| MEM-1 | Do I hold a pointer into a buffer across a call that can grow it? | No. Offsets only. |
| MEM-2 | Does any fixed-size buffer or count cut, drop or stop silently? | No. Grow or refuse with a message. |
| MEM-3 | Is every bound tested *before* the element is read? | Yes. |
| MEM-4 | Is every number from outside parsed by the owner and range-checked before use as an index or size? | Yes. |
| MEM-5 | Is every descriptor/handle created close-on-exec? | Yes. |
| MEM-6 | Can `memcpy`/`memmove`/`memset` get a NULL pointer with length 0? | No, guarded. |
| TIME-1 | Does a retry loop read the clock more than once per timeout? Can the timeout go negative? | No / no. |
| TIME-2 | Do I rely on an event being reported again? | No. Remember it. |
| TIME-3 | Do I treat "sent" as "done"? | No. Wait for the peer's confirmation. |
| TIME-4 | Is state captured when the user is asked, not when the action runs? | Yes. |
| TIME-5 | Are two writes that must appear together sent as one? | Yes. |
| TEST-* | Does each claim in the PR have a check, and has each check been seen to fail? | Yes. |

---

## 1. Architecture

### ARCH-1. One mechanism, one owner. Never write it twice.

The copy is where the bug is. Homeros found five UTF-8 encoders (two with
opposite argument orders), two `file:line:col` parsers, two line splitters
(one silently cut at 4,096 bytes) and three "go to line" helpers. A 40-token
copy of one function lacked the original's cursor reset, and that missing line
was a crash.

- **Do:** before writing a helper, search for an existing one (by name and by
  telltale calls such as `strtol`, `- '0'`, `getenv`). If it exists, call it.
  If it almost fits, change the owner, not a copy.
- **Do:** when you find two copies, merge them into one function in a shared
  header in the same PR.
- **Don't:** paste a function and edit it. Don't add a "local" variant of a
  parser, encoder, splitter or number reader.

```c
/* Don't: a private UTF-8 encoder in the module that needs one. */
static int put_utf8(char *out, uint32_t cp) { /* ... */ }

/* Do: call the owner declared in the shared header. */
#include "utf8.h"
size_t n = utf8_encode(cp, out);
```

The harness will enforce this as a build failure (duplicate-token runs,
telltale calls outside their listed owner). A known-copies list may only
shrink. *Source: Homeros duplicate-mechanisms audit; PR 111 S3/B2; PR 66; PR 104.*

### ARCH-2. Smallest change that does the job. Delete what cannot happen.

Davy's top rule: no line that is not needed. That includes code "for a future
version". In Homeros a branch for a case the data table made impossible could
be changed to any value and every check, including an exhaustive one, still
passed. It was deleted; the exhaustive test catches the day it matters.

- **Do:** remove unreachable branches, unused parameters and speculative
  options.
- **Don't:** add configuration, hooks or cases the work order does not ask for.

*Source: Homeros PR 12 finding 2.*

### ARCH-3. One thread. Any exception needs a written contract.

The program runs a single event loop. If something truly requires another
thread (Homeros: Windows `WaitForDebugEvent` only delivers to the thread that
started debugging), the exception must be written down before code and must
have all of:

1. the thread is alive only while it is needed;
2. no memory that both sides can write;
3. queues are the only locked code;
4. the other thread wakes the main loop through the event loop, not by touching its state;
5. a build check that the thread's code and the main code do not call each other (checked in **both** directions);
6. a TLA+ model of the queues, plus tests under ThreadSanitizer.

- **Don't:** start a thread, use atomics or a mutex in a work order that does
  not name this exception.

*Source: Homeros DESIGN.md "The one exception"; PR 183 S1.*

### ARCH-4. Nothing blocks the event loop.

In a one-thread program every file descriptor must be non-blocking or owned by
a child process. One blocking clipboard write froze Homeros for 5,003 ms; the
version that forked a writer stayed under 3 ms.

- **Do:** open sockets and pipes non-blocking; hand bulk writes to a child or
  to the loop's write queue.
- **Don't:** call a blocking `write`, `read`, `connect` or `Sleep` from loop code.

*Source: Homeros Wayland A/B comparison, finding 3.*

**Exception for Waypoint: the core's folder and cache calls.** The core's
calls on the folder interface and on the SQLite cache run on the calling
thread and may block it. That covers the repair and read pass, the append
and flush of an edit, and the copies of a folder change. The rule book
needs this: user actions and read passes run one at a time, each to
completion (`SPEC.md` 0.1), and the steps of an edit run with no read pass
in between (`SPEC.md` 1.12).

- The exception is for those calls only. Shell code outside the core still
  follows ARCH-4, and the core still starts no thread (ARCH-3).
- It is not a licence for slow passes: PERF-2 and PERF-3 apply to the read
  pass, measured on a large folder.

*Source: decision for Waypoint, 2026-12-07; not from the Homeros lessons.*

### ARCH-5. Libraries in-process, when tests cover the risk.

Prefer vendored library code called in-process over a client/server split. The
cost (a library fault takes the program down) is accepted only with evidence:
a fuzz target over the library's inputs and a large comparison against a
reference. Use a separate process only where in-process is measurably worse,
for example a library that starts its own threads (which would break ARCH-3).

*Source: Homeros DESIGN.md; davy-vendor-over-ipc (measured, 1 run).*

---

## 2. Memory and input

### MEM-1. Never hold a pointer into a buffer that can be reallocated.

Store an offset and rebuild the pointer after any call that may grow the
buffer. This caused two heap use-after-frees in Homeros; the optimised build
gave the right answer by luck in 3 of 3 runs, and the tests were green because
no test grew the buffer.

```c
/* Don't: src points into pool; str_add may realloc pool->data, then copies
   from the freed block. */
const char *src = pool->data + off;
str_add(pool, src, len);

/* Do: pass offsets for data that lives in the same buffer. */
str_add_from(pool, off, len);     /* computes pool->data + off after growing */

/* Do: keep offsets in structs, not pointers. */
struct name { size_t off; size_t len; };   /* not: const char *s; */
```

- **Do:** add a test whose input is large enough to make the buffer move
  (Homeros used 8,000 names). A test that never triggers `realloc` proves
  nothing about this rule.

*Source: Homeros PR 141 A; PR 167 A.*

### MEM-2. No silent limits. Grow, or refuse with a message that names the limit.

A fixed-size buffer or a fixed maximum count silently changes the answer. In
Homeros: lines cut at 4,096 bytes, a message cut at 511 bytes in the middle of
a UTF-8 character, tags after the 16th dropped, a nesting counter that just
stopped, a `q[40]` that over-read on 39-byte names.

```c
/* Don't */
char line[4096];
snprintf(line, sizeof line, "%s", input);       /* cuts silently */

/* Do: grow */
if (!buf_reserve(&b, len + 1)) return ERR_NOMEM;
memcpy(b.data, input, len);

/* Do: or refuse, and say why */
enum { INSTANCE_NAME_MAX = 32 };                /* protocol limit */
if (len > INSTANCE_NAME_MAX) {
    report_error("instance name is %zu bytes; the limit is %d",
                 len, INSTANCE_NAME_MAX);
    return ERR_TOO_LONG;
}
```

- **Do:** when a limit is real (a protocol or OS limit), write where it comes
  from next to the constant, and enforce it with an error the user can see.
- **Don't:** truncate text. If text must be shortened for display, that is a
  display decision in the work order, not a buffer size.

*Source: Homeros duplicate-mechanisms #3; PRs 178, 203, 200, 20, 210.*

### MEM-3. Test the bound before you read the element.

Reading `s[n]` one past the end and then checking `i < n` is an over-read even
when it "works". In Homeros the extra byte sat in allocator slack, so neither
ASan nor the fuzzer saw it; only an exact-allocation build did.

```c
/* Don't */
while (s[i] != '\n' && i < n) i++;

/* Do */
while (i < n && s[i] != '\n') i++;
```

*Source: Homeros PR 200 item 6.*

### MEM-4. Every number from outside is untrusted. Parse it in one place, check its range before use.

Numbers from files, the network, other programs or the user can overflow a
type or index past an array. Homeros: an LSP `"severity":7` indexed past
`sev[4]`; `a.c:99999999999999999999` overflowed a `long`.

- **Do:** parse numbers only through the owning parser function (`ARCH-1`),
  which reports overflow instead of wrapping.
- **Do:** range-check (or clamp, where the spec says so) every external value
  before it is used as an index, a size or a count.
- **Don't:** call `strtol`, `atoi`, `sscanf("%d")` or hand-roll `c - '0'`
  outside the owner.

```c
/* Don't */
const char *name = sev_names[msg->severity];

/* Do */
unsigned s = msg->severity;
if (s >= ARRAY_LEN(sev_names)) s = SEV_UNKNOWN;
const char *name = sev_names[s];
```

*Source: Homeros PR 111 S1; PR 23 finding 4.*

### MEM-5. Close-on-exec on every descriptor, at creation.

Without it every child process inherits sockets and files (Homeros: database
sessions stayed open, with their locks, in every spawned child).

```c
/* Do: set it in the creating call, not with a later fcntl. */
int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
int f  = open(path, O_RDONLY | O_CLOEXEC);
pipe2(p, O_CLOEXEC | O_NONBLOCK);
```

**(extension)** On Windows the equivalent is a non-inheritable handle
(`bInheritHandle = FALSE`, `WSA_FLAG_NO_HANDLE_INHERIT` for sockets), passing
to a child only the handles it needs.

*Source: Homeros PR 133 finding 3.*

### MEM-6. Guard `mem*` calls against a NULL pointer with length 0.

`memmove(NULL, p, 0)` is undefined behaviour in C17 and UBSan stops on it.
It happens on empty buffers that were never allocated.

```c
if (n > 0) memmove(dst, src, n);
```

*Source: Homeros PR 133 finding 4.*

### MEM-7. Hot paths: buffers grow to the largest size, then stay.

Where a path must not allocate on every call (redraw, per-keystroke work), the
rule is "no allocation after first use": keep buffers and grow them to the
largest size seen. Libraries that allocate on first use are acceptable.

*Source: Homeros package 7 finding 1 (measured, 11 runs).*

---

## 3. Time, events and concurrency

### TIME-1. Compute a timeout once per iteration, and never let it go negative.

Reading the clock twice in a retry loop can produce a negative timeout near
the deadline, and `poll` treats a negative timeout as "wait forever".

```c
/* Don't: reads the clock in the call and again in the condition. */
while ((w = poll(&p, 1, (int)((end - now()) / 1000000))) < 0
       && errno == EINTR && now() < end)
    ;

/* Do */
for (;;) {
    int64_t left = end - now();
    if (left <= 0) { w = 0; break; }                 /* timed out */
    int ms = left / 1000000 > INT_MAX ? INT_MAX : (int)(left / 1000000);
    w = poll(&p, 1, ms);
    if (w >= 0 || errno != EINTR) break;
}
```

*Source: Homeros PR 210 finding 5 (forced schedule).*

### TIME-2. Never rely on an event being reported twice.

Some platforms report an event once. Windows reports `FD_CLOSE` once; if the
code resets the event and reads once, a close that arrived with the last data
is lost and the session hangs (15 of 18 runs on Windows, 0 of 6 under Wine).

- **Do:** record edge events in your own state (`conn->peer_closed = true`)
  and act on that state; re-arm/re-check after every read.
- **Do:** read until the call would block, not "once per wake".
- **Don't:** flush or reset in an order that clears a pending event you have
  not yet handled (Homeros lost an `FD_WRITE` this way).

*Source: Homeros PR 130 findings 1–3.*

### TIME-3. An operation is done when the peer confirms it, not when you sent it.

The Postgres cancel was closed as soon as its bytes left; the next query came
back cancelled in 35 of 60 tries. Reading until the server closed gave 0 of 40.

- **Do:** after sending a request that has a confirmation (a close, an ack, a
  reply), wait for it before you report success or reuse the resource.

*Source: Homeros PR 133 finding 2.*

### TIME-4. Capture the state when you ask the question, not when you act.

If the user confirms an action on something they saw, the action must apply
to what they saw. Take the version (or id) at the moment of the question and
make the action fail if it changed.

```c
/* Don't: reads the version when the write runs, after a refresh may have
   moved things. */
if (ask("Discard hunk?")) queue_discard(view->cursor_hunk);

/* Do */
struct hunk_ref seen = { view->repo_version, view->cursor_hunk };
if (ask("Discard hunk?")) queue_discard(seen);  /* rejected if version moved */
```

*Source: Homeros PR 29 finding 1.*

### TIME-5. Two writes that must appear together are one write.

A prompt and its status record were sent as two writes; a key typed between
them landed in the wrong place. Build the combined output, then write once.

*Source: Homeros PR 199 F5.*

### TIME-6. Model anything with timing before you write it.

Any mechanism involving the event loop, I/O readiness, saving, processes or
cross-thread queues gets a TLA+ model checked by TLC:

1. write the property first;
2. then the mechanism;
3. include at least one broken variant that must fail the check (for example,
   the two wrong orders of a reset and a read).

The code must follow the model's property literally (TIME-4 was a case where
the model was right and the code was not). Prose arguments are not enough.

*Source: Homeros PR 130; PR 29 Git.tla.*

---

## 4. Code that can be proved

### PROOF-1. Prefer comparisons over bit tricks, and indices over pointer trees.

Code meant to carry Frama-C contracts should be easy for the prover: plain
comparisons, arrays indexed by integers, a node pool addressed by index rather
than trees of pointers. Homeros could not prove a pointer-tree rope's edits
with WP. *(hypothesis in the source: an index pool "might be" provable)*

### PROOF-2. A proof is not a safety check by itself.

A proof passed 225 of 225 goals with a planted 2-byte over-read because the
memory model allowed it, and 33 "might be unsound" warnings went unread.

- **Do:** read every prover warning; plant bugs in proved code too; keep ASan
  and tests on proved code.
- **Do:** keep loop invariants well inside the prover's timeout (one at 18 of
  20 s failed on unrelated PRs).

*Source: Homeros PR 189; PR 28 item 3.*

---

## 5. Windows

Waypoint targets Windows, so these apply directly.

- **WIN-1. Test on real Windows.** Wine is a first check only. Tests that
  caught every plant under Wine missed 3 of 4 on a real Windows runner, and
  the `FD_CLOSE` bug never showed under Wine. *Source: PR 131, PR 130.*
- **WIN-2. Compile every Windows file on every check.** A Linux-only change
  must not be able to break the Windows build silently. *Source: Homeros CLAUDE.md, PR 39/47.*
- **WIN-3. `cmd.exe` does not follow the C runtime's `\"` quoting.** Pass a
  shell command line through verbatim. *Source: Homeros :make review B2.*
- **WIN-4. Child process output keeps `\r` on every line.** Strip it where
  lines are parsed. *Source: Homeros :make review B3.*
- **WIN-5. `MsgWaitForMultipleObjectsEx` waits on at most 63 handles.** Size
  the loop's watch and process limits from that, and enforce them per MEM-2.
  *Source: Homeros PR 41.*
- **WIN-6. Don't assume the case of strings the OS returns.** DirectWrite
  returned a font path in capitals and a case-sensitive match failed.
  **(extension)** compare Windows paths and names case-insensitively.
  *Source: Homeros PR 140 finding 4.*

---

## 6. Performance

- **PERF-1. Fix the algorithm, not the flags.** `-O3`, PGO, LTO and `-march`
  gave no measurable gain in 7 alternating runs; algorithm changes gave 50×
  and more. Ship one portable build. *Source: Homeros tuning thread 2026-11-17; PRs 28, 45, 141.*
- **PERF-2. Look for the square in every scan.** A loop inside a loop over the
  same input, or a per-line walk over all earlier items, is quadratic. Find it
  by timing a large input, not by reading. *Source: PR 60, 118, 120.*
- **PERF-3. Measure properly.** At least 5 alternating runs per side; report
  median and range; a gap inside the run-to-run spread is "no measurable
  difference". Measure several input shapes (a speed-up on short lines was a
  slow-down on long ones) and memory as well as time. *Source: PR 28, 60, 110.*

---

## 7. Checks and tests

These rules are for whoever writes tests and harness checks. A builder whose
work order includes tests follows them too.

- **TEST-1. Sanitizers on every test run** (ASan + UBSan; TSan only where
  threads exist, ARCH-3). *Source: PR 141, 133.*
- **TEST-2. Inputs must reach the bug shape.** Include inputs large enough to
  grow buffers (MEM-1), empty and never-allocated cases (MEM-6), maximum and
  overflowing numbers (MEM-4). *Source: PR 141, 167, 133.*
- **TEST-3. Fuzz with exactly sized buffers** so one-byte over-reads are not
  hidden in allocator slack (MEM-3). *Source: PR 200.*
- **TEST-4. Build with gcc and clang, `-Wall -Wextra -Werror`.** Two compilers
  see different code. Build fuzzers and plants with both too. *Source: PR 178, 199, 101.*
- **TEST-5. A check you have never seen fail proves nothing.** Every check has
  planted bugs that must make it fail. Each plant must apply exactly once
  (after a refactor its anchor text may be gone). The plant harness must detect
  a real test failure, not grep a log for "error" or "FAIL". *Source: PR 39, 182.*
- **TEST-6. One check per contract clause.** Compare everything the spec
  promises (return values, error states, positions), not only the visible
  output. *Source: PR 20 item 9.*
- **TEST-7. A harness error is always red.** It is never counted as a known
  difference or a pass. Crashes never count as known differences. *Source: PR 34, 110.*
- **TEST-8. Time tests by ratio on the same runner, never absolute bounds.**
  Compare the slow case against a small case of the same shape, keep the least
  of 5 tries, and leave headroom under the bound. *Source: PR 127, 143, 174.*
- **TEST-9. Don't wait for a rare case; force it.** Use a fixed case, a
  forced schedule or a mutex, not `Sleep` and hope. *Source: PR 193, 123, 210.*
- **TEST-10. Read the whole output you wait for.** A "flaky" test read only
  the first 4,095 bytes of its input. *Source: PR 211.*
- **TEST-11. New random-test phases go last**, so existing phases keep the
  same random sequence; give rare catches a fixed case. *Source: PR 116.*
- **TEST-12. The container is not CI.** Containers run as root; CI does not.
  Start long runs with `setsid`, not `nohup` (which ignores SIGHUP in the
  child). *Source: PR 16, 194.*
- **TEST-13. Never weaken a check to get green.** *Source: Homeros evidence section.*

## 8. Evidence in PRs and reviews

Tag every claim in a PR description or review:

- **measured** with its run count ("measured, 11 runs"),
- **proved** (by which tool), or
- **hypothesis**.

Reproduce a finding by running it before reporting it. "Something is only
better after you have accumulated a lot of definite proof" (Davy).

---

## Waypoint conventions (decided)

The Homeros lessons are about bugs and checks; they say nothing about the
points below. These were decided for Waypoint on 2026-12-07 (decisions
D1 to D12 of `docs/PLAN.md`) and are not from the lessons. Ids `CONV-n`.

- **CONV-1. Language and compilers.** C11, no extensions. Built with gcc,
  clang, MSVC and the Android NDK's clang. Warnings: `-Wall -Wextra
  -Wpedantic -Werror`, and on the core also `-Wconversion
  -Wsign-conversion`; MSVC `/W4 /WX`.
- **CONV-2. Naming.** Public names start with `wp_`; functions and types are
  lower snake case; constants, enum values and macros are `WP_UPPER`. No
  `_t` suffix (POSIX reserves it). Internal functions are
  `wp_<module>_<verb>` (`wp_json_parse`), where `<module>` is the file
  name; a module whose one function is named after it may use
  `wp_<module>` alone (`wp_crc32`, `wp_key`). One file pair per module:
  `core/src/<module>.c` and `<module>.h`. Byte strings of any content
  are `uint8_t`; fixed-size NUL-terminated ASCII texts (ids, days, the
  `d` of a stamp) and paths and names passed to the host are `char`.
  (Settled for M2, `docs/PLAN.md` "M2 decomposition".)
- **CONV-3. Formatting.** Whatever the checked-in `.clang-format` produces:
  4 spaces, a function's opening brace on its own line, other braces on
  the same line, 100 columns. CI fails on any difference; formatting is
  never a review comment.
- **CONV-4. Errors.** A function that can fail returns a status; results
  come back through out-parameters, which are left untouched on failure.
  The public API returns `wp_status`; inside the core one `wp_err` enum
  (`WP_ERR_OK`, `WP_ERR_NO_MEMORY`, `WP_ERR_FOLDER`, `WP_ERR_CACHE`).
  Invalid input is not an error: a validator returns OK and sets
  `bool *valid`. Parameter order: a `wp_buf` the function appends to
  comes first (it is the object written to, as in `wp_buf_append`); then
  the inputs (an arena after them); then every other out-parameter,
  last.
- **CONV-5. Ownership.** Every type that holds memory has an init and a
  free (`wp_x_init`, `wp_x_free`); free accepts NULL. A function that holds
  more than one resource releases them at one `done:` label reached by
  `goto`. Growth goes only through the core's buffer and arena (ARCH-1);
  across a call that can grow a buffer, keep offsets (MEM-1). Text the core
  returns to a shell lives in a per-call arena and is valid until the next
  call on the same core.
- **CONV-6. Integer types.** `size_t` for sizes, counts and indices;
  `int64_t` for times and the `l` and `c` of a stamp; `int` for minutes,
  times of day and parts; `uint8_t` for bytes; `uint32_t` for CRC-32. No
  unsigned type for a quantity that is subtracted (free = budget - load
  goes negative).
- **CONV-7. Headers.** Include guards `WP_<MODULE>_H`. A `.c` file includes
  its own header first, then the C library, then third-party headers, then
  other core headers. Every header compiles on its own.
- **CONV-8. `const`, `static`, `assert`.** `const` on every pointer that is
  not written through; every function that is not in a header is `static`.
  `WP_ASSERT` stays on in release builds and aborts: the log design makes a
  crash lose nothing applied (SPEC 1.8), while running on after a broken
  invariant can write a wrong line that syncs to every device. Never
  assert on outside input (MEM-4).
- **CONV-9. Logging.** None in the core; it has no I/O of its own (HARNESS
  layer 1). Tests observe it through `waypoint_test.h`. Shells log as their
  platform does.
- **CONV-10. Android.** The core is compiled unchanged by the NDK. JNI glue
  lives in the Android shell, in one thin C file that follows this guide.
- **CONV-11. Text into the core.** Shells pass text as WTF-8 (UTF-8 that may
  also encode lone surrogates), so SPEC 0.3's "an unpaired surrogate is
  dropped" happens in the core, the same on both platforms. The Windows
  shell converts UTF-16 with a lossless WTF-8 encoder; Android's JNI gives
  a character past U+FFFF as two 3-byte surrogates. The core joins a high
  surrogate directly followed by a low one into that character, drops
  every other surrogate, and drops any byte that is not part of a valid
  sequence.
- **CONV-12. The core thread (ARCH-3 exception for the shells).** In each
  app the core runs on one dedicated thread; the UI thread posts user
  actions to it and draws the last `wp_screen` it sent back. Reason: the
  core's folder and cache calls may block (ARCH-4 exception), Android
  forbids disk I/O on the main thread, and a slow synced folder must not
  freeze a window. The core itself stays single-threaded. Of ARCH-3's
  contract, items 2 to 6 hold as written (the two threads share nothing
  but two queues; a TLA+ model of the queues and ThreadSanitizer tests come
  with the first shell work order). Item 1 does not: the core thread lives
  as long as the app.

Still open, decided when the work reaches it: code signing of Windows
builds; storage and sync are not a gap any more (`SPEC.md` section 1).
