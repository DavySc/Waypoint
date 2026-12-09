#!/usr/bin/env python3
"""Write docs/workorders/WO-*.md from the table below and spec/SPEC.md.

    python3 tools/workorders/gen.py [SPEC.md]

Rerun after the rule book changes: the spec excerpts are pulled from it
verbatim, so a work order never carries an outdated rule.  The template
is section 4.1 of docs/PLAN.md.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
from spec_excerpt import excerpt  # noqa: E402

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

CONVENTIONS = """Conventions (docs/STYLE.md CONV-1 to CONV-12, the same in every work order):
C11, no extensions; gcc, clang, MSVC, NDK clang; -Wall -Wextra -Wpedantic
-Werror -Wconversion -Wsign-conversion. Names wp_<module>_<verb> (<module>
is the file name; wp_<module> alone for a module's one function, as
wp_crc32), types lower snake case without _t, constants WP_UPPER.
clang-format decides layout. A function that can fail returns wp_err
(WP_ERR_OK, WP_ERR_NO_MEMORY, ...) and leaves its out-parameters untouched
on failure; invalid input is not an error, it sets bool *valid. Parameter
order: a wp_buf the function appends to comes first; then the inputs;
then every other out-parameter, last. Memory grows only
through wp_buf and wp_arena (core/src/buf.h); keep offsets, not pointers,
across a call that can grow a buffer. size_t for sizes and indices,
int64_t for times and stamps, int for minutes, uint8_t for bytes.
const on every pointer not written through; static on every function not
in the header. WP_ASSERT only for programmer errors, never for input.
No file, clock, random or platform call anywhere (a build check fails)."""

STYLE_LINES = {
    "ARCH-1": "One mechanism, one owner: call the module that already does it; never write a second one.",
    "ARCH-2": "Smallest change that does the job; no branch that cannot happen.",
    "MEM-1": "Never hold a pointer into a buffer across a call that can grow it; keep offsets.",
    "MEM-2": "No silent limits: grow, or refuse with an error that names the limit.",
    "MEM-3": "Test the bound before you read the element.",
    "MEM-4": "Every number from outside is untrusted: parse it in one place, range-check before use.",
    "MEM-6": "Guard memcpy/memmove/memset against a NULL pointer with length 0.",
    "MEM-7": "Hot paths: buffers grow to the largest size, then stay.",
    "PERF-2": "Look for the square in every scan; no loop over all earlier items per item.",
    "PROOF-1": "Prefer comparisons over bit tricks, indices over pointer trees.",
    "ARCH-3": "One thread: start none, use no atomics or mutex.",
    "ARCH-4": "The core's folder and cache calls may block; nothing else in the core waits.",
    "TIME-2": "Never rely on an event being reported twice: remember it in your own state.",
    "TIME-5": "Two writes that must appear together are one write (a line is one append call).",
    "CONV-5": "Init/free pairs, free accepts NULL; one done: label when holding more than one resource.",
    "TEST-13": "Never weaken a check to get green.",
}

WO = []


def wo(**k):
    WO.append(k)


wo(id="WO-1.01", title="CRC-32", builder="haiku", deps=[],
   files=["core/src/crc32.c", "core/src/crc32.h"],
   goal="CRC-32 (IEEE 802.3, the zlib one) over bytes, in one call or in pieces.",
   iface="""uint32_t wp_crc32(const uint8_t *data, size_t len);
/* Continue a CRC: wp_crc32_update(wp_crc32(a), b) == wp_crc32(a + b).
   `crc` 0 starts a new one; the CRC of no bytes is 0 (SPEC 1.7). */
uint32_t wp_crc32_update(uint32_t crc, const uint8_t *data, size_t len);""",
   spec=["1.3"], reqs=[
       "(1.3 a) Polynomial 0xEDB88320, reflected, initial value 0xFFFFFFFF and final xor 0xFFFFFFFF, as zlib's crc32().",
       "(1.7) The CRC of no bytes is 0; `data` may be NULL when `len` is 0.",
       "Table-driven, one 256-entry table as a `static const` array written out in the source (no init call, no global state that changes).",
       "Incremental and one-shot results are equal for every split point.",
   ], notin="Hex formatting and parsing of the 8 digits (WO-1.09, WO-1.10).",
   style=["MEM-6", "ARCH-2"],
   checks="harness/vectors crc32.tsv: \"123456789\" -> cbf43926, the empty string -> 0, and 2,000 random byte strings from the reference (zlib.crc32); every split point of 50 of them. Covers 1.3, 1.7.",
   traps="The rule book's 'CRC-32 of no bytes is 0' is the normal zlib result; do not special-case it in a way that breaks wp_crc32_update(0, ...).")

wo(id="WO-1.02", title="Growable buffer and arena", builder="sonnet", deps=[],
   files=["core/src/buf.c", "core/src/buf.h", "core/src/err.h"],
   goal="The one owner of growing memory in the core: a byte buffer, an arena for per-call results, a span type, and the internal error enum.",
   iface="""/* err.h */
typedef enum wp_err { WP_ERR_OK = 0, WP_ERR_NO_MEMORY, WP_ERR_FOLDER, WP_ERR_CACHE } wp_err;
#define WP_ASSERT(cond) /* aborts with file and line when cond is false, in every build */

/* buf.h */
typedef struct wp_span { size_t off, len; } wp_span;

typedef struct wp_buf { uint8_t *data; size_t len, cap; } wp_buf;
void   wp_buf_init(wp_buf *b);                     /* empty, no allocation */
void   wp_buf_free(wp_buf *b);                     /* accepts an initialised empty buffer */
void   wp_buf_clear(wp_buf *b);                    /* len = 0, keeps cap (MEM-7) */
wp_err wp_buf_reserve(wp_buf *b, size_t extra);    /* cap >= len + extra */
wp_err wp_buf_append(wp_buf *b, const void *data, size_t len);
wp_err wp_buf_append_byte(wp_buf *b, uint8_t byte);
wp_err wp_buf_append_str(wp_buf *b, const char *s);  /* without the NUL */
wp_err wp_buf_terminate(wp_buf *b);                /* writes a NUL after len, len unchanged */

typedef struct wp_arena wp_arena;                  /* defined in buf.c */
wp_err wp_arena_new(wp_arena **a);
void   wp_arena_free(wp_arena *a);                 /* accepts NULL */
void   wp_arena_reset(wp_arena *a);                /* frees nothing; reuses its blocks */
/* Memory aligned for any type, valid until reset or free. size 0 gives a
   valid non-NULL pointer.  NULL only on out of memory. */
void  *wp_arena_alloc(wp_arena *a, size_t size);

/* Allocation hook for tests: the n-th allocation from now fails. */
void   wp_buf_fail_after(long n);                  /* -1: never (default) */""",
   spec=[], reqs=[
       "(MEM-2) Growth doubles; a size computation that would overflow size_t returns WP_ERR_NO_MEMORY, never wraps.",
       "(MEM-6) Appending 0 bytes from NULL is allowed and does nothing.",
       "(CONV-4) On WP_ERR_NO_MEMORY the buffer is unchanged: same data, len and cap.",
       "(MEM-7) wp_buf_clear and wp_arena_reset keep memory for reuse.",
       "All allocation in the core goes through malloc/realloc/free called from buf.c only, behind the fail hook.",
       "The arena hands out memory in blocks; a request larger than a block gets a block of its own.",
   ], notin="Any text or UTF-8 handling.",
   style=["MEM-1", "MEM-2", "MEM-6", "MEM-7", "ARCH-1"],
   checks="tests/buf_test.c (written by the test author): growth across 0..1 MiB under ASan, every allocation made to fail once in turn, size overflow, zero-length and NULL cases, arena alignment for max_align_t. Mull on buf.c.",
   traps="realloc(p, 0) is implementation-defined: never call it. A failed realloc leaves the old block valid: keep it.")

wo(id="WO-1.03", title="UTF-8 decode and validate", builder="haiku", deps=["WO-1.02"],
   files=["core/src/utf8.c", "core/src/utf8.h"],
   goal="Decode and validate UTF-8 strictly: scalar values only.",
   iface="""/* Decode one code point at the start of `s` (`len` > 0).  Returns the
   number of bytes it takes, 1 to 4, or 0 when the bytes there are not a
   valid UTF-8 encoding of a Unicode scalar value. */
size_t wp_utf8_decode(const uint8_t *s, size_t len, uint32_t *cp);
/* True when all of `s` is valid UTF-8 of scalar values. */
bool   wp_utf8_valid(const uint8_t *s, size_t len);
/* Encode a scalar value; returns 1 to 4. */
size_t wp_utf8_encode(uint32_t cp, uint8_t out[4]);
/* Like wp_utf8_decode, but also accepts the 3-byte encodings of
   U+D800..U+DFFF (WTF-8, CONV-11); returns them as is. */
size_t wp_wtf8_decode(const uint8_t *s, size_t len, uint32_t *cp);""",
   spec=["1.3", "0.3"], reqs=[
       "(1.3 b) Reject overlong forms, surrogates U+D800..U+DFFF (except in wp_wtf8_decode), values above U+10FFFF, stray continuation bytes, truncated sequences and the bytes C0, C1, F5..FF.",
       "(MEM-3) Never read s[i] before checking i < len; a sequence cut by the end of the buffer is invalid.",
       "wp_utf8_encode asserts on a surrogate or a value above U+10FFFF (a programmer error).",
       "No BOM handling here: whether a BOM is allowed is decided by the callers (1.3 b).",
   ], notin="Turning invalid input into something valid (WO-1.04).",
   style=["MEM-3", "PROOF-1", "ARCH-2"],
   checks="harness/vectors utf8.tsv from the reference (Python's strict 'utf-8' codec and 'surrogatepass' for WTF-8): every 1- to 4-byte prefix class, all of Markus Kuhn's UTF-8 stress test. fuzz/utf8.c compares wp_utf8_valid with a byte-at-a-time decode loop. Covers 1.3, 0.3.",
   traps="E0 80..9F and F0 80..8F start overlong forms; ED A0..BF starts a surrogate; F4 90.. is above U+10FFFF.")

wo(id="WO-1.04", title="Clean typed text", builder="haiku", deps=["WO-1.03"],
   files=["core/src/input.c", "core/src/input.h"],
   goal="Turn text that a shell passes in (WTF-8, CONV-11) into the text the rule book works on.",
   iface="""/* Append to `out` the cleaned text (0.3): surrogate pairs joined, lone
   surrogates and invalid bytes dropped, code points below U+0020 and U+007F..U+009F replaced by
   U+0020.  The result is valid UTF-8. */
wp_err wp_input_clean(const uint8_t *in, size_t len, wp_buf *out);""",
   spec=["0.3"], reqs=[
       "(0.3) Text is first turned into a sequence of Unicode scalar values: a high surrogate directly followed by a low surrogate, each in its own 3-byte form (as Android's JNI sends a character past U+FFFF), is that character; every other surrogate is dropped.",
       "(CONV-11) A byte that does not start a valid WTF-8 sequence is dropped, and decoding resumes at the next byte.",
       "(0.3) Then every code point below U+0020 and U+007F..U+009F, line breaks and tabs included, becomes U+0020.",
       "On WP_ERR_NO_MEMORY `out` keeps its old length (truncate back).",
   ], notin="Trimming or cutting (3.1, WO-1.05).",
   style=["ARCH-1", "MEM-3"],
   checks="harness/ctests/input_test.c with vectors input.tsv from harness/reference (items.entered_text), including surrogate pairs in 3-byte forms, lone high and low surrogates, invalid bytes in the middle, NUL, tab, CR, U+0085. Fuzz: the output is always valid UTF-8 and never longer than the input. Covers 0.3.",
   traps="U+0085 (NEL, C2 85) and U+009F are in the replaced range; U+00A0 is not.")

wo(id="WO-1.05", title="White space and clean a title", builder="haiku", deps=["WO-1.03", "H3"],
   files=["core/src/title.c", "core/src/title.h"],
   goal="Clean a title by 3.1, using the White_Space table that the harness generates (H3).",
   iface="""/* Given by H3, generated from PropList.txt: */
bool wp_unicode_is_white_space(uint32_t cp);

/* Append the cleaned title (3.1) of valid UTF-8 `in` to `out`; it may be
   empty. */
wp_err wp_title_clean(const uint8_t *in, size_t len, wp_buf *out);""",
   spec=["0.5", "3.1"], reqs=[
       "(0.5) White space is exactly wp_unicode_is_white_space.",
       "(3.1) Remove white space at both ends; if more than 200 characters (code points) remain, keep the first 200 and remove white space at the end again.",
       "Counting is in code points, not bytes.",
   ], notin="Deciding what to do with an empty title (callers, 3.2 and 3.3).",
   style=["ARCH-1", "MEM-3"],
   checks="harness/vectors title.tsv from the reference: lengths 199, 200, 201 with and without white space at the cut, every White_Space code point at each end, U+200B (not white space). Covers 0.5, 3.1.",
   traps="U+200B ZERO WIDTH SPACE and U+FEFF are not White_Space; U+0085, U+00A0, U+1680, U+3000 are.")

wo(id="WO-1.06", title="JSON parser", builder="sonnet", deps=["WO-1.02", "WO-1.03"],
   files=["core/src/json.c", "core/src/json.h"],
   goal="A strict RFC 8259 parser that keeps each value's bytes as they appear and the text of each number.",
   iface="""typedef enum wp_json_kind {
    WP_JSON_NULL, WP_JSON_FALSE, WP_JSON_TRUE, WP_JSON_NUMBER,
    WP_JSON_STRING, WP_JSON_ARRAY, WP_JSON_OBJECT
} wp_json_kind;

#define WP_JSON_NONE SIZE_MAX

typedef struct wp_json_node {
    wp_json_kind kind;
    wp_span raw;         /* the value's bytes in the input, as they appear */
    wp_span text;        /* STRING: decoded UTF-8 in doc->strings;
                            NUMBER: same as raw */
    size_t first;        /* ARRAY: first element; OBJECT: first member
                            name (a STRING node, whose next is its value);
                            else WP_JSON_NONE */
    size_t next;         /* next element, or next name after a value */
    size_t count;        /* ARRAY: elements; OBJECT: members */
} wp_json_node;

typedef struct wp_json_doc {
    const uint8_t *input;
    wp_json_node *nodes; size_t node_count;  /* node 0 is the root */
    const uint8_t *strings;                   /* decoded strings */
} wp_json_doc;

/* Parse all of `in` as one JSON text.  *valid is false when it is not a
   JSON text by RFC 8259 with the extra rules below; the doc is then
   unspecified.  Nodes and strings live in `arena`. */
wp_err wp_json_parse(const uint8_t *in, size_t len, wp_arena *arena,
                     bool *valid, wp_json_doc *doc);""",
   spec=["0.6", "1.3"], reqs=[
       "(1.3 b) The RFC 8259 grammar exactly: no comments, trailing commas, single quotes, NaN, leading '+', leading zeros, hex numbers, unescaped control characters in strings; white space only space, tab, LF, CR; nothing after the value but white space.",
       "(1.3 b) Input must be valid UTF-8 (wp_utf8_valid) and must not start with EF BB BF.",
       "(1.3 b2) A \\u escape for a surrogate is allowed only as a high surrogate directly followed by a \\u low surrogate; the pair decodes to one code point.",
       "(1.3 c) No object has two members with the same decoded name. Detect duplicates without a quadratic scan (PERF-2): sort the members' name spans, then compare neighbours.",
       "(MEM-2) No nesting limit and no recursion: an explicit stack in the arena. A depth of 100,000 must parse.",
       "Numbers are not converted; their text is kept (0.6). Callers decide what they need.",
   ], notin="Equality (WO-1.07), writing (WO-1.08), anything about lines (WO-1.09).",
   style=["MEM-1", "MEM-2", "MEM-3", "PERF-2", "ARCH-1"],
   checks="JSONTestSuite y_/n_ cases (i_ cases fixed by these rules: lone surrogate escapes invalid, BOM invalid); harness/vectors json.tsv from the reference's parser on generated documents (raw spans and decoded strings compared); fuzz/json.c with exactly sized buffers (TEST-3), 10 minutes in CI; 100,000-deep arrays. Covers 0.6, 1.3.",
   traps="Node pointers move when the node array grows: refer to nodes by index (MEM-1). \"\\u0000\" is a valid string that decodes to a NUL byte: decoded strings are spans, not C strings.")

wo(id="WO-1.07", title="JSON equality", builder="haiku", deps=["WO-1.06"],
   files=["core/src/json_equal.c", "core/src/json_equal.h"],
   goal="Equality of two JSON values by 0.6.",
   iface="""/* *equal says whether the two values are equal by 0.6.  The
   comparison needs memory (CONV-4): WP_ERR_NO_MEMORY leaves *equal
   unspecified. */
wp_err wp_json_equal(const wp_json_doc *a, size_t node_a,
                     const wp_json_doc *b, size_t node_b, bool *equal);""",
   spec=["0.6"], reqs=[
       "(0.6) Numbers are equal only when written with exactly the same characters (1 and 1.0 differ).",
       "(0.6) Strings compare by decoded code points; objects by the same set of member names with equal values, in any order.",
       "Object comparison is not quadratic: sort both member lists by decoded name.",
       "Iterative or bounded recursion only: equality of two 100,000-deep arrays must not overflow the stack.",
   ], notin="Byte comparison of value texts (1.5 uses raw bytes, WO-1.11).",
   style=["PERF-2", "MEM-2"],
   checks="harness/vectors json_equal.tsv from the reference `equal`: numbers, strings with escapes, member order, nested mixtures. Covers 0.6.",
   traps="\"a\" and \"\\u0061\" are equal strings; 0 and -0 are different texts (and -0 is not an integer anyway).")

wo(id="WO-1.08", title="JSON writer", builder="haiku", deps=["WO-1.02", "WO-1.06"],
   files=["core/src/json_write.c", "core/src/json_write.h"],
   goal="Write JSON in the one form 1.12 step 4 fixes.",
   iface="""wp_err wp_json_write_string(wp_buf *out, const uint8_t *s, size_t len); /* valid UTF-8 */
wp_err wp_json_write_int(wp_buf *out, int64_t v);
/* A parsed value, in the form of 1.12 step 4: no white space, strings
   re-escaped, numbers as their text.  An object whose member names are
   exactly those of an object value of section 2 (place: day, part, start,
   at; seg: task, by, start, end; run: task, start) gets its members in
   that order, at any depth; any other object keeps the document's order. */
wp_err wp_json_write_node(wp_buf *out, const wp_json_doc *doc, size_t node);""",
   spec=["1.12#4", "0.6"], reqs=[
       '(1.12 step 4) Strings as raw UTF-8. Escape only `"` as `\\"`, `\\` as `\\\\`, and code points below U+0020 as `\\u00XX` with lowercase hex. No short forms such as `\\n`, `\\t` or `\\/`.',
       "(0.6) Integers in plain decimal, '-' for negatives, no leading zeros.",
       "No white space between tokens.",
       "Iterative over the node tree (no recursion), as in WO-1.06.",
       "(1.12 step 4) Object values of section 2 are written with their members in the order section 2 lists them, whatever order they were read in (Undo writes back a value read from a line).",
   ], notin="Choosing which writes go into a line (1.12 steps 1 and 3).",
   style=["ARCH-1", "MEM-2"],
   checks="harness/ctests/json_write_test.c with vectors json_write.tsv: byte-for-byte against the reference writer (line.value_text), including place, seg and run objects read in other member orders; strings and integers through the two direct writers. Covers 1.12.",
   traps="U+007F and U+2028 are not escaped. A NUL inside a decoded string is written as \\u0000.")

wo(id="WO-1.09", title="Parse one line into an edit", builder="haiku", deps=["WO-1.01", "WO-1.06"],
   files=["core/src/line.c", "core/src/line.h"],
   goal="Decide whether one line of a log is valid (1.3) and, if it is, give the edit it holds (1.4).",
   iface="""typedef struct wp_stamp { int64_t l, c; char d[17]; } wp_stamp;  /* d: 16 hex + NUL */

typedef struct wp_write {
    size_t item, field, value;   /* nodes of edit->doc: item and field are STRING nodes */
} wp_write;

typedef struct wp_edit {
    wp_stamp stamp;
    wp_json_doc doc;             /* the parsed J */
    wp_write *writes;            /* in the order of the line */
    size_t write_count;
} wp_edit;

/* `line` is the bytes up to and including its '\\n'.  On WP_ERR_OK,
   *valid says whether the line is valid; if it is, *edit is filled and
   its memory lives in `arena`.  WP_ERR_NO_MEMORY: nothing is filled. */
wp_err wp_line_parse(const uint8_t *line, size_t len, wp_arena *arena,
                     bool *valid, wp_edit *edit);""",
   spec=["1.3", "1.4", "0.6"], reqs=[
       "(1.3) A line without a final '\\n' is invalid. A '\\n' before the last byte is a caller error: assert.",
       "(1.3) The first 8 bytes are lowercase hex digits, byte 9 is a space. Upper case hex is invalid.",
       "(1.3 a) wp_crc32 of J equals the 8 hex digits.",
       "(1.3 b, b2, c) J parses with wp_json_parse; not valid there means not valid here. Only WP_ERR_NO_MEMORY is passed on.",
       "(1.3 d) J is an object with members l, c, d, w; other members are ignored.",
       "(1.3 e, MEM-4) l and c are integers by 0.6 with 0 <= value < 2^53: decide from the number's text (no '-', no '.', 'e' or 'E', no leading zero, at most 16 digits, then compare with 9007199254740992), never by converting a longer text.",
       "(1.3 f) d is a string whose decoded value is exactly 16 lowercase hex digits.",
       "(1.3 g) w is a non-empty array of arrays of exactly three entries; item and field are strings; no two elements have the same decoded (item, field). Detect repeats by sorting, not pairwise (PERF-2).",
   ], notin="Applying the edit (1.5). Whether values are allowed for their field (1.6, WO-1.16): any JSON value is accepted here.",
   style=["MEM-3", "MEM-4", "MEM-6", "PERF-2", "ARCH-1"],
   checks="harness/vectors line.tsv, about 40,000 lines from harness/reference/line.py: generated valid lines, each then broken one rule at a time. fuzz/line_parse.c, 10 minutes in CI with exactly sized buffers. Mull on line.c: no surviving mutant. Covers 1.3, 1.4.",
   traps="\"\\u0064\" is a valid spelling of the member name d. A correct CRC over JSON with a trailing comma is still invalid. 9007199254740991 is allowed, 9007199254740992 is not.")

wo(id="WO-1.10", title="Build one line", builder="haiku", deps=["WO-1.01", "WO-1.08", "WO-1.09"],
   files=["core/src/line_build.c", "core/src/line_build.h"],
   goal="Build the bytes of one line from a stamp and writes (1.12 step 4).",
   iface="""typedef struct wp_out_write {
    const uint8_t *item;  size_t item_len;   /* valid UTF-8 */
    const uint8_t *field; size_t field_len;  /* valid UTF-8 */
    const uint8_t *value; size_t value_len;  /* canonical JSON, by wp_json_write_* */
} wp_out_write;

/* Append the line, including its final '\\n', to `out`. */
wp_err wp_line_build(wp_buf *out, const wp_stamp *stamp,
                     const wp_out_write *writes, size_t count);""",
   spec=["1.3", "1.12#4"], reqs=[
       "(1.12 step 4) J is {\"l\":L,\"c\":C,\"d\":\"D\",\"w\":[[item,field,value],...]} with no white space, writes in the given order.",
       "(1.3) The line is 8 lowercase hex digits of wp_crc32(J), a space, J, '\\n'.",
       "count >= 1, l and c below 2^53, d 16 lowercase hex: asserted (the caller checks, 1.12 step 3).",
       "Value bytes are copied as given; they are not re-parsed.",
   ], notin="Choosing the stamp (1.12 step 3), dropping writes (1.12 step 1).",
   style=["ARCH-1"],
   checks="Round trip: wp_line_parse(wp_line_build(x)) is valid and gives x. Byte-for-byte against the reference's write_line on 5,000 generated edits. Covers 1.3, 1.12.",
   traps="Write the hex digits of the CRC in lowercase, zero-padded to 8.")

wo(id="WO-1.11", title="Compare stamps and entries", builder="haiku", deps=["WO-1.09"],
   files=["core/src/stamp.c", "core/src/stamp.h"],
   goal="The order of 1.5: which of two (stamp, value) pairs wins.",
   iface="""/* <0, 0, >0 as a is less than, equal to, greater than b, by l, then c,
   then d as strings. */
int wp_stamp_cmp(const wp_stamp *a, const wp_stamp *b);
/* As wp_stamp_cmp, then by the bytes of the values' JSON text as it
   appeared in the line; a byte string that is a prefix of another is the
   smaller (0.5). */
int wp_entry_cmp(const wp_stamp *a, const uint8_t *va, size_t va_len,
                 const wp_stamp *b, const uint8_t *vb, size_t vb_len);""",
   spec=["1.5", "0.5"], reqs=[
       "(1.5) Compare l, then c, then d, then value bytes, as unsigned bytes.",
       "(0.5) A prefix is smaller.",
       "(MEM-6) Empty values and NULL pointers with length 0 are allowed.",
   ], notin="Storing anything (M2).",
   style=["MEM-6", "PROOF-1"],
   checks="harness/vectors stamp.tsv from the reference merge: equal stamps with different values, prefix values, bytes above 0x7F. Covers 1.5.",
   traps="memcmp with length 0 and a NULL pointer is undefined behaviour (MEM-6).")

wo(id="WO-1.12", title="Days", builder="haiku", deps=["WO-1.02"],
   files=["core/src/day.c", "core/src/day.h"],
   goal="Calendar days: validity, today's clamping, weekday, next and previous day, their texts.",
   iface="""typedef struct wp_date { int year, month, day; } wp_date;

/* A day by section 2: 10 bytes YYYY-MM-DD naming a real Gregorian date,
   year 1970..9999. */
bool wp_day_parse(const uint8_t *s, size_t len, wp_date *out);
void wp_day_format(wp_date d, char out[11]);        /* "YYYY-MM-DD" + NUL */
/* Today from the device's local date (0.1): before 1970-01-01 gives
   1970-01-01, after 9999-12-31 gives 9999-12-31.  The input may be any
   ints, also an impossible date (MEM-4): month and day out of range clamp
   to the nearest real date of that month. */
wp_date wp_day_today(int year, int month, int day);
int  wp_day_weekday(wp_date d);                     /* 0 Monday .. 6 Sunday */
bool wp_day_next(wp_date d, wp_date *out);          /* false on 9999-12-31 */
bool wp_day_prev(wp_date d, wp_date *out);          /* false on 1970-01-01 */
int  wp_day_compare(wp_date a, wp_date b);
const char *wp_day_weekday_name(int weekday);       /* "Monday".."Sunday" */
/* "7 December 2026" (10.2). */
wp_err wp_day_long_text(wp_buf *out, wp_date d);""",
   spec=["0.1", "@In this section", "10.2"], reqs=[
       "(2) Leap years by the Gregorian rule; 2026-02-30 and 1900-02-29-style dates are not days; year 1969 and 10000 are not days.",
       "(2) Exactly 10 bytes, digits and '-' only at the right places; '+', spaces, signs rejected.",
       "(0.1) Weekday and next day are plain calendar arithmetic.",
       "(10.2) Day of month without a leading zero, English month name, 4-digit year.",
       "(MEM-4) wp_day_today never overflows for INT_MIN or INT_MAX inputs.",
   ], notin="Reading the clock or the device's date (the host interface, M2).",
   style=["MEM-4", "PROOF-1"],
   checks="Exhaustive: every day 1970-01-01..9999-12-31 (2.9 million) against Python datetime, for parse, format, weekday, next, prev and long text. harness/vectors day.tsv for invalid strings. Covers 0.1, 2.1, 10.2.",
   traps="Do not use time_t, mktime or any C library date function: they depend on the platform and the time zone.")

wo(id="WO-1.13", title="Text formats", builder="haiku", deps=["WO-1.02"],
   files=["core/src/fmt.c", "core/src/fmt.h"],
   goal="The number texts of the rule book.",
   iface="""wp_err wp_fmt_minutes(wp_buf *out, int minutes);   /* 0.4, minutes >= 0 */
wp_err wp_fmt_time_of_day(wp_buf *out, int t);     /* 10.7: "09:30", 0 <= t <= 1439 */
/* 10.4: "M:SS" from milliseconds >= 0: whole minutes, colon, two-digit
   seconds, seconds rounded down. */
wp_err wp_fmt_timer(wp_buf *out, int64_t ms);
wp_err wp_fmt_damaged(wp_buf *out, int64_t n);     /* 1.9, n >= 1 */""",
   spec=["0.4", "1.9", "10.4"], reqs=[
       "(0.4) Under 60: \"<m> min\"; a multiple of 60: \"<h> h\"; otherwise \"<h> h <m>\".",
       "(10.7) HH:MM, 24-hour, two digits each.",
       "(10.4) Minutes have no upper limit: up to 2^53 ms must format correctly.",
       "(1.9) \"1 damaged line skipped\", otherwise \"N damaged lines skipped\".",
       "No printf family with locale-dependent behaviour; write digits directly.",
   ], notin="Choosing which text a card shows (M5, M6).",
   style=["ARCH-1", "MEM-4"],
   checks="Exhaustive over 0..1440 minutes and 0..1439 times of day against the reference; timer at 0, 59999, 60000, 2^53-1 ms. Covers 0.4, 1.9, 10.4, 10.7.",
   traps="60 is \"1 h\", 61 is \"1 h 1\" (no \"min\"), 0 is \"0 min\".")

wo(id="WO-1.14", title="Number field filter", builder="haiku", deps=["WO-1.03"],
   files=["core/src/numfield.c", "core/src/numfield.h"],
   goal="The content of a number field after a change (0.7, first paragraph).",
   iface="""/* `in` is what an ordinary text field would now hold (valid UTF-8).
   Writes the filtered content, 0 to 4 ASCII digits and a NUL. */
void wp_numfield_filter(const uint8_t *in, size_t len, char out[5]);
/* The field's value; false when the content is empty. */
bool wp_numfield_value(const char content[5], int *value);""",
   spec=["@0.7 **Fields.**"], reqs=[
       "(0.7) Remove every character that is not one of the ASCII digits 0-9, then keep the first four.",
       "(0.7) Digits of other scripts (U+0660, U+FF11) are not digits.",
       "(0.7) The value of \"0042\" is 42; an empty field has no value.",
   ], notin="Dirty tracking, commit and discard (M3).",
   style=["MEM-3"],
   checks="harness/vectors numfield.tsv from the reference fields module, including pasted text with letters, Arabic-Indic and full-width digits, more than four digits. Covers 0.7.",
   traps="Filtering works on code points: a multi-byte character is removed whole.")

wo(id="WO-1.15", title="Item ids", builder="haiku", deps=[],
   files=["core/src/id.c", "core/src/id.h"],
   goal="Generate ids and tell an item's kind from its id.",
   iface="""typedef enum wp_kind {
    WP_KIND_OTHER = 0, WP_KIND_TASK, WP_KIND_STEP, WP_KIND_SEGMENT,
    WP_KIND_RUN, WP_KIND_SETTINGS
} wp_kind;

/* kind letter + 16 lowercase hex digits of the 8 bytes + NUL (0.3). */
void wp_id_generate(char kind_letter, const uint8_t bytes[8], char out[18]);
/* 16 lowercase hex digits + NUL (1.2). */
void wp_install_id_generate(const uint8_t bytes[8], char out[17]);
wp_kind wp_id_kind(const uint8_t *id, size_t len);   /* section 2 */
bool wp_is_hex16(const uint8_t *s, size_t len);      /* "16 hex" */""",
   spec=["0.3", "1.2", "@The kind of an item"], reqs=[
       "(0.3) Each byte becomes two lowercase hex digits, high nibble first.",
       "(2) t, s, g, r followed by exactly 16 lowercase hex digits are task, step, segment, run; exactly \"settings\" is the settings item; anything else is OTHER.",
       "kind_letter is one of t, s, g: asserted.",
   ], notin="Getting the random bytes (host interface, M2).",
   style=["MEM-3"],
   checks="harness/vectors id.tsv: every kind letter, upper-case hex, 15 and 17 digits, \"Settings\", \"settings \". Covers 0.3, 1.2, 2.1.",
   traps="'r' + install id is a run; 'r' + upper-case hex is OTHER.")

wo(id="WO-1.16", title="Allowed values of every field", builder="sonnet", deps=["WO-1.06", "WO-1.07", "WO-1.12", "WO-1.15"],
   files=["core/src/values.c", "core/src/values.h"],
   goal="Whether a raw cache value is allowed for its field (section 2), so that callers can take the effective value (1.6).",
   iface="""/* True when the value `node` of `doc` is allowed for `field` of an item
   of `kind` (section 2).  A field that section 2 does not list for that
   kind is never allowed (its writes are kept and never used). */
bool wp_value_allowed(wp_kind kind, const uint8_t *field, size_t field_len,
                      const wp_json_doc *doc, size_t node);
/* The default's canonical JSON text, or NULL for an unknown field. */
const char *wp_value_default(wp_kind kind, const uint8_t *field, size_t field_len);
/* partOf of 2.1: 1 for 0-719, 2 for 720-1079, 3 for 1080-1439. */
int wp_part_of(int start);""",
   spec=["@In this section", "2.1", "2.2", "2.3", "2.4", "2.5", "10.6", "1.6"], reqs=[
       "(2) An object is allowed only with exactly the members listed, each allowed.",
       "(2.1) title: 1-200 characters, no White_Space at either end (wp_unicode_is_white_space). place: null or the object, with part = partOf(start) when start is not null.",
       "(2.3) seg: end > start; by is 16 hex. Compare times from their texts without overflow (MEM-4).",
       "(2.5) budget: exactly 7 integers 0-1440.",
       "(0.6) An integer is a number text without fraction or exponent and not -0; time bounds 0 <= t < 2^53.",
       "One table of fields per kind, not a chain of string compares spread over the file (ARCH-1).",
   ], notin="Typed access to values (M3), visibility (2.6).",
   style=["ARCH-1", "MEM-4", "MEM-3"],
   checks="harness/vectors values.tsv from harness/reference/items.py: every field with allowed values, each boundary, and generated values that break one constraint. Covers 1.6, 2.1-2.5.",
   traps="The title \"\" is not allowed (1-200 characters), so a task's title defaults to \"\"; 1440 is allowed for len and kept but not for a time of day.")

wo(id="WO-1.17", title="Title key", builder="haiku", deps=["WO-1.03", "WO-1.05", "H3"],
   files=["core/src/key.c", "core/src/key.h"],
   goal="The key of 8.1, through the pinned utf8proc.",
   iface="""/* Append the key of title `in` (valid UTF-8) to `out`. */
wp_err wp_key(const uint8_t *in, size_t len, wp_buf *out);""",
   spec=["8.1"], reqs=[
       "(8.1) In this order: NFC (utf8proc_NFC or utf8proc_map with UTF8PROC_STABLE | UTF8PROC_COMPOSE); each run of White_Space (wp_unicode_is_white_space) becomes one U+0020; each code point becomes utf8proc_tolower of it (simple mapping).",
       "Nothing from the operating system's Unicode functions.",
       "Memory utf8proc allocates is freed (with free(); utf8proc 2.9.0 has no free of its own) before returning.",
   ], notin="Comparing keys or finding samples (8.2, M6).",
   style=["ARCH-1", "MEM-6"],
   checks="harness/vectors key.tsv from the reference (built with the same Unicode version as the pinned utf8proc): decomposed and composed forms, U+0130 and U+1E9E (simple and full lowercase differ), runs of mixed white space. Covers 8.1.",
   traps="Python's str.lower() is the full mapping; the reference must use the simple one, or the vectors are wrong for U+0130.")

wo(id="WO-1.18", title="Ids and days that shells pass in", builder="haiku", deps=["WO-1.12", "WO-1.15"],
   files=["core/src/api_values.c", "core/src/api_values.h"],
   goal="Check the fixed-size values of the public header (wp_id, wp_day) when a shell passes them in.",
   iface="""/* From core/include/waypoint.h: wp_id { char text[18]; }, wp_day { char text[11]; }.
   True when the value holds a NUL-terminated id of a task or step, or a
   day by section 2.  A shell's value is outside input (MEM-4): check the
   NUL inside the array before reading as a string. */
bool wp_api_task_id(const wp_id *id);
bool wp_api_step_id(const wp_id *id);
bool wp_api_day(const wp_day *day, wp_date *out);""",
   spec=["0.3", "@In this section"], reqs=[
       "(MEM-4) Find the NUL within the array with memchr before anything else; no NUL means invalid.",
       "Use wp_id_kind and wp_day_parse (ARCH-1).",
   ], notin="What an API entry point does with an invalid value (M3).",
   style=["MEM-3", "MEM-4", "ARCH-1"],
   checks="tests/api_values_test.c: no NUL, NUL at every position, every kind. Covers 0.3.",
   traps="A day of 10 characters fills the array exactly with its NUL; one byte more has no room.")


# ==== M2: store (docs/PLAN.md "M2 decomposition") ===========================
# Every M2 work order names its milestone; the conventions block is shared.

STORE_H = """/* core/src/store.h: the state of SPEC section 1 that lives as long as the
   process.  Shared by readpass.c, edits.c, store.c, folderchange.c and the
   API (core.h).  Fields are read and written directly by those modules. */
#include "waypoint.h"
#include "buf.h"
#include "cache.h"

/* What 1.9 and 1.12 step 2 leave to run "as soon as the current action
   or read pass has ended". */
typedef enum wp_store_due { WP_DUE_NONE = 0, WP_DUE_CATCH_UP, WP_DUE_REBUILD } wp_store_due;

typedef struct wp_store {
    wp_host host;              /* copied at start */
    char install_id[17];       /* 16 lowercase hex + NUL (1.2) */
    char own[21];              /* "<install id>.log" + NUL (1.2) */
    wp_buf folder;             /* the folder in use, NUL-terminated (1.1) */
    wp_cache *cache;           /* the open cache; NULL only while it is remade */
    wp_cache_faults faults;    /* wp_test_fail_cache; outlives each cache */
    wp_status exit;            /* WP_OK while running, else the exit status */
    bool unavailable;          /* "Folder unavailable" mode (1.10) */
    bool fresh;                /* the cache was deleted or found missing and no
                                  read pass has read a log since (1.9) */
    bool rebuilding;           /* the pass in progress is the rebuild (1.9) */
    bool in_last_step;         /* inside the last step of a read pass (1.8) */
    wp_store_due due;
    bool folder_error;         /* "Cannot use this folder" is shown (3.10) */
    /* The last step of a read pass (1.8, 6.3): NULL until M5 sets it. */
    void (*last_step)(void *ctx, int64_t now);
    void *last_step_ctx;
    wp_arena *arena;           /* scratch: reset before each line and each call */
    wp_buf bytes;              /* a log's bytes, reused (MEM-7) */
} wp_store;"""

STORAGE_CHECK = ("The scenario runner of H11 (harness/ctests/scenario.h) on the C fakes, "
                 "with scenarios from harness/vectors storage.tsv, which harness/vectors/gen.py "
                 "writes by running the same scripted operations on reference/storage.py App "
                 "and recording what it then holds (entries, pos and head per log, N, mode, exit, "
                 "folder files, the count of cache transactions).")

wo(id="WO-2.01", ms="M2", title="M1 conventions: one naming rule, one place for wp_stamp",
   builder="sonnet", deps=[],
   files=["core/src/input.c", "core/src/input.h", "core/src/title.c", "core/src/title.h",
          "core/src/key.c", "core/src/key.h", "core/src/id.c", "core/src/id.h",
          "core/src/stamp.c", "core/src/stamp.h", "core/src/values.c", "core/src/values.h",
          "core/src/api_values.c", "core/src/api_values.h", "core/src/utf8.c",
          "core/src/utf8.h", "core/src/line.c", "core/src/line.h", "core/src/line_build.c",
          "core/src/buf.c",
          "harness/ctests/input_test.c", "harness/ctests/title_test.c",
          "harness/ctests/key_test.c", "harness/ctests/id_test.c",
          "harness/ctests/stamp_test.c", "harness/ctests/values_test.c",
          "harness/ctests/api_values_test.c", "harness/ctests/utf8_test.c"],
   goal="The M1 modules follow one naming and parameter-order rule, wp_stamp has one definition, and the 2^53 bound one owner, with no change in behaviour (M1 review follow-ups 2-4).",
   iface="""/* input.h, title.h, key.h: the buffer appended to comes first. */
wp_err wp_input_clean(wp_buf *out, const uint8_t *in, size_t len);
wp_err wp_title_clean(wp_buf *out, const uint8_t *in, size_t len);
wp_err wp_key(wp_buf *out, const uint8_t *in, size_t len);

/* id.h */
void wp_id_generate_install(const uint8_t bytes[8], char out[17]);  /* was wp_install_id_generate */
bool wp_id_is_hex16(const uint8_t *s, size_t len);                  /* was wp_is_hex16 */

/* utf8.h */
size_t wp_utf8_decode_wtf8(const uint8_t *s, size_t len, uint32_t *cp);  /* was wp_wtf8_decode */

/* stamp.h: includes "waypoint.h" (which defines wp_stamp) and no longer
   includes line.h; line.h includes stamp.h. */
#define WP_INT_LIMIT INT64_C(9007199254740992)  /* 2^53: SPEC 0.1, 0.6 with 1.3 (e), 2 */
int wp_stamp_cmp(const wp_stamp *a, const wp_stamp *b);
int wp_stamp_entry_cmp(const wp_stamp *a, const uint8_t *va, size_t va_len,
                       const wp_stamp *b, const uint8_t *vb, size_t vb_len);  /* was wp_entry_cmp */

/* values.h */
bool wp_values_allowed(wp_kind kind, const uint8_t *field, size_t field_len,
                       const wp_json_doc *doc, size_t node);              /* was wp_value_allowed */
const char *wp_values_default(wp_kind kind, const uint8_t *field, size_t field_len);
int wp_values_part_of(int start);                                       /* was wp_part_of */

/* api_values.h */
bool wp_api_values_task_id(const wp_id *id);                            /* was wp_api_task_id */
bool wp_api_values_step_id(const wp_id *id);
bool wp_api_values_day(const wp_day *day, wp_date *out);""",
   spec=[], reqs=[
       "(CONV-2) Rename exactly the functions listed in the interface, in their header, their .c file, every caller in core/src and every call in the listed tests. No other name changes.",
       "(CONV-4) wp_input_clean, wp_title_clean and wp_key take the wp_buf first; nothing else about them changes.",
       "(ARCH-1) wp_stamp is defined once, in core/include/waypoint.h. Delete the definition in line.h; stamp.h includes waypoint.h; line.h includes stamp.h for it. line.h keeps wp_write and wp_edit.",
       "(ARCH-1) The three private copies of 2^53 (WP_LINE_INT_LIMIT in line.c, LINE_BUILD_LIMIT in line_build.c, WP_TIME_LIMIT in values.c) are replaced by WP_INT_LIMIT from stamp.h (cast where the code compares unsigned values).",
       "buf.c: WP_ALIGN is the alignment (_Alignof) of a union of the widest scalar types, not its size (MSVC's C mode has no max_align_t); block header and rounding keep using WP_ALIGN.",
       "In the test files change only the renamed identifiers and the argument order of the three cleaning calls: the first reviewer rejects any other change to a test (TEST-13).",
       "No behaviour changes: every M1 check passes as before.",
   ], notin="New behaviour of any kind; the line-length limit (WO-2.02); renaming files.",
   style=["ARCH-1", "ARCH-2", "TEST-13"],
   checks="wo-check runs every M1 C check of the listed modules (input, title, key, id, stamp, values, api_values, utf8, line, line_build, buf); all pass. harness/build_checks/headers_compile.c compiles every header alone (stamp.h now pulls in waypoint.h). A grep in the review: none of the old names is left under core/ or harness/ctests/.",
   traps="waypoint.h has its own include guard and an extern \"C\" block; including it from stamp.h is fine. api_values.h already includes waypoint.h. values.c compares times as uint64_t: cast WP_INT_LIMIT, do not change the comparison. MSVC's C mode has no max_align_t: use _Alignof on the wp_align union.")

wo(id="WO-2.02", ms="M2", title="Line-length limit",
   builder="haiku", deps=["WO-2.01"],
   files=["core/src/line.c", "core/src/line.h"],
   goal="A line longer than WP_LINE_MAX bytes is invalid before any memory is used for it, so one huge line cannot exhaust memory in a read pass.",
   iface="""/* line.h: the longest valid line, its final '\\n' included (SPEC 1.3 (h)). */
#define WP_LINE_MAX 65536

wp_err wp_line_parse(const uint8_t *line, size_t len, wp_arena *arena, bool *valid,
                     wp_edit *edit);   /* unchanged */""",
   spec=["1.3"], reqs=[
       "(1.3 h) A line of more than WP_LINE_MAX bytes, its '\\n' included, is invalid.",
       "(MEM-2) The length test comes first: such a line is refused without computing a CRC, parsing, or allocating from the arena.",
       "A line of exactly WP_LINE_MAX bytes is judged by the other rules as before.",
   ], notin="Anything else about lines.",
   style=["MEM-2", "MEM-3", "ARCH-2"],
   checks="harness/vectors line.tsv gets three more vectors (test author, after the reference's parse_line has the rule): valid lines of WP_LINE_MAX - 1 and WP_LINE_MAX bytes, and one of WP_LINE_MAX + 1 with a correct CRC, which is invalid. harness/ctests/line_test.c also checks with the allocation hook (wp_buf_fail_after(0)) that the long line is refused without an allocation.",
   traps="`len` includes the '\\n'. Test before the CRC, not after.")

wo(id="WO-2.03", ms="M2", title="Log names and the order of a read pass", builder="haiku",
   deps=["WO-1.02"],
   files=["core/src/logname.c", "core/src/logname.h"],
   goal="Tell logs from other files, order them as a read pass reads them, and make the names of copies of 3.10.",
   iface="""/* 1.1: the name starts with 16 lowercase hex digits and ends with ".log". */
bool wp_logname_is_log(const char *name);

/* 1.2: "<install id>.log". */
void wp_logname_own(const char install_id[17], char out[21]);

/* Put `names` (each a log by wp_logname_is_log, all different) in the order
   of 1.7 for the install `install_id`: the own log; then every other log
   whose name starts with the install id, by name; then all remaining logs,
   by name.  "By name" is by the bytes of the names, a prefix first (0.3,
   0.5).  Sorts in place; needs no memory. */
void wp_logname_sort(const char **names, size_t count, const char install_id[17]);

/* 3.10 step 2: append to `out` "<first 16 characters of name>.from-<now>-<k>.log",
   now >= 0 and k >= 0 in decimal digits.  `name` is a log. */
wp_err wp_logname_copy(wp_buf *out, const char *name, int64_t now, int64_t k);""",
   spec=["1.1", "1.2", "1.7", "3.10"], reqs=[
       "(1.1) A log: at least 20 bytes, the first 16 in 0-9a-f, the last 4 exactly \".log\". Anything may be between them, also nothing.",
       "(1.7) Three groups in this order: the name equal to wp_logname_own; names starting with the 16 bytes of the install id (other than the own log); the rest. Each group is sorted by strcmp, which compares as unsigned char.",
       "(PERF-2) Partition in one pass, then qsort each group: no loop over all earlier names per name.",
       "(3.10) The copy name uses the first 16 bytes of `name`; now and k are written without leading zeros (0 is \"0\").",
       "(MEM-4) No library number formatting (no printf family): write digits directly.",
   ], notin="Listing the folder or reading files (WO-2.06). Choosing k (the caller tries k = 0, 1, ... in WO-2.12).",
   style=["PERF-2", "MEM-3", "ARCH-2"],
   checks="harness/ctests/logname_test.c with vectors logname.tsv from reference/storage.py (is_log, by_name, the order of App._read_logs, App._copy_name's format): names around 20 bytes, upper-case hex, \".LOG\", \".log.tmp\", sync-conflict copies, names with bytes above 0x7F, the own log absent, many names (2,000) in random order. Covers 1.1, 1.7, 3.10.",
   traps="\"0123456789abcdef.log\" is a log; \"0123456789abcdeF.log\" and \"0123456789abcde.log\" are not. A name that starts with the install id but has more hex after it (\"<id>0.log\") is still an own-id log: the test is \"starts with\". qsort's comparator gets pointers to the array elements (const char *const *), not the strings.")

wo(id="WO-2.04", ms="M2", title="The clock and the stamp of a new edit", builder="haiku",
   deps=["WO-2.01"],
   files=["core/src/hlc.c", "core/src/hlc.h"],
   goal="The three pieces of arithmetic of section 1 that involve the clock: a clock reading, the stamp of a new edit, and the clock warning.",
   iface="""#include "stamp.h"   /* wp_stamp, WP_INT_LIMIT */

/* 0.1: "A clock reading below 0 or not below 2^53 is replaced by 0." */
int64_t wp_hlc_now(int64_t reading);

/* 1.12 step 3.  (big_l, big_c) is (L, C) of 1.11, `now` the action's now
   (from wp_hlc_now), `install_id` 16 lowercase hex + NUL.  True with
   *stamp filled; false when step 3 stops (l or c would be 2^53 or more),
   *stamp untouched. */
bool wp_hlc_next(int64_t big_l, int64_t big_c, int64_t now, const char install_id[17],
                 wp_stamp *stamp);

/* 1.14: L is more than 600000 ahead of `now` (from wp_hlc_now). */
bool wp_hlc_clock_wrong(int64_t big_l, int64_t now);""",
   spec=["1.11", "1.12#3", "1.14"], reqs=[
       "(0.1) wp_hlc_now: reading < 0 or reading >= WP_INT_LIMIT gives 0; otherwise the reading.",
       "(1.12 step 3) now > L: (now, 0, id); otherwise (L, C + 1, id). Refused when the l or c chosen is >= WP_INT_LIMIT.",
       "(1.14) True exactly when big_l - now > 600000.",
       "Inputs satisfy 0 <= big_l, big_c, now < 2^53 (the cache holds only valid lines): assert it (a programmer error); no arithmetic can overflow.",
   ], notin="Reading the clock (the store does), reading (L, C) (WO-2.07).",
   style=["MEM-4", "PROOF-1", "ARCH-1"],
   checks="harness/ctests/hlc_test.c with vectors hlc.tsv from reference/merge.py next_stamp, Install.now and App.clock_warning: readings -1, 0, 2^53 - 1, 2^53, INT64_MIN, INT64_MAX; now equal to L, one below, one above; C = 2^53 - 2 and 2^53 - 1; L - now = 600000 and 600001. Covers 0.1, 1.11, 1.12, 1.14.",
   traps="w equal to L takes (L, C + 1), not (w, 0). The d of the stamp is the install id copied with its NUL.")

wo(id="WO-2.05", ms="M2", title="The cache: SQLite file, schema, positions, transactions",
   builder="sonnet", deps=["H3"],
   files=["core/src/cache.c", "core/src/cache.h"],
   goal="Open, make, copy and close the SQLite cache; its schema; the per-log pos and head of 1.7; N of 1.9; transactions counted for fault injection.",
   iface="""typedef struct wp_cache wp_cache;
struct sqlite3;

/* Injected faults (waypoint_test.h, wp_test_fail_cache), owned by the
   caller so that they outlive a cache: after `good` more transactions
   have begun, each of the next `failing` ones fails and changes nothing.
   {0, 0}: no fault. */
typedef struct wp_cache_faults { size_t good, failing; } wp_cache_faults;

/* Open the cache at `path` for `install_id`.  *usable false, *cache
   untouched, when 1.9 says it must be deleted: no file, SQLite cannot
   open or read it, it is not this schema, or it records another install
   id.  Never creates a file.  WP_ERR_NO_MEMORY only when memory ran out. */
wp_err wp_cache_open(const char *path, const char install_id[17], wp_cache_faults *faults,
                     bool *usable, wp_cache **cache);
/* Make a new, empty cache at `path` (the caller deleted the old one):
   schema, install id, N = 0, a new generation.  This is one transaction
   (counted).  WP_ERR_CACHE when it fails; nothing is left open. */
wp_err wp_cache_create(const char *path, const char install_id[17], wp_cache_faults *faults,
                       wp_cache **cache);
/* A copy of the whole cache at `path` (wp_test_clone).  Not counted. */
wp_err wp_cache_copy(wp_cache *cache, const char *path, wp_cache_faults *faults,
                     wp_cache **copy);
void wp_cache_close(wp_cache *cache);            /* accepts NULL */

/* One transaction.  begin counts it against the faults first: an
   injected failure returns WP_ERR_CACHE and starts nothing.  commit:
   WP_ERR_CACHE when it fails, and then it has rolled back. */
wp_err wp_cache_begin(wp_cache *cache);
wp_err wp_cache_commit(wp_cache *cache);
void wp_cache_rollback(wp_cache *cache);

/* The connection, for entries.c only. */
struct sqlite3 *wp_cache_db(wp_cache *cache);

/* 1.7: pos and head of a log; *found false when the cache has none.
   set: inside a transaction the caller began. */
wp_err wp_cache_position(wp_cache *cache, const char *log, bool *found, uint64_t *pos,
                         uint32_t *head);
wp_err wp_cache_set_position(wp_cache *cache, const char *log, uint64_t pos, uint32_t head);
/* 3.10 step 3: forget every log's pos and head.  One transaction. */
wp_err wp_cache_forget_positions(wp_cache *cache);

/* N of 1.9.  set: inside a transaction the caller began. */
wp_err wp_cache_damaged(wp_cache *cache, int64_t *n);
wp_err wp_cache_set_damaged(wp_cache *cache, int64_t n);

/* 1.9: no entry and no log's pos above 0. */
wp_err wp_cache_is_empty(wp_cache *cache, bool *empty);

/* waypoint_test.h wp_test_read_cache_file: read-only, also while another
   connection has the file open.  *exists false when there is no usable
   cache file. */
wp_err wp_cache_peek(const char *path, bool *exists, uint64_t *generation,
                     void (*each_log)(void *arg, const char *name, uint64_t pos, uint32_t head),
                     void *arg);""",
   spec=["1.5", "1.9", "1.7"], reqs=[
       "The schema, exactly (entries.c, WO-2.07, relies on it): `CREATE TABLE meta(key TEXT PRIMARY KEY, value) WITHOUT ROWID; CREATE TABLE entries(item BLOB NOT NULL, field BLOB NOT NULL, l INTEGER NOT NULL, c INTEGER NOT NULL, d TEXT NOT NULL, value BLOB NOT NULL, PRIMARY KEY(item, field)) WITHOUT ROWID; CREATE INDEX entries_lc ON entries(l, c); CREATE TABLE logs(name BLOB PRIMARY KEY, pos INTEGER NOT NULL, head INTEGER NOT NULL) WITHOUT ROWID;` meta keys: 'schema' = 1, 'install' = the id as TEXT, 'damaged' = N, 'generation' = 8 bytes from SQLite's randomblob(8) as an INTEGER.",
       "(1.9) wp_cache_open opens with SQLITE_OPEN_READWRITE only (never CREATE) and reads meta; any SQLite error, a missing table, schema != 1 or another install id gives *usable false and closes the connection. \":memory:\" is never usable (tests make it new each time).",
       "PRAGMA journal_mode=WAL and synchronous=NORMAL on every connection made by open, create and copy (the logs are the truth; docs/PLAN.md M2 decision D-M2-4).",
       "(waypoint_test.h) Exactly these count as one transaction against the faults: wp_cache_create, wp_cache_forget_positions, and each begin. Reads (position, damaged, is_empty) are not transactions; an SQLite error in a read is WP_ERR_CACHE.",
       "(1.5, S5) A commit that fails leaves the cache as before the begin.",
       "wp_cache_copy uses the sqlite3_backup API into a new connection at `path`.",
       "(CONV-5) The wp_cache struct is allocated from a wp_arena of its own (buf.h), freed with it; all other memory is SQLite's.",
       "Every statement is a prepared statement with bound values; no SQL built from text.",
   ], notin="Entries and the merge (WO-2.07). Deleting the file (the host's delete_cache, WO-2.11). Deciding what a cache error means (1.9, WO-2.11).",
   style=["ARCH-1", "ARCH-4", "MEM-2", "MEM-6", "CONV-5"],
   checks="harness/ctests/cache_test.c (test author), on temporary files and \":memory:\": open of a missing file, of a file of junk bytes, of another install id, of schema 2; create then reopen; positions and N survive a reopen; begin/commit/rollback; faults: with {good 2, failing 3} the 3rd to 5th transactions fail and change nothing; forget_positions; is_empty after a position of 0 and one above 0; copy is independent; peek while the cache is open. Run under ASan with the allocation hook. Covers 1.7, 1.9, S5.",
   traps="sqlite3_bind_blob with a NULL pointer binds SQL NULL, not an empty blob: an empty log name or value needs a non-NULL pointer (or sqlite3_bind_zeroblob). sqlite3_open_v2 returns a handle even on failure: close it. A failed sqlite3_step inside a transaction does not end the transaction by itself: roll back. head is a uint32_t stored in a 64-bit INTEGER: convert explicitly both ways (-Wconversion).")

wo(id="WO-2.06", ms="M2", title="The folder calls of the core", builder="haiku",
   deps=["WO-1.02", "H11"],
   files=["core/src/files.c", "core/src/files.h"],
   goal="The few ways the core uses the host's folder interface: list into memory, read a whole file, append and flush, repair the own log.",
   iface="""#include "waypoint.h"
#include "buf.h"

/* A failed folder call is not an error of the core: it sets *ok false (or
   returns false), and the caller decides (1.7, 1.10, 1.12, 3.10).  Only
   running out of memory is WP_ERR_NO_MEMORY. */

/* The names of the files in `folder` (the host's list), copied into
   `arena`, in the order the host gave them. */
wp_err wp_files_list(const wp_folder *f, const char *folder, wp_arena *arena, bool *ok,
                     const char ***names, size_t *count);
/* True when `name` is one of `names`. */
bool wp_files_contains(const char *const *names, size_t count, const char *name);
/* All bytes of the file: its size, then reads of at most 65536 bytes
   from offset 0 until that size or a short read.  Replaces the content
   of `out` (its memory is kept, MEM-7).  *ok false when size or any read
   fails; `out` is then empty. */
wp_err wp_files_read_all(const wp_folder *f, const char *folder, const char *name, wp_buf *out,
                         bool *ok);
/* Append all `len` bytes in one append call (creating the file), then
   flush.  False when either fails.  `len` 0 only creates, without flush. */
bool wp_files_append(const wp_folder *f, const char *folder, const char *name,
                     const uint8_t *data, size_t len);
/* 1.8 repair: open for appending, creating it empty if missing; if not
   empty and its last byte is not '\\n', append one '\\n' and flush.  False
   when any of these calls fails. */
bool wp_files_repair(const wp_folder *f, const char *folder, const char *name);""",
   spec=["1.8"], reqs=[
       "(1.8) Repair: append(name, 0 bytes); size; when size > 0 read 1 byte at size - 1; when it is not '\\n', append \"\\n\" and flush. Each failing call makes the repair fail.",
       "(1.12 step 5, TIME-5) wp_files_append makes exactly one append call with all bytes, then one flush.",
       "(MEM-4) A size that does not fit in size_t is WP_ERR_NO_MEMORY, not a cast.",
       "A read that returns fewer bytes than asked ends the file there: the bytes read so far are its content (the file shrank since its size was taken).",
       "(MEM-1) Names are copied into the arena inside the list callback; an allocation failure there is remembered and returned as WP_ERR_NO_MEMORY after the list call.",
       "(MEM-6) No memcpy with a NULL pointer, also for an empty file.",
   ], notin="Which files are logs (WO-2.03), the order of a pass, CRCs (WO-2.09), the copies of 3.10 (WO-2.12).",
   style=["MEM-1", "MEM-4", "MEM-6", "MEM-7", "TIME-5"],
   checks="harness/ctests/files_test.c (test author) on the C fake folder of H11: list of 0 and 3,000 files; list failing; read of an empty file, of 200,000 bytes (several pieces), of a file that shrinks between size and read; size or read failing; append counted as one host call; append or flush failing; repair of a missing file, an empty file, one ending in '\\n', one not; every allocation failing once in turn. Covers 1.8, 1.12.",
   traps="The list callback's `name` is only valid during the callback: copy it. `size` is uint64_t; the read's `got` is size_t. Repair must not flush when it appended nothing (the reference does not).")

wo(id="WO-2.07", ms="M2", title="Cache entries: the merge, (L, C), lookups", builder="sonnet",
   deps=["WO-2.01", "WO-2.05"],
   files=["core/src/entries.c", "core/src/entries.h"],
   goal="Apply an edit to the cache by the merge rule of 1.5, and read entries and (L, C) back.",
   iface="""#include "cache.h"
#include "line.h"    /* wp_edit, wp_stamp */

/* 1.5: apply every write of `edit`, inside the transaction the caller
   began.  An entry is stored when the cache has none for its (item,
   field) or the new (stamp, value) is greater by wp_stamp_entry_cmp. */
wp_err wp_entries_apply(wp_cache *cache, const wp_edit *edit);

/* The entry of (item, field): its stamp and the bytes of its value, copied
   into `arena`.  *found false when the cache has none. */
wp_err wp_entries_get(wp_cache *cache, const uint8_t *item, size_t item_len,
                      const uint8_t *field, size_t field_len, wp_arena *arena, bool *found,
                      wp_stamp *stamp, const uint8_t **value, size_t *value_len);

/* 1.11: (L, C), the greatest (l, c) of all entries; (0, 0) when none. */
wp_err wp_entries_newest(wp_cache *cache, int64_t *l, int64_t *c);

/* Every entry, in no particular order (wp_test_each_entry).  The
   pointers are valid during the callback only. */
wp_err wp_entries_each(wp_cache *cache,
                       void (*each)(void *arg, const uint8_t *item, size_t item_len,
                                    const uint8_t *field, size_t field_len,
                                    const wp_stamp *stamp, const uint8_t *value,
                                    size_t value_len),
                       void *arg);""",
   spec=["1.4", "1.5", "1.6", "1.11"], reqs=[
       "(1.5) item and field are the decoded strings (the nodes' text spans in edit->doc.strings); the value is the raw bytes of the value node (its raw span in edit->doc.input), exactly as in the line.",
       "(1.5) Compare with wp_stamp_entry_cmp; store only when strictly greater. Applying the same edit twice changes nothing.",
       "(1.6) Store writes to unknown items and fields like any other.",
       "(1.11) wp_entries_newest uses the index entries_lc: one `ORDER BY l DESC, c DESC LIMIT 1` query, not a scan in C (PERF-2).",
       "Schema of WO-2.05, exactly: entries(item BLOB, field BLOB, l INTEGER, c INTEGER, d TEXT, value BLOB, PRIMARY KEY(item, field)).",
       "A row read back that breaks the schema's promises (d not 16 bytes, l or c outside 0..2^53-1) is WP_ERR_CACHE, never an assert (MEM-4: the file is outside input).",
   ], notin="Transactions (the caller begins and commits). Whether a value is allowed (WO-2.08). Positions (WO-2.05).",
   style=["ARCH-1", "MEM-4", "MEM-6", "PERF-2"],
   checks="harness/ctests/entries_test.c with vectors entries.tsv: sequences of valid lines from reference/line.py sample_lines (also with shared stamps, equal stamps with different value bytes, prefix values, items and fields with escapes and \\u0000), applied in two random orders; after each sequence every entry and (L, C) equal reference/merge.py fold and greatest_lc. Also the WaypointStore replay (layer 2) once WO-2.14 exists. Covers 1.5, 1.6, 1.11, S1, S2.",
   traps="Decoded strings may contain NUL bytes: bind them as blobs with their length, never as C strings. Empty item, field or value: bind a non-NULL pointer (sqlite3_bind_blob with NULL is SQL NULL). sqlite3_column_blob of an empty blob returns NULL: use the length first (MEM-6).")

wo(id="WO-2.08", ms="M2", title="Effective value and the raw-value test of an edit",
   builder="haiku", deps=["WO-2.01", "WO-2.07"],
   files=["core/src/effective.c", "core/src/effective.h"],
   goal="The effective value of a field (1.6) and the test of 1.12 step 1, read from the cache.",
   iface="""#include "cache.h"

/* 1.6: the effective value of (item, field) as JSON text in `arena`: the
   cache value when it is allowed (wp_values_allowed for wp_id_kind(item)),
   otherwise the default (wp_values_default).  *json NULL when neither
   exists (a field this version does not know). */
wp_err wp_effective_value(wp_cache *cache, const uint8_t *item, size_t item_len,
                          const uint8_t *field, size_t field_len, wp_arena *arena,
                          const uint8_t **json, size_t *json_len);

/* 1.12 step 1: *same true when `value` (JSON text) equals (0.6) the raw
   cache value of (item, field), or its default when the cache has no
   entry.  A field with no entry and no default is never the same. */
wp_err wp_effective_same(wp_cache *cache, const uint8_t *item, size_t item_len,
                         const uint8_t *field, size_t field_len, const uint8_t *value,
                         size_t value_len, wp_arena *arena, bool *same);""",
   spec=["1.6", "1.12#1"], reqs=[
       "(1.6) The raw value comes from wp_entries_get; it is parsed with wp_json_parse; a value that does not parse is WP_ERR_CACHE (the cache only holds values from valid lines).",
       "(1.12 step 1) The raw cache value is used, not the effective one: a stored value that is not allowed and equals the new value makes the write dropped.",
       "(0.6) Equality is wp_json_equal; never compare bytes.",
       "(ARCH-1) Use wp_entries_get, wp_json_parse, wp_json_equal, wp_values_allowed, wp_values_default, wp_id_kind; write no parser or table of your own.",
   ], notin="Typed access to values (M3).",
   style=["ARCH-1", "MEM-4"],
   checks="harness/ctests/effective_test.c with vectors effective.tsv from reference Install.value and Install._kept: every field of every kind with no entry, an allowed entry, an entry not allowed; unknown fields and items; values equal by 0.6 but not by bytes (member order, \"\\u0061\"). Covers 1.6, 1.12.",
   traps="A default is canonical JSON text, so it parses. The task title default \"\" is not an allowed title, yet a write of \"\" to a task without an entry is dropped (it equals the default).")

wo(id="WO-2.09", ms="M2", title="The read pass: logs, resume test, damaged lines", builder="sonnet",
   deps=["WO-2.03", "WO-2.05", "WO-2.06", "WO-2.07"],
   files=["core/src/readpass.c", "core/src/readpass.h", "core/src/store.h"],
   goal="Process the logs of one read pass in the order of 1.7, each from its resume position, every line in its own transaction, counting damaged lines for 1.9; and apply one given line (wp_test_apply_line).",
   iface=STORE_H + """

/* readpass.h */
#include "store.h"

/* The logs of one read pass (1.7) and N of 1.9, without the pass's last
   step.  *complete false when the pass stopped: the folder cannot be
   listed, or an own-id log in it cannot be read (1.10).  WP_ERR_CACHE
   when a cache transaction or read failed: the pass ends there and the
   caller applies 1.9.  When it reads a log while store->fresh is true it
   sets fresh false and rebuilding true (1.9). */
wp_err wp_readpass_logs(wp_store *store, bool *complete);

/* Test one line (1.3) and, if valid, apply it (1.5) in one transaction,
   with no log position (waypoint_test.h wp_test_apply_line). */
wp_err wp_readpass_apply_line(wp_store *store, const uint8_t *line, size_t len, bool *valid);""",
   spec=["1.7", "1.9", "1.10"], reqs=[
       "Create store.h with exactly the text above (the part before readpass.h).",
       "(1.7) List the folder with wp_files_list; keep logs (wp_logname_is_log); order with wp_logname_sort. A failed list: *complete false.",
       "(1.9) counting = wp_cache_is_empty at the start of the pass. When counting and N != 0: one transaction setting N to 0, before any log is read.",
       "For each log, in order: read all its bytes (wp_files_read_all into store->bytes). On failure: an own-id log (name starts with the install id) stops the pass (*complete false); any other is skipped, nothing applied. Only after a successful read: the fresh/rebuilding rule above.",
       "(1.7) Resume test: pos and head from wp_cache_position (no entry: 0, 0); passes when the log has at least pos bytes and wp_crc32 of its first pos bytes equals head. When it fails: one transaction setting pos and head to 0, then process from 0.",
       "(1.7) Each line (bytes up to and including a '\\n'; bytes after the last '\\n' are no line): one transaction holding wp_entries_apply of the edit if valid, else N + 1 when counting, and the log's new pos and head. head advances with wp_crc32_update; never recompute it from 0.",
       "(waypoint_test.h) No other transaction: these counts must equal the reference's, the fault injection depends on it.",
       "(MEM-7) wp_arena_reset(store->arena) before each line; store->bytes is reused across logs and passes. The log list of a pass outlives those resets, so list into an arena of the pass itself (wp_arena_new at the start, wp_arena_free on every way out), never into store->arena.",
       "wp_readpass_apply_line: wp_line_parse; if valid, one transaction with wp_entries_apply only.",
       "A cache error (WP_ERR_CACHE from any cache call or a commit) rolls back and returns at once.",
   ], notin="The last step of the pass, the mode of 1.10, rebuilding (WO-2.11). Repair (WO-2.06, called by WO-2.11).",
   style=["ARCH-1", "MEM-1", "MEM-7", "PERF-2", "ARCH-4"],
   checks="harness/ctests/readpass_test.c: " + STORAGE_CHECK + " The scenarios of this work order: one pass over folders of logs with valid, damaged and torn lines; partial last lines; resume after growth; resume test failing (log shrunk, replaced, first line changed); unreadable own-id and other logs; list failing; counting from an empty cache; cache transaction n failing for every n. Covers 1.7, 1.9, 1.10, S1.",
   traps="A log can be longer than at the previous pass but changed before pos: the CRC, not the length, decides. pos is uint64_t, an index into store->bytes is size_t: compare before converting (MEM-4). The own log may be missing: nothing to do for it. wp_line_parse's edit points into store->bytes: apply it before the buffer changes (MEM-1).")

wo(id="WO-2.10", ms="M2", title="Making an edit", builder="sonnet",
   deps=["WO-2.04", "WO-2.06", "WO-2.08", "WO-2.09"],
   files=["core/src/edits.c", "core/src/edits.h"],
   goal="Steps 1 to 6 of 1.12: drop unchanged writes, check the own log is caught up, stamp, build, append and flush, apply.",
   iface="""#include "store.h"
#include "line_build.h"   /* wp_out_write */

typedef enum wp_edits_outcome {
    WP_EDITS_WRITTEN = 0,  /* steps 1-6 done */
    WP_EDITS_DROPPED,      /* step 1 left no write */
    WP_EDITS_REFUSED,      /* step 3: stamp limit */
    WP_EDITS_DISABLED,     /* "Folder unavailable" mode or the app has ended (1.10) */
    WP_EDITS_BEHIND,       /* step 2: not caught up; store->due = WP_DUE_CATCH_UP */
    WP_EDITS_FAILED,       /* step 5 failed; store->unavailable = true */
    WP_EDITS_REBUILT       /* step 6 failed; 1.9 (store->due or store->exit) */
} wp_edits_outcome;

/* Make one edit (1.12) of `count` >= 1 writes, values in the form of 1.12
   step 4 (wp_json_write_*), at the action's `now` (wp_hlc_now).  On
   WP_ERR_OK *outcome says how it ended; for WRITTEN *stamp is its stamp
   and kept[i] (the caller gives `count` of them) says whether step 1 kept
   write i.  Nothing here runs what store->due asks: the caller does,
   after the action (wp_store_after_action). */
wp_err wp_edits_make(wp_store *store, int64_t now, const wp_out_write *writes, size_t count,
                     bool *kept, wp_edits_outcome *outcome, wp_stamp *stamp);""",
   spec=["1.12", "1.10"], reqs=[
       "DISABLED first: store->unavailable, or store->exit != WP_OK.",
       "(1.12 step 1) wp_effective_same for each write; none left: DROPPED.",
       "(1.12 step 2) List the folder (fails: BEHIND). Own log not listed: its length is 0. Otherwise wp_files_read_all (fails: BEHIND). Caught up when, with pos and head of the own log from the cache (none: 0, 0), length >= pos, wp_crc32 of the first pos bytes = head, and pos = length. Not caught up: store->due = WP_DUE_CATCH_UP, BEHIND.",
       "(1.12 step 3) (L, C) from wp_entries_newest; wp_hlc_next with store->install_id; refused: REFUSED.",
       "(1.12 step 4) wp_line_build of the kept writes in their order.",
       "(1.12 step 5) wp_files_append of the whole line (creates the file). False: store->unavailable = true, FAILED, cache untouched.",
       "(1.12 step 6) Parse the built line with wp_line_parse (ARCH-1: the same path as every other line); one transaction: wp_entries_apply and the own log's pos + line length, head = wp_crc32_update(head, line). Failure: if store->in_last_step and store->rebuilding, store->exit = WP_EXIT_NO_LOCAL_DATA; else store->due = WP_DUE_REBUILD. REBUILT.",
       "(1.12) No read pass and no other folder change between steps 2 and 6.",
       "A cache error in steps 1-3 (reads) is handled as in step 6 (1.9: \"a cache transaction fails\" covers any cache failure met by an edit).",
   ], notin="Undo slots (M4); which writes an action makes (M3); running catch-up or the rebuild (WO-2.11).",
   style=["ARCH-1", "TIME-5", "MEM-1", "MEM-7"],
   checks="harness/ctests/edits_test.c: " + STORAGE_CHECK + " The scenarios of this work order: every outcome; step 2 with the own log missing, grown behind the app, shrunk, unreadable, replaced with the same length; stamp at the limit (a line with c = 2^53 - 1 and l ahead of the clock); append failing, short write, flush failing; transaction failing in step 6 in and out of the last step of a rebuilding pass; the bytes appended equal reference write_line. Covers 1.10, 1.12, S3, S5.",
   traps="The head stored for pos 0 is 0, and the CRC of no bytes is 0: a new own log is caught up. After WRITTEN the own log's pos must equal its new length, or the next edit is BEHIND. store->bytes is also used by the read pass: never call into it while holding pointers into the buffer.")

wo(id="WO-2.11", ms="M2", title="Startup, read passes, rebuild and Folder unavailable",
   builder="sonnet", deps=["WO-2.01", "WO-2.04", "WO-2.06", "WO-2.09"],
   files=["core/src/store.c", "core/src/store.h"],
   goal="The life of the store: startup (1.8, 1.13, 10.1), every read pass with its last step, the rebuild and exits of 1.9, the mode and attempts of 1.10, and what runs after an action.",
   iface="""/* Added to store.h (WO-2.09 made it; keep everything there as it is). */

/* Startup (1.8, 1.9, 1.13; 10.1 first three sentences).  `store` is
   zeroed memory, except for test settings the caller may have put in it
   (fault injection, last_step), which open keeps; `host` is copied.  On
   WP_ERR_OK look at store->exit:
   WP_EXIT_ALREADY_RUNNING, WP_EXIT_NO_LOCAL_DATA, or WP_OK (running,
   perhaps in "Folder unavailable" mode). */
wp_err wp_store_open(wp_store *store, const wp_host *host);
/* Frees everything; closes the cache.  The lock is released by the shell. */
void wp_store_close(wp_store *store);
/* One read pass with its last step (1.7-1.10). */
wp_err wp_store_read_pass(wp_store *store);
/* A file in the folder changed (1.8): a read pass; in the mode nothing (1.10). */
wp_err wp_store_folder_changed(wp_store *store);
/* 30 seconds passed (1.8, 1.10): a read pass; in the mode an attempt. */
wp_err wp_store_thirty_seconds(wp_store *store);
/* The end of every user action: run store->due (1.9, 1.12 step 2) unless
   inside the last step of a read pass (then the pass runs it when it ends). */
wp_err wp_store_after_action(wp_store *store);""",
   spec=["1.8", "1.9", "1.10", "1.13", "@10.1"], reqs=[
       "(1.13) host take_lock false: exit = WP_EXIT_ALREADY_RUNNING, nothing else done.",
       "(10.1, 1.2) Install id from private storage key WP_KEY_INSTALL_ID: none (length 0) or not 16 lowercase hex digits (wp_id_is_hex16): draw 8 bytes (one call of random.bytes), wp_id_generate_install, put it, and treat the folder path as absent. Folder key WP_KEY_FOLDER: absent, empty or holding a NUL byte: the default folder, put its path. get may need a larger buffer: grow and ask again (the interface never cuts). A get or put that fails: exit = WP_EXIT_NO_LOCAL_DATA (SPEC 1.2).",
       "(1.9) wp_cache_open; not usable: new cache = close any open cache, host delete_cache (false is a cache error), wp_cache_create; any failure here: exit = WP_EXIT_NO_LOCAL_DATA. A new cache sets store->fresh.",
       "(1.8) Attempt = the steps from \"create the default folder\" on: when the folder is the default folder (compare as text), host create (false: mode); repair the own log (wp_files_repair; false: mode); read pass. Startup runs it once; in the mode wp_store_thirty_seconds runs it.",
       "(1.9, 1.10) Read pass: now = wp_hlc_now(clock) at its start; rebuilding = false; wp_readpass_logs. WP_ERR_CACHE: if rebuilding, exit NO_LOCAL_DATA; else if unavailable, delete and remake the cache only (the next attempt's pass is the rebuild; failure exits); else delete, remake and run a new read pass at once (its own now). Not complete: unavailable = true. Complete: unavailable = false, then in_last_step = true, last_step(ctx, now) if set, in_last_step = false, then run due if the app has not ended.",
       "(1.12 step 2) due CATCH_UP: repair (false: unavailable = true) then a read pass. due REBUILD: delete, remake, read pass. Clear due before running it.",
       "Every function does nothing once store->exit != WP_OK.",
       "store->arena and store->bytes are made at open and freed at close (CONV-5).",
   ], notin="The edit itself (WO-2.10), the folder change (WO-2.12), the public API (WO-2.13). The 30-second timer itself: the shell calls.",
   style=["ARCH-1", "ARCH-2", "ARCH-4", "CONV-5", "TIME-2"],
   checks="harness/ctests/store_test.c: " + STORAGE_CHECK + " The scenarios of this work order: first run, start with an id and no folder, a stored id that is not hex, lock held, cache missing, junk, of another id; default folder missing or not creatable; repair of a torn own log; own log not writable; cache transaction n failing for every n of a pass, of the rebuild, of the pass in the mode; an attempt failing at each step then succeeding; due runs after an action, and after the last step. Covers 1.1, 1.2, 1.8, 1.9, 1.10, 1.13.",
   traps="The rebuild is a new pass with its own now, not a retry of the old one. \"Rebuilding\" is set by wp_readpass_logs only when the pass reads a log; a rebuild pass that stops before reading one does not exit on a cache error (harness/tests/regressions/rebuilding_pass_that_read_no_log.py). Close the cache before delete_cache (Windows cannot delete an open file).")

wo(id="WO-2.12", ms="M2", title="Change the folder", builder="sonnet",
   deps=["WO-2.03", "WO-2.05", "WO-2.06", "WO-2.09"],
   files=["core/src/folderchange.c", "core/src/folderchange.h"],
   goal="3.10: copy every readable log into the new folder, store it, forget positions, restart.",
   iface="""#include "store.h"

/* 3.10 for the folder `path` (absolute, UTF-8, NUL-terminated) at `now`
   (wp_hlc_now of this action).  Afterwards: store->exit == WP_RESTART
   when step 3 was reached; store->folder_error true when "Cannot use
   this folder" is to be shown; neither when `path` is the folder in use.
   Allowed in "Folder unavailable" mode (1.10). */
wp_err wp_folderchange_run(wp_store *store, const char *path, int64_t now);""",
   spec=["3.10", "1.1"], reqs=[
       "(3.10 step 1) path equal to store->folder (bytes): nothing. List the new folder (fails: folder_error) and host can_write (false: folder_error).",
       "(3.10 step 2) List the current folder (fails: copy nothing). Logs only (wp_logname_is_log), sorted by name (strcmp; not the order of 1.7). Each is read whole first (wp_files_read_all; fails: left out). A name not in the new folder's listing: copy under it. Same name with identical bytes: skip. Different bytes, or the file there cannot be read: copy under wp_logname_copy(name, now, k) with the smallest k >= 0 not in the listing (the listing grows with each copy made). Copy = wp_files_append of all bytes; false: folder_error and stop.",
       "(3.10 step 3) put WP_KEY_FOLDER = path (false: folder_error, stop; SPEC 1.2); wp_cache_forget_positions; WP_ERR_CACHE there: close the cache (store->cache = NULL) and host delete_cache; in both cases store->exit = WP_RESTART.",
       "Does nothing when store->exit != WP_OK.",
   ], notin="Clearing folder_error at the next action (the API, WO-2.13); the restart itself (the shell).",
   style=["ARCH-1", "MEM-7", "PERF-2"],
   checks="harness/ctests/folderchange_test.c: " + STORAGE_CHECK + " The scenarios of this work order: same path; new folder not listable, not writable; same-name files equal, different, unreadable, with .from- names already taken; a source log unreadable; source not listable; a copy failing half-way (what was written stays); forget failing. Covers 3.10.",
   traps="The listing set must include the names you copied in this run, or two different logs can get the same .from- name. Compare bytes with memcmp only after comparing lengths.")

wo(id="WO-2.13", ms="M2", title="Public API of the store", builder="sonnet",
   deps=["WO-2.04", "WO-2.11", "WO-2.12"],
   files=["core/src/core.h", "core/src/api_store.c", "core/include/waypoint.h"],
   goal="The entry points of waypoint.h that section 1 needs, on a wp_core that holds the store.",
   iface="""/* core.h */
#include "store.h"
struct wp_core {
    wp_arena *self;      /* the arena this struct was allocated from */
    wp_store store;
    /* M3 adds the screen state. */
};

/* api_store.c implements, from core/include/waypoint.h exactly as declared there:
   wp_exit_message, wp_open, wp_close, wp_folder_changed,
   wp_thirty_seconds_passed, wp_change_folder_tapped, wp_change_folder. */""",
   spec=["1.8", "1.13", "3.10", "@10.1"], reqs=[
       "wp_open: allocate the core from a new arena; wp_store_open. Exit status: free everything, *core = NULL, return it. WP_ERR_NO_MEMORY: WP_NO_MEMORY, *core = NULL.",
       "wp_exit_message: \"Cannot open local data\" for WP_EXIT_NO_LOCAL_DATA, NULL for every other status.",
       "Every other entry point: reset store->arena; call the store; then wp_store_after_action where the call is a user action (wp_change_folder_tapped, wp_change_folder); return store->exit if it is not WP_OK, WP_NO_MEMORY on WP_ERR_NO_MEMORY, else WP_OK.",
       "wp_change_folder_tapped: folder_error = false (\"until the user's next action\"). wp_change_folder: folder_error = false, then wp_folderchange_run with wp_hlc_now(clock); NULL path: WP_INVALID_ARGUMENT, nothing done.",
       "wp_close accepts NULL; frees the store and the arena.",
       "core/include/waypoint.h: only the comment of wp_private.delete_cache changes, to say it also deletes SQLite's side files (`<cache_path>-wal`, `-shm`, `-journal`); no declaration changes.",
   ], notin="Fields, views, actions and the screen (M3, M6): the commit of 0.7 before an action is added there.",
   style=["CONV-5", "ARCH-2", "MEM-4"],
   checks="harness/ctests/api_store_test.c on the H11 fakes: open/close cycles, every exit status, a second open while the lock is held, change folder through the API, WP_INVALID_ARGUMENT, every allocation failing once in turn (no leak under ASan). Covers 1.8, 1.13, 3.10.",
   traps="After an exit status the shell may only call wp_close: every entry point must still be safe to call (do nothing). The host struct and its strings are the shell's: copy default_folder and cache_path if you keep them beyond the call (the header says the host is copied).")

wo(id="WO-2.14", ms="M2", title="Test entry points of the store", builder="sonnet",
   deps=["WO-2.08", "WO-2.10", "WO-2.13"],
   files=["core/src/test_entries.c", "core/include/waypoint_test.h"],
   extra_checks=["golden",
                 "harness/tests/test_golden_lines.py",
                 "harness/tests/test_sim_core.py",
                 "harness/tests/test_replay.py::test_store_on_the_core",
                 "harness/tests/test_replay.py::test_store_with_a_shared_install_id_on_the_core"],
   goal="The entry points of waypoint_test.h that layers 2, 4 and 6 need for section 1, and two new ones for M2.",
   iface="""/* Implemented from waypoint_test.h as declared there:
   wp_test_apply_line, wp_test_entry, wp_test_next_stamp, wp_test_fail_cache,
   wp_test_clone, wp_test_each_entry, wp_test_newest_lc, wp_test_value,
   wp_test_read_cache_file.

   Added to waypoint_test.h, in this text, after wp_test_read_cache_file: */

/* Make one edit (1.12) as a user action whose "now" is read now:
   `writes_json` is a JSON array of [item, field, value] arrays in the
   order of the line.  *outcome is the outcome as reference/storage.py
   App.edit names it: "written", "dropped", "refused", "disabled",
   "behind", "failed" or "rebuilt".  Runs what the edit left to run after
   it (1.9, 1.12 step 2), as every user action does. */
wp_status wp_test_edit(wp_core *core, const char *writes_json, const char **outcome);

/* What section 1 shows, before the screen exists: the banner of 1.10, the
   lines of 1.9, 1.14 and 3.10 (each NULL when not shown). */
wp_status wp_test_store_shown(wp_core *core, bool *unavailable, const char **damaged_lines,
                              const char **clock_warning, const char **folder_error);""",
   spec=["1.6", "1.9", "1.11", "1.12#3", "1.14"], reqs=[
       "Each entry point resets store->arena first; strings and value bytes it returns live there until the next call.",
       "wp_test_apply_line: a line without a final '\\n' or with one before its last byte is invalid (reported so, never passed to wp_line_parse, which asserts); otherwise wp_readpass_apply_line. A cache error: 1.9 as for an edit (store->due = WP_DUE_REBUILD, then wp_store_after_action).",
       "wp_test_entry, wp_test_each_entry, wp_test_newest_lc: wp_entries_*; item and field as C strings (no NUL inside).",
       "wp_test_next_stamp: wp_hlc_next(wp_entries_newest, wp_hlc_now(clock), install id).",
       "wp_test_fail_cache: set store->faults to {good, failing}.",
       "wp_test_value: wp_effective_value, NUL-terminated.",
       "wp_test_clone: a new core with `host`; every field of the store copied (buffers deep), the cache copied with wp_cache_copy to host's cache_path; the copy takes no lock.",
       "wp_test_read_cache_file: wp_cache_peek.",
       "wp_test_edit: wp_json_parse of writes_json; not an array of 3-element arrays with string item and field: WP_INVALID_ARGUMENT. Values are written with wp_json_write_node into buffers owned by this call (not store->arena: wp_edits_make resets it); then wp_edits_make at wp_hlc_now(clock), then wp_store_after_action.",
       "wp_test_store_shown: unavailable = store->unavailable; damaged = wp_fmt_damaged(N) when N >= 1; clock warning \"A device clock looks wrong\" when wp_hlc_clock_wrong(L, now); folder_error \"Cannot use this folder\".",
       "Return store->exit when the call ended the app, as the public entry points do.",
   ], notin="The entry points of M3-M6 (wp_test_after_read_pass, wp_test_own_run, wp_test_day, wp_test_offers, wp_test_undo_offered, wp_test_user_action, wp_test_measured_minutes).",
   style=["ARCH-1", "MEM-4", "CONV-5"],
   checks="harness/ctests/test_entries_test.c: " + STORAGE_CHECK + " Every scenario of WO-2.09 to WO-2.12 again, through the public and test API only. Then, through H12 (wo-check extra checks, H5b): harness/tests/test_golden_lines.py with the core; the WaypointStore replay of harness/tests/test_replay.py (configs WaypointStore_replay and WaypointStore_clones) with the core; harness/ctests/golden_test.c (golden log folders and their expected caches, layer 6). Covers 1.3, 1.5, 1.6, 1.9, 1.11, 1.12, 1.14, S1-S5.",
   traps="Clone is called at every model state of the replay (over a million times for the clones config): copy, do not re-read logs. A value can be the JSON text of any type: write it with wp_json_write_node, never by copying the input bytes (the line must be in the form of 1.12 step 4).")
# ==== Leaves of M4-M6 pulled forward (docs/PLAN.md "Leaves of M4-M6") =========
# Pure functions with no store: built during M2 by their own thread.  The
# M4, M5 and M6 planners number their work orders after these.

wo(id="WO-4.01", ms="M4", title="Day line and offer texts", builder="haiku", deps=["WO-1.13"],
   files=["core/src/fit.c", "core/src/fit.h"],
   goal="The texts and the button colour of section 5 from numbers the caller computes: the day line (5.2), the two lines and the Move button of one offer (5.4), and the order of offers (5.5).",
   iface="""#include <stdbool.h>
#include <stdint.h>

#include "buf.h"

/* 5.2: append the day line for `free_min` = budget - load ("N free",
   "Fits exactly" or "N over"); *amber is true for "N over". */
wp_err wp_fit_day_line(wp_buf *out, int64_t free_min, bool *amber);

/* One offer of the panel (5.4).  The two lines are in the wp_buf passed
   to wp_fit_offer_lines, at these offsets (MEM-1: offsets, not pointers). */
typedef struct wp_fit_offer {
    wp_span first;    /* "<weekday> then has N free" and the other two forms */
    bool first_amber; /* true for "<weekday> is still N over" */
    wp_span second;   /* "<next weekday> would be N over"; len 0 when absent */
    bool blue;        /* the Move button is primary: src >= 0 and dst >= 0 */
} wp_fit_offer;

/* 5.4 for a task of length `len` (1..1440) on day D, with
   `free_day` = free(D), `free_next` = free(D + 1) and `weekday` the
   weekday of D (0 Monday .. 6 Sunday, as wp_day_weekday).  Appends the
   first line and then the second line, if there is one, to `out` and
   fills *offer.  On failure `out` and *offer are as they were. */
wp_err wp_fit_offer_lines(wp_buf *out, int64_t free_day, int64_t free_next, int len,
                          int weekday, wp_fit_offer *offer);

/* What 5.5 orders offers by. `id` is the task's NUL-terminated id. */
typedef struct wp_fit_order {
    bool blue;
    int len;
    const char *id;
} wp_fit_order;

/* 5.5: negative when `a` is listed before `b`, positive when after, 0 for
   the same id.  Blue first, then len descending, then id in byte order. */
int wp_fit_offer_cmp(const wp_fit_order *a, const wp_fit_order *b);""",
   spec=["5.2", "5.4", "5.5", "0.4"], reqs=[
       "(5.2) free > 0: \"N free\" with N = free; free = 0: \"Fits exactly\"; free < 0: \"N over\" with N = -free and *amber true. *amber is false for the other two.",
       "(5.4) src = free_day + len, dst = free_next - len, computed in int64_t. First line: src > 0 \"<weekday of D> then has N free\" (N = src); src = 0 \"<weekday of D> then fits exactly\"; src < 0 \"<weekday of D> is still N over\" (N = -src), first_amber true. Second line only when dst < 0: \"<weekday of D + 1> would be N over\" (N = -dst). blue is src >= 0 && dst >= 0.",
       "(0.4) Every N through wp_fmt_minutes; weekday names through wp_day_weekday_name; the weekday of D + 1 is (weekday + 1) % 7 (ARCH-1: no table of names or minutes text of your own).",
       "(CONV-4) On WP_ERR_NO_MEMORY, out->len is set back to what it was on entry (the first line may already be appended when the second fails) and *offer is not written.",
       "(5.5) wp_fit_offer_cmp: a blue offer before a not-blue one; then the greater len first; then strcmp order of the ids.",
       "Free values can be far below -1440 (many tasks on one day) and as low as about -2^53 in theory: never negate or add in int.",
   ], notin="Which tasks are offered (5.3), computing free (5.1), Move (5.6), the colours themselves: callers map amber/blue to the design tokens.",
   style=["ARCH-1", "MEM-1", "MEM-2"],
   checks="harness/ctests/fit_test.c with harness/vectors fit.tsv (from harness/reference: items.minutes_text and items.WEEKDAYS, the same formulas as Install.day_line and Install.offers): day lines for free -3000..3000 and large magnitudes; offer lines for every weekday and a grid of free_day, free_next and len at and around each boundary (src and dst -1, 0, 1); the order of every pair of a set of offers; and every allocation failing in turn (wp_buf_fail_after) with out and *offer checked unchanged. Covers 5.2, 5.4, 5.5, M1c.",
   traps="The weekday of D + 1 after Sunday is Monday. A line that is \"then fits exactly\" is not amber; only src < 0 is. The second line exists for dst < 0, not dst <= 0.")

wo(id="WO-5.01", ms="M5", title="Measured minutes", builder="haiku", deps=["WO-1.02"],
   files=["core/src/measured.c", "core/src/measured.h"],
   goal="Measured minutes of a task (6.4): the length of the union of its segments' intervals, in whole minutes.",
   iface="""#include <stddef.h>
#include <stdint.h>

/* A segment's [start, end) in milliseconds (2.3). */
typedef struct wp_interval {
    int64_t start, end;
} wp_interval;

/* 6.4: the total length in milliseconds of the union of the half-open
   intervals iv[0..n).  Reorders iv (sorts it by start, then end).  An
   interval with end <= start is empty and adds nothing.  iv may be NULL
   when n is 0.  Starts and ends are times of 0.1 (0 <= t < 2^53). */
int64_t wp_measured_union_ms(wp_interval *iv, size_t n);

/* 6.4: wp_measured_union_ms / 60000, rounded down. */
int64_t wp_measured_minutes(wp_interval *iv, size_t n);""",
   spec=["6.4"], reqs=[
       "(6.4) Sort, then one pass keeping the end of what is already counted: an interval that starts after it adds end - start; one that overlaps adds only the part past it. Touching intervals ([a, b) and [b, c)) add b - a + c - b.",
       "(PERF-2) O(n log n): qsort with a comparator that compares (no subtraction that can overflow); no loop over earlier intervals per interval.",
       "Intervals with end <= start are skipped (the caller passes only allowed segments, where end > start; this keeps the result right for any input).",
       "The result is at most 2^53: int64_t never overflows for times of 0.1.",
   ], notin="Finding a task's segments in the cache (M5); showing the minutes (WO-5.02, 10.5).",
   style=["PERF-2", "PROOF-1", "MEM-6"],
   checks="harness/ctests/measured_test.c with harness/vectors measured.tsv (from harness/reference/timer.py union_ms): empty, one interval, nested, equal, touching, overlapping chains, unsorted input, intervals near 2^53, 60000-ms boundaries for the minutes, and 2,000 random sets of up to 40 intervals; each set also reversed. Covers 6.4.",
   traps="[0, 60000) and [60000, 120000) are 2 minutes, not 1. Two intervals with the same start but different ends must count the longer one.")

wo(id="WO-5.02", ms="M5", title="Running card and measured time texts", builder="haiku", deps=["WO-1.13"],
   files=["core/src/timertext.c", "core/src/timertext.h"],
   goal="The timer texts of a card: elapsed minutes (6.5), text 2 of the running card and the large timer display (10.4), and the measured time text of a done task (10.5).",
   iface="""#include <stdbool.h>
#include <stdint.h>

#include "buf.h"

/* 6.5: elapsed minutes of a timer started at `start`, at `now`:
   max(0, floor((now - start) / 60000)).  Both are times of 0.1. */
int64_t wp_timertext_elapsed(int64_t now, int64_t start);

/* 10.4: append text 2 of the running card for a task of length `len`
   (0..1440) and `elapsed` minutes (>= 0); *amber is true for "N over". */
wp_err wp_timertext_now(wp_buf *out, int len, int64_t elapsed, bool *amber);

/* 10.4: append the large timer display ("M:SS") at `now` for a timer
   started at `start` on a task of length `len` (0..1440). */
wp_err wp_timertext_display(wp_buf *out, int len, int64_t now, int64_t start);

/* 10.5: append text 2 of a done task's card with `measured` minutes
   (>= 1, 6.4) and length `len` (0..1440). */
wp_err wp_timertext_took(wp_buf *out, int len, int64_t measured);""",
   spec=["10.4", "10.5", "6.5", "0.4"], reqs=[
       "(6.5) Elapsed: compute now - start in int64_t; a negative difference (the clock went back) gives 0.",
       "(10.4) len > 0 and e < len: \"Now · N left\" (N = len - e); len > 0 and e = len: \"Now · time is up\"; len > 0 and e > len: \"Now · N over\" (N = e - len), *amber true; len = 0: \"Now · N\" (N = e). *amber is false except for \"over\". The dot is U+00B7 MIDDLE DOT, two bytes C2 B7 in UTF-8, with one space each side.",
       "(10.4) Display: gone = now - start; if len > 0 and len * 60000 - gone > 0, wp_fmt_timer(len * 60000 - gone); otherwise wp_fmt_timer(max(0, gone)).",
       "(10.5) len > 0: the length text, \" · took \", N; len = 0: \"took \" then N.",
       "(0.4) Every N through wp_fmt_minutes, M:SS through wp_fmt_timer (ARCH-1).",
       "(CONV-4) On WP_ERR_NO_MEMORY `out` is as it was on entry (set out->len back if a piece was appended) and *amber is not written.",
   ], notin="Whether a card is the running card (10.3), measured minutes (WO-5.01), the forgotten-timer question and its threshold (6.5, M5), refreshing once a second (the shells).",
   style=["ARCH-1", "MEM-2", "MEM-4"],
   checks="harness/ctests/timertext_test.c with harness/vectors timertext.tsv (from harness/reference/timer.py: minutes_seconds, items.minutes_text and the formulas of Timer.running_text, timer_display, took_text): elapsed for differences -1, 0, 59999, 60000 and large; every len 0..1440 against e = len - 1, len, len + 1 and a spread; the display at each 1000 ms and 60000 ms boundary around len * 60000; took for len 0 and > 0; every allocation failing in turn. Covers 6.5, 10.4, 10.5.",
   traps="\"Now · time is up\" holds only for e = len exactly. The display counts down only while the remainder is positive: at exactly len * 60000 ms gone it shows the count up, \"len:00\".")

wo(id="WO-6.01", ms="M6", title="Usually", builder="haiku", deps=["WO-1.13"],
   files=["core/src/usually.c", "core/src/usually.h"],
   goal="\"Usually\" from three samples (8.3) and which note a card gets, with its text (8.4).",
   iface="""#include <stdbool.h>
#include <stdint.h>

#include "buf.h"

/* 8.3: U from the measured minutes (each >= 1) of the three samples of
   8.2, in any order: the middle one, rounded as 8.3 says. */
int wp_usually_round(const int64_t samples[3]);

typedef enum wp_usually_note_kind {
    WP_USUALLY_NOTE_NONE = 0, /* no note */
    WP_USUALLY_NOTE_GUESS,    /* "guess" in grey, not tappable */
    WP_USUALLY_NOTE_AMBER,    /* "usually N" in amber, tappable */
    WP_USUALLY_NOTE_GREY      /* "usually N" in grey, tappable */
} wp_usually_note_kind;

/* 8.4 for a visible task whose done is null, with length `len` and kept
   value `kept` (both 0..1440).  `has_usual` is false when the task has no
   "usually" (fewer than three samples); then `usual` is not read. */
wp_usually_note_kind wp_usually_note(int len, int kept, bool has_usual, int usual);

/* 8.4: append the note's text without its leading "· ": "guess" or
   "usually N" (N = usual).  Appends nothing for WP_USUALLY_NOTE_NONE. */
wp_err wp_usually_note_text(wp_buf *out, wp_usually_note_kind kind, int usual);""",
   spec=["8.3", "8.4", "0.4"], reqs=[
       "(8.3) m = the middle of the three after sorting (compare, do not sum or average). U = min(1440, max(5, floor((m + 2) / 5) * 5)), in int64_t until the clamp.",
       "(8.4) len = 0: NONE. No U: GUESS. |U - len| < 10: NONE. Otherwise AMBER when kept != U, GREY when kept = U.",
       "(0.4) N through wp_fmt_minutes (ARCH-1).",
       "(CONV-4) On WP_ERR_NO_MEMORY `out` is as it was on entry.",
   ], notin="Keys (8.1, WO-1.17), choosing the samples (8.2, M6), opening the note and its buttons (8.5), the running card hiding the note (10.4).",
   style=["ARCH-1", "PROOF-1"],
   checks="harness/ctests/usually_test.c with harness/vectors usually.tsv (from harness/reference/usually.py round_usual and the branches of Usually.note): every permutation of sample triples around each multiple of 5, around 5 and 1440 and very large; notes for len 0..1440 against U at len - 10, len - 9, len + 9, len + 10 and kept = U and kept != U; every allocation failing in turn. Covers 8.3, 8.4.",
   traps="m + 2 then round down to a multiple of 5: 3 -> 5 (by the max), 7 -> 5, 8 -> 10. The note for len = 0 is no note, not \"guess\".")


def render(w, spec_text):
    deps = ", ".join(w["deps"]) or "none"
    files = "\n".join(f"  - {f}" for f in w["files"])
    # H5b: checks wo-check runs besides the module's own (ctest names, or
    # pytest node ids run against the shared library of H12).
    extra = "".join(f"  - {c}\n" for c in w.get("extra_checks", ()))
    extra = "extra_checks:\n" + extra if extra else ""
    reqs = "\n".join(f"{i}. {r}" for i, r in enumerate(w["reqs"], 1))
    style = "\n".join(f"- {s}: {STYLE_LINES[s]}" for s in w["style"])
    spec = excerpt(spec_text, w["spec"]) if w["spec"] else "None: this work order is infrastructure for the rules."
    return f"""---
id: {w['id']}
title: {w['title']}
milestone: {w.get('ms', 'M1')}
builder: {w['builder']}
depends_on: [{deps}]
files:
{files}
{extra}check: wo-check {w['id']}
---

<!-- Generated by tools/workorders/gen.py from spec/SPEC.md; edit the generator, not this file. -->

## Goal
{w['goal']}

## Interface
The planner's header text. Put it in the header named above with its
include guard and includes; do not change the declarations.

```c
{w['iface']}
```

## Spec (verbatim from spec/SPEC.md)

{spec}

## Requirements
{reqs}

## Not in this work order
{w['notin']}

## Style card
{CONVENTIONS}

{style}

## Checks
{w['checks']}

## Traps
{w['traps']}
"""


def main():
    spec_path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "spec", "SPEC.md")
    spec_text = open(spec_path, encoding="utf-8").read()
    out_dir = os.path.join(ROOT, "docs", "workorders")
    os.makedirs(out_dir, exist_ok=True)
    for w in WO:
        with open(os.path.join(out_dir, w["id"] + ".md"), "w", encoding="utf-8") as f:
            f.write(render(w, spec_text))
    print(f"{len(WO)} work orders written to {out_dir}")


if __name__ == "__main__":
    main()
