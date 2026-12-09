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


# ==== M3: items, actions, lists, fields, views (docs/PLAN.md "M3 decomposition") ====
# Ownership is stated in every interface (M2 lesson): which arena a pointer
# lives in and which call ends it.  The arenas of M3 (D-M3-3):
#   store->arena  scratch of M2; reset by every entry point, by wp_edits_make
#                 and by every read pass.  M3 code keeps nothing there across
#                 a call into edits.c or store.c.
#   core->act     one user action's writes; reset at the start of each user
#                 action (the commit of 0.7 is a user action of its own).
#   items arenas  the snapshot (items.c); replaced by wp_items_get when the
#                 cache changed.
#   core->shown   the last wp_screen; reset only by wp_screen_now.
#   wp_fields     each dirty field's content is a wp_buf owned by its slot.

M3_ARENAS = ("Arenas (docs/PLAN.md D-M3-3): store->arena is reset by every entry point, by "
             "wp_edits_make and by every read pass; core->act holds one user action's writes; "
             "the snapshot (items.c) is replaced by wp_items_get when the cache changed; "
             "core->shown holds the screen and is reset only by wp_screen_now; each dirty "
             "field's content is a wp_buf owned by wp_fields.")

M3_DIFF = ("harness/tests/test_compare_core.py::test_m3_on_the_core: the layer 3 comparison "
           "(harness/compare) of the core against the reference under the M3 scope (H13b: "
           "harness/compare/scope.py), on the first sequences of the corpus, every file of "
           "harness/tests/regressions the scope admits, and a Hypothesis budget.")

wo(id="WO-3.01", ms="M3", title="Public header: the M3 freeze candidate", builder="haiku",
   deps=[],
   files=["core/include/waypoint.h", "core/include/waypoint_test.h"],
   extra_checks=["harness/tests/test_header_freeze.py",
                 "harness/tests/test_compare_core.py::test_structs_are_laid_out_as_the_header_says",
                 "harness/tests/test_compare_core.py::test_every_event_has_a_function_in_the_header"],
   goal="waypoint.h says what M3 decided about ownership, exits, out of memory and invalid arguments; no declaration changes, so the ABI and the Windows shell stay as they are.",
   iface="""/* Comment changes only.  Replace each comment named below with the text
   given, word for word; keep every declaration, type, member, enum value
   and their order exactly as they are; run clang-format. */

/* (A) The comment at the top of waypoint.h becomes: */
/*
 * Waypoint core API.  Frozen at the end of M3 (docs/PLAN.md, "M3
 * decomposition"): from then on only the architect changes it, and the
 * shell threads are told.
 *
 * The core holds every rule of spec/SPEC.md.  The app shell gives it the
 * four interfaces below, passes user actions in, and draws the screen the
 * core returns.  No rule of SPEC.md is implemented in a shell.
 * Rule numbers in comments refer to spec/SPEC.md.
 *
 * Conventions (docs/STYLE.md CONV-1 to CONV-12):
 *   - C11.  Names: functions and types wp_lower_case, constants WP_UPPER.
 *   - A function that can fail returns wp_status; results come back
 *     through out-parameters.  An action that the rule book says "does
 *     nothing" returns WP_OK.
 *   - Times are int64_t milliseconds since 1970 UTC (0.1).  Minutes and
 *     times of day are int (0.2).  A day is "YYYY-MM-DD" (0.1).
 *   - One thread: every call on a wp_core comes from the same thread, and
 *     calls do not nest (STYLE.md ARCH-3).  The interfaces are called
 *     back on that thread, inside the call that needs them.  Folder and
 *     cache calls may block it (the Waypoint exception under ARCH-4).
 *
 * Memory: who owns what.
 *   - In.  Everything a shell passes (wp_host and its strings, a field's
 *     content, a folder path, an icon name, ids and days) is read during
 *     the call and copied if the core keeps it; the shell may change or
 *     free it as soon as the call returns.  Text is UTF-8 and
 *     NUL-terminated (wp_field_changed also accepts the forms it lists).
 *   - Out.  The screen of wp_screen_now and everything it points to
 *     belong to the core and stay valid until the next call on the same
 *     wp_core (any call, wp_screen_now included) or wp_close.  A shell
 *     that draws on another thread draws its own copy.  The text of
 *     wp_exit_message is static and stays valid for ever.
 *   - Callbacks.  The texts and buffers the core passes to an interface
 *     (`folder`, `name`, `key`, `out`, `data`) are valid during that
 *     callback only.
 */

/* (B) The comment inside wp_status before WP_EXIT_ALREADY_RUNNING becomes: */
    /* The shell must end the process: at once and without showing
       anything when wp_exit_message() is NULL, otherwise after showing
       that text.  After a WP_EXIT_* or WP_RESTART status the core does
       nothing more: every later call returns that same status, a call
       that returns no status does nothing, and wp_screen_now returns
       NULL, until wp_close(), which the shell still calls. */

/* (C) The comment before WP_NO_MEMORY becomes: */
    /* Out of memory.  The call stopped where memory ran out; the core
       stays usable and the shell may go on calling it.  What the call
       had finished stays done: an edit that was written stays written,
       and a field it committed is no longer dirty (0.7); an edit whose
       line reached the own log but was not applied is applied by the
       next read pass (1.12).  What it had not begun is not done.  What
       is shown (view, day, open task view, panel, note, the content of
       the fields) is never left half changed. */

/* (D) The comment before WP_INVALID_ARGUMENT becomes: */
    /* An argument that no control or field can give (STYLE.md MEM-4):
       an enum value outside its enum, a `prio` outside 0..3, an icon
       that is not a name of 10.6, a part outside 0..3, a `wp_day` that
       is not a day of 1970-01-01..9999-12-31, a `start` outside
       0..1439, a NULL text where text is asked for; a `wp_id` with no
       NUL in its array, or that is not an id of the kind asked for (`t`
       and 16 lowercase hex digits for a task, `s` and 16 for a step,
       `before` of wp_move_step included); a `wp_stamp` whose `d` is not
       16 lowercase hex digits and a NUL; in a wp_field, a weekday
       outside 0..6 (WP_FIELD_BUDGET), a part outside 0..3
       (WP_FIELD_CREATE_TASK), an `item` that is not a step id
       (WP_FIELD_STEP_TITLE), or neither all zero nor a task id
       (WP_FIELD_TITLE, WP_FIELD_LENGTH, WP_FIELD_CREATE_STEP).  A
       field's `item` and `index` are not looked at where its kind uses
       none.  Nothing was done, not even the commit of 0.7.  (A task,
       step or stamp the screen does not show is not invalid: see "Every
       call below".) */

/* (E) The comment of wp_screen_now becomes: */
/* Everything shown, now (the clock is read at this moment, 0.1), after
   what happens by itself has been applied (as wp_time_passed does).  The
   screen and every pointer in it stay valid until the next call on this
   core (see "Memory" at the top).  NULL when memory ran out (the screen
   of an earlier call is not valid either: a shell keeps its own copy),
   and after an exit status. */

/* (F) In the comment before `typedef struct wp_screen`, after its first
   sentence ("The shell draws exactly this."), insert: */
/* Members that belong to a view that is not shown, or to a task view,
   panel, note or question that is not open, are zero: NULL pointers,
   counts 0, false, all-zero ids. */

/* (G) The comment at the top of waypoint_test.h becomes: */
/*
 * Entry points for the harness only (HARNESS.md layers 2 to 6).  Compiled
 * into every build until the shells exist; leaving them out of app builds
 * is an M8 work item (docs/PLAN.md D-M2-8).  Not frozen: each milestone
 * adds what its checks need.  Ownership is as in waypoint.h: text and
 * value bytes returned stay valid until the next call on the same core;
 * after an exit status every entry point returns that status.
 */""",
   spec=[], reqs=[
       "Replace the comments (A) to (G) with the text given, word for word. Nothing else in either file changes.",
       "No declaration, type, member, enum value, macro or their order changes: the comment-stripped token stream of both headers is identical before and after (the freeze check compares it).",
       "Both headers still compile on their own as C11 and as C++ (harness/build_checks/headers_compile.c).",
       "clang-format leaves both files unchanged after your edit.",
   ], notin="Any code. Any declaration change (the planner found none needed for M3; a builder who thinks one is needed stops and reports).",
   style=["ARCH-2"],
   checks="harness/tests/test_header_freeze.py (new, by the test author): the comment-stripped, whitespace-normalised token stream of waypoint.h equals harness/build_checks/waypoint_h.frozen (a checked-in copy of today's tokens, marked -text in .gitattributes); from the M3 gate on this is the freeze guard. The struct layout and event tests of harness/tests/test_compare_core.py, and the headers_compile build check, still pass.",
   traps="Do not 'fix' anything you notice in the declarations: report it instead. Keep the comments inside the enum indented as the enum's members are, or clang-format moves them.")

wo(id="WO-3.02", ms="M3", title="The store's change token", builder="sonnet",
   deps=[],
   files=["core/src/cache.c", "core/src/cache.h", "core/src/store.c", "core/src/store.h",
          "core/src/folderchange.c"],
   extra_checks=["cache", "store", "readpass", "edits", "folderchange", "test_entries", "golden"],
   goal="A cheap way to know that nothing in the cache changed since an earlier look, so the item snapshot of WO-3.05 can be kept between calls.",
   iface="""/* cache.h, added: */
/* Transactions committed on this cache since wp_cache_open, wp_cache_create
   or wp_cache_copy made it: wp_cache_commit that returned WP_ERR_OK, and
   the transactions inside wp_cache_create and wp_cache_forget_positions
   that committed.  Never goes down.  A failed or rolled-back transaction
   does not count. */
uint64_t wp_cache_commits(const wp_cache *cache);

/* store.h, added to struct wp_store directly after `cache`: */
    uint64_t cache_serial; /* +1 at every assignment to `cache` (open,
                              1.9 remake, close, 3.10 step 3) */

/* store.h, added after struct wp_store: */
/* The cache holds what it held when an earlier call gave an equal token:
   (cache_serial, wp_cache_commits of the open cache; 0 when cache is
   NULL).  Owned by value; no pointer. */
typedef struct wp_store_token {
    uint64_t serial;
    uint64_t commits;
} wp_store_token;
wp_store_token wp_store_token_now(const wp_store *store);
bool wp_store_token_equal(wp_store_token a, wp_store_token b);""",
   spec=[], reqs=[
       "wp_cache keeps a uint64_t count, 0 when made; +1 only after a COMMIT that succeeded (inside wp_cache_commit, and wherever cache.c commits on its own).",
       "Every statement in core/src that assigns store->cache (store.c: open, store_new_cache, wp_store_close; folderchange.c: the forget-failure path) also does store->cache_serial++. Add no other change to those functions.",
       "wp_store_token_now: {store->cache_serial, store->cache ? wp_cache_commits(store->cache) : 0}. wp_store_token_equal compares both members.",
       "wp_test_clone (test_entries.c) copies the store struct as it does now; the copy's token may equal the original's: that is fine, a clone starts with no snapshot (WO-3.11). Do not touch test_entries.c here.",
       "Every M2 check stays green (the extra checks list them).",
   ], notin="The snapshot itself (WO-3.05). Any change of behaviour of the store.",
   style=["ARCH-2", "ARCH-1"],
   checks="harness/ctests/cache_test.c, added cases: commits is 1 after wp_cache_create, +1 per successful begin/commit, +0 for a begin refused by an injected fault, a commit that fails, a rollback; +1 for wp_cache_forget_positions. harness/ctests/store_test.c, added cases: the token changes after a read pass that applied a line, after a damaged line (its pos moves: a commit), after a rebuild (serial), and stays equal across a read pass that found nothing new and across wp_store_after_action with nothing due. All M2 ctests and golden as extra checks.",
   traps="A remade cache starts at 1 commit again, which can equal the old cache's count: that is what cache_serial is for; never compare commits alone. Count after COMMIT returns SQLITE_OK, not after BEGIN.")

wo(id="WO-3.03", ms="M3", title="Records: one task, step or the settings, decoded", builder="haiku",
   deps=[],
   files=["core/src/record.c", "core/src/record.h", "core/src/values.c", "core/src/values.h"],
   extra_checks=["values"],
   goal="Typed records of the effective values of section 2, set one field at a time from an allowed JSON value; the icon list and the integer reader of values.c made public so there is one owner of each.",
   iface="""/* core/src/record.h: the effective values (1.6) of one task, step or the
   settings, decoded.  items.c (WO-3.05) fills them from the cache. */
#include "waypoint.h" /* wp_id */
#include "buf.h"
#include "day.h"      /* wp_date */
#include "json.h"

/* A task's `place` (2.1). */
typedef struct wp_place {
    bool on_day;  /* false: `place` is null (the To-do list); then the rest is 0 */
    wp_date day;
    int part;     /* 0 anytime, 1 morning, 2 afternoon, 3 evening */
    int start;    /* time of day 0..1439, or -1 for null */
    int64_t at;
} wp_place;

typedef struct wp_task_rec {
    wp_id id;              /* "t" + 16 lowercase hex, NUL-terminated */
    const uint8_t *title;  /* UTF-8, not NUL-terminated, title_len bytes; points
                              into the arena given to wp_record_task_set, or to
                              a static "" */
    size_t title_len;
    int64_t created;
    const char *icon;      /* static: wp_values_icon_name */
    int prio;              /* 0..3 */
    wp_place place;
    int len;               /* 0..1440 */
    bool done;             /* `done` is not null */
    int64_t done_at;       /* its time when done, else 0 */
    int kept;              /* 0..1440 */
    bool deleted;
    /* Set by items.c (WO-3.05), not here; init sets them to false and 0. */
    bool visible;          /* 2.6 */
    size_t steps_visible;  /* its visible steps (2.6) */
    size_t steps_done;     /* of those, the ones whose `done` is true */
} wp_task_rec;

typedef struct wp_step_rec {
    wp_id id;              /* "s" + 16 lowercase hex, NUL-terminated */
    const uint8_t *task;   /* any string (2.2), not NUL-terminated; arena or static "" */
    size_t task_len;
    const uint8_t *title;  /* as for a task */
    size_t title_len;
    int64_t pos;           /* 0 <= pos < 2^53 */
    bool done;
    bool deleted;
    /* Set by items.c; init sets SIZE_MAX and false. */
    size_t task_index;     /* index in the snapshot's tasks of the task whose
                              id equals `task`, or SIZE_MAX */
    bool visible;          /* 2.6 */
} wp_step_rec;

/* Every field at its default (2.1, 2.2, 2.5).  `id` is copied (17
   characters and its NUL). */
void wp_record_task_init(wp_task_rec *task, const char id[18]);
void wp_record_step_init(wp_step_rec *step, const char id[18]);
void wp_record_budget_init(int budget[7]); /* 480 each */

/* Set one field from its value `node` of `doc`.  The caller has checked
   the value with wp_values_allowed for this kind, so nothing is checked
   again.  Strings are copied into `arena`; the record points there, and
   `doc` may be freed afterwards.  A field name the kind does not have
   changes nothing and returns WP_ERR_OK.  WP_ERR_NO_MEMORY: the record is
   as it was. */
wp_err wp_record_task_set(wp_task_rec *task, const uint8_t *field, size_t field_len,
                          const wp_json_doc *doc, size_t node, wp_arena *arena);
wp_err wp_record_step_set(wp_step_rec *step, const uint8_t *field, size_t field_len,
                          const wp_json_doc *doc, size_t node, wp_arena *arena);
/* 2.5: `node` is an allowed budget (7 integers 0..1440). */
void wp_record_budget_set(int budget[7], const wp_json_doc *doc, size_t node);

/* values.h, added (values.c stays the one owner of the icon list and of
   reading an integer of 0.6): */
#define WP_ICON_COUNT 12
/* The icon names of 10.6 in their order there: 0 "task" ... 11 "people".
   Static strings. */
const char *wp_values_icon_name(int index); /* 0 <= index < WP_ICON_COUNT */
/* The index of the icon name of `len` bytes, or -1 when it is not one. */
int wp_values_icon_index(const uint8_t *name, size_t len);
/* The value of `node` when it is an integer of 0.6 with 0 <= v < 2^53:
   true and *v; otherwise false and *v untouched. */
bool wp_values_int(const wp_json_doc *doc, size_t node, int64_t *v);""",
   spec=["@The kind of an item", "@In this section", "2.1", "2.2", "2.5", "1.6", "10.6"], reqs=[
       "(values.c) Make the existing static icon list and the existing static number reader public as wp_values_icon_name, wp_values_icon_index and wp_values_int (rename, do not duplicate; wp_values_allowed keeps its behaviour exactly).",
       "(2.1) Task defaults: title \"\" (len 0), created 0, icon \"task\", prio 0, place null (on_day false, part 0, start -1, at 0), len 0, done false with done_at 0, kept 0, deleted false.",
       "(2.2) Step defaults: task \"\", title \"\", pos 0, done false, deleted false.",
       "(2.1) place: null gives on_day false; an object gives on_day true, day by wp_day_parse of the decoded string, part, start (-1 for null), at. The members can be in any order in the value: find them by name.",
       "Strings (title, a step's task) are the decoded text of the node (doc->strings), copied into `arena`; an empty string points to a static \"\" and allocates nothing.",
       "done: null gives done false, done_at 0; a time gives done true, done_at = that time. deleted and a step's done: true/false.",
       "Integers through wp_values_int (ARCH-1): never strtol, never a second digit loop.",
       "(CONV-4) On WP_ERR_NO_MEMORY the record is unchanged: allocate first, then assign.",
   ], notin="Deciding whether a value is allowed (wp_values_allowed, M1); reading the cache; visibility, step counts and task_index (WO-3.05).",
   style=["ARCH-1", "MEM-4", "MEM-6"],
   checks="harness/ctests/record_test.c with harness/vectors record.tsv (from harness/reference/items.py: for every field of a task, step and the settings, each candidate value of gen_values that items.allowed accepts, with the expected decoded members); defaults after init; icon name/index round trip for all 12 and refusal of \"Task\", \"\", \"task \"; wp_values_int on 0, 9007199254740991, 9007199254740992, -1, 1.0, -0; every allocation failing in turn leaves the record unchanged. values_test.c still passes. Covers 1.6, 2.1, 2.2, 2.5, 10.6.",
   traps="\"\\u0074ask\" is the allowed icon \"task\": compare the decoded string, never the raw bytes. A title can hold U+0000 written as \\u0000 (it is not white space): keep title_len, never strlen. A place's `day` 2028-02-29 is a day; the allowed check already refused 2026-02-29.")

wo(id="WO-3.04", ms="M3", title="Views: what is shown and what is open", builder="haiku",
   deps=[],
   files=["core/src/views.c", "core/src/views.h"],
   goal="The state of 10.2 as plain data and its changes: which view and day, the task view, the panel and the note, opening and closing each other.",
   iface="""/* core/src/views.h: which view and day are shown and what is open on top
   of them (10.1 last sentence, 10.2; the opening and closing of 5.3, 8.5
   and 10.7).  Plain state owned by value: no pointers, no allocation.
   Whether a control is shown, and what is inside a view, is not here. */
#include "waypoint.h" /* wp_view, wp_id */
#include "day.h"      /* wp_date */

typedef struct wp_ui {
    wp_view view;
    wp_date day;       /* the day of the Day view; kept while another view is shown (10.2) */
    bool task_open;    /* a task view is open ... */
    wp_id task;        /* ... of this task; all zero when none */
    bool panel;        /* the panel (5.3) is open */
    bool note_open;    /* a note (8.5) is open ... */
    wp_id note_task;   /* ... of this task; all zero when none */
    int note_minutes;  /* ... with this N of "Use N" (8.5); 0 when none */
} wp_ui;

/* 10.1: the Day view on `today`, nothing open. */
void wp_views_init(wp_ui *ui, wp_date today);

/* Each function below is one change of 10.2.  It returns true when it
   closed a task view: the caller then discards that view's fields (0.7). */

/* Go to `view` with the Day view's day `day`.  When view and day are the
   ones shown, nothing.  Otherwise the task view, the panel and an opened
   note close, then view and day are set. */
bool wp_views_go(wp_ui *ui, wp_view view, wp_date day);
/* wp_views_go(WP_VIEW_DAY, the day before / after ui->day); on
   1970-01-01 / 9999-12-31 the same day, so nothing happens. */
bool wp_views_previous_day(wp_ui *ui);
bool wp_views_next_day(wp_ui *ui);
/* The task view of `task`: nothing when it is the one open; otherwise
   any other task view closes, the panel and an opened note close, and
   this one opens. */
bool wp_views_open_task(wp_ui *ui, const wp_id *task);
/* Close the task view; an opened note closes with it.  None open:
   nothing, false. */
bool wp_views_close_task(wp_ui *ui);
/* Open the panel: nothing when it is open; otherwise the task view and
   an opened note close. */
bool wp_views_open_panel(wp_ui *ui);
void wp_views_close_panel(wp_ui *ui);
/* Open the note of `task` with N `minutes`: nothing when the note of
   that task is open (its N stays); otherwise the panel and any other
   note close, the task view closes unless `in_task_view`, and the note
   opens. */
bool wp_views_open_note(wp_ui *ui, const wp_id *task, bool in_task_view, int minutes);
void wp_views_close_note(wp_ui *ui);""",
   spec=["10.2", "@10.1"], reqs=[
       "(10.2) Mirror harness/reference/views.py: _go, _open_task, _close_task, _open_panel, _open_note and the close_panel / close_note branches of _perform, each exactly. The reference's \"discard the task view's fields\" is the caller's: return true instead.",
       "(10.2) A note open while a task view is open was opened in it, so closing the task view always closes the note (the reference does the same).",
       "Ids compare by their 17 characters (memcmp of the arrays after both are all-zero padded: a closed task or note has an all-zero id). Days compare with wp_day_compare.",
       "Previous and next day through wp_day_prev and wp_day_next (ARCH-1).",
       "No allocation, no failure: every function returns at most a bool.",
   ], notin="Whether a control is shown (WO-3.12); refreshing (a task view closing because its task stopped being visible, WO-3.11); discarding fields (WO-3.09).",
   style=["ARCH-1", "ARCH-2", "PROOF-1"],
   checks="harness/ctests/views_test.c with harness/vectors views.tsv: 2,000 random sequences of 40 transitions run on a bare reference Ui through the reference's private transitions (a small driver in harness/vectors/gen.py over views.Views with refresh switched off), with the expected wp_ui and the returned flag after every transition; the edges 1970-01-01 and 9999-12-31; reopening the same note keeps its N. Covers 10.1, 10.2.",
   traps="Going to the same view and day closes nothing (not even the panel). Opening a note in the task view keeps the task view; on a card it closes it. wp_views_go with another view but the same day still closes everything.")

wo(id="WO-3.05", ms="M3", title="The item snapshot", builder="sonnet",
   deps=["WO-3.02", "WO-3.03"],
   files=["core/src/items.c", "core/src/items.h"],
   goal="The effective values of every task and step and the budget, read from the cache in one pass, decoded, and kept until the cache changes.",
   iface="""/* core/src/items.h: the effective values (1.6) of every task and step and
   the budget, decoded once and kept while the cache is unchanged
   (docs/PLAN.md D-M3-2). */
#include "record.h"
#include "store.h"

typedef struct wp_items {
    /* For the callers.  Valid until the next wp_items_get on this
       wp_items (which may reload) or wp_items_free. */
    const wp_task_rec *tasks; /* every task item (kind t, section 2) the cache has
                                 an entry for, by id ascending (bytes) */
    size_t task_count;
    const wp_step_rec *steps; /* every step item (kind s), by id ascending */
    size_t step_count;
    int budget[7];            /* 2.5, Monday first */
    /* Private to items.c. */
    wp_arena *arena;          /* records and their strings */
    wp_arena *scratch;        /* one value's parse; reset per value */
    bool loaded;
    wp_store_token token;     /* the store's token when loaded */
} wp_items;

void wp_items_init(wp_items *items); /* empty, not loaded; allocates nothing */
void wp_items_free(wp_items *items); /* accepts an initialised wp_items */

/* Make `items` hold the cache's effective values now.  When it is loaded
   and wp_store_token_now(store) equals the token it was loaded at, it is
   kept as it is (no cache read, no allocation).  Otherwise it is reloaded
   from store->cache, which must be open (WP_ASSERT).  Never touches
   store->arena.  WP_ERR_CACHE: reading the cache failed (the caller
   applies 1.9).  WP_ERR_NO_MEMORY.  On any error `items` is empty (no
   tasks, no steps, the default budget) and not loaded.  After a reload
   every pointer an earlier call gave is invalid: hold ids, not record
   pointers, across a call that can reload. */
wp_err wp_items_get(wp_items *items, wp_store *store);

/* Binary search by id (bytes, `len` of them): the index in items->tasks
   or items->steps, or SIZE_MAX. */
size_t wp_items_task(const wp_items *items, const uint8_t *id, size_t len);
size_t wp_items_step(const wp_items *items, const uint8_t *id, size_t len);""",
   spec=["1.6", "2.6", "@The kind of an item"], reqs=[
       "One pass over the entries with wp_entries_each (no query per item: PERF-2). In the callback keep only items whose wp_id_kind is TASK, STEP or SETTINGS and copy item, field and value bytes into `arena` (the callback's pointers are valid only during it). The callback cannot return an error: remember the first one in the context and skip the rest.",
       "Sort the kept entries by item id (an array of small structs with the id; qsort; no qsort_r, it is not in C11 or MSVC), then walk each group: wp_record_task_init / wp_record_step_init, and for each field parse the value (wp_json_parse in `scratch`, reset per value) and, when wp_values_allowed for the kind, wp_record_*_set. A value not allowed, or not valid JSON, leaves the default (1.6).",
       "(2.5) budget: wp_record_budget_init, then the settings item's allowed budget if any.",
       "(2.6) task.visible = title_len > 0 and not deleted. step.task_index = wp_items_task(step.task) (SIZE_MAX when none); step.visible = title_len > 0, not deleted, task_index != SIZE_MAX and that task visible.",
       "For each visible step add 1 to its task's steps_visible and, when done, steps_done (one pass over the steps; never a loop over all steps per task).",
       "Keep (do not reload) while loaded and the token is equal; reload otherwise. A reload resets `arena` first.",
       "On error: reset to empty and not loaded, then return the error.",
   ], notin="Ordering for display (WO-3.06). What to do on a cache error (1.9: the caller, WO-3.11). Undo, timer and 'usually' values (later milestones add fields to the records when they need them).",
   style=["PERF-2", "MEM-1", "MEM-7", "ARCH-1"],
   checks="harness/ctests/items_test.c on a cache made with wp_cache_create in a temp file, filled through wp_entries_apply with lines from harness/vectors items.tsv (reference: random tasks, steps and settings, allowed and not-allowed values, unknown fields, other kinds and ids, steps of invisible, deleted or missing tasks, a step whose task is not a task id): after loading, every record field equals reference Install.value, visible equals visible/step_visible, steps_visible/steps_done equal the reference's 4.3 counts. Reuse: with wp_buf_fail_after(0) a second wp_items_get with nothing changed succeeds (no allocation); after one more applied line it reloads. Every allocation failing in turn: WP_ERR_NO_MEMORY, items empty, next call loads. Covers 1.6, 2.1, 2.2, 2.5, 2.6.",
   traps="A step's `task` may be any string, also one longer than an id or with a NUL inside: search with its length, never strlen. Ids sort as bytes; \"settings\" is not a task. The records point into `arena`: a reload invalidates every pointer anyone kept, so callers hold wp_id values.")

wo(id="WO-3.06", ms="M3", title="Lists and fixed texts", builder="haiku",
   deps=["WO-3.03"],
   files=["core/src/lists.c", "core/src/lists.h", "core/src/labels.c", "core/src/labels.h"],
   goal="The orders of section 4 over the records, and the fixed texts of what is shown.",
   iface="""/* core/src/lists.h: the orders of section 4.  Results are indices into
   the record arrays given, allocated in `arena`; they are valid as long as
   the arena and the records are. */
#include "record.h"

/* 4.1: one group of the To-do list. */
typedef struct wp_lists_group {
    int prio;            /* 3, 2, 1, 0 */
    const size_t *task;  /* indices into `tasks` */
    size_t count;        /* may be 0: the caller does not show the group */
} wp_lists_group;
/* 4.1: the visible tasks (task.visible) whose place is null, in groups[0]
   prio 3, groups[1] prio 2, groups[2] prio 1, groups[3] prio 0; inside a
   group by created ascending, then id. */
wp_err wp_lists_todo(const wp_task_rec *tasks, size_t n, wp_arena *arena, wp_lists_group groups[4]);

/* 4.2: one part of a day. */
typedef struct wp_lists_part {
    const size_t *task;
    size_t count;
} wp_lists_part;
/* 4.2: the visible tasks on `day`, in parts[place.part]: first those with
   a start, by start, then at, then id; then those without, by at, then
   id. */
wp_err wp_lists_day(const wp_task_rec *tasks, size_t n, wp_date day, wp_arena *arena,
                    wp_lists_part parts[4]);

/* 4.3: the visible steps (step.visible) with step.task_index == task, by
   pos ascending, then id.  *order NULL when *count is 0. */
wp_err wp_lists_steps(const wp_step_rec *steps, size_t n, size_t task, wp_arena *arena,
                      const size_t **order, size_t *count);

/* core/src/labels.h: fixed texts of what is shown.  Every pointer is
   static. */
const char *wp_labels_part(int part);     /* 10.2: "Anytime", "Morning", "Afternoon", "Evening" */
const char *wp_labels_group(int prio);    /* 4.1: 3 "High", 2 "Medium", 1 "Low", 0 "No priority" */
const char *wp_labels_priority(int prio); /* 10.7: 3 "High", 2 "Medium", 1 "Low", 0 NULL */
#define WP_LABEL_UNAVAILABLE "Folder unavailable"         /* 1.10 */
#define WP_LABEL_CLOCK_WRONG "A device clock looks wrong" /* 1.14 */
#define WP_LABEL_FOLDER_ERROR "Cannot use this folder"    /* 3.10 */
/* 10.7 text 4: append "k/n", both in plain decimal digits. */
wp_err wp_labels_steps(wp_buf *out, size_t done, size_t total);""",
   spec=["0.3", "4.1", "4.2", "4.3", "@The task view shows"], reqs=[
       "(0.3) \"then id\": ids in ascending byte order (memcmp of the id texts), whatever the direction of the keys before it.",
       "(4.1) Only tasks with visible true and place.on_day false; four groups always returned, in the order 3, 2, 1, 0.",
       "(4.2) Only visible tasks with place.on_day and wp_day_compare(place.day, day) == 0. Done tasks keep their position: done is not a key.",
       "(4.3) Only steps with visible true and task_index == task.",
       "Sort an array of key structs (the keys and the index) with qsort; no qsort_r (not C11, not MSVC), no global state.",
       "One pass to collect, one sort per list: no loop over all tasks per task (PERF-2).",
       "wp_labels_steps: decimal digits of size_t values, \"/\" between; on WP_ERR_NO_MEMORY `out` is as it was.",
   ], notin="Visibility (set by WO-3.05). The day line, offers and undo lines (M4). Building cards (WO-3.10).",
   style=["PERF-2", "ARCH-1", "PROOF-1"],
   checks="harness/ctests/lists_test.c with harness/vectors lists.tsv (reference lists.py todo_list and day_parts, steps.py steps, on random task and step sets with equal created, at, start and pos values so that every tie-break is reached, invisible and done tasks mixed in); labels for every part and prio; steps text for 0/1, 3/12, large counts. Every allocation failing in turn. Covers 0.3, 4.1, 4.2, 4.3, 10.2 (headings), 10.7 (priority, step text).",
   traps="A task with a start in part 1 has start < 720, but the list uses place.part, not partOf(start): use the stored part. at can be equal for two tasks: the id decides. The To-do groups are by prio 3 first; an empty group is still returned with count 0.")

wo(id="WO-3.07", ms="M3", title="The values section 3 writes", builder="haiku",
   deps=["WO-3.03"],
   files=["core/src/newvalue.c", "core/src/newvalue.h"],
   goal="The arithmetic of section 3 (clamps, where a put or a start time puts a task, step positions) and the JSON of a place and a budget in the form of 1.12 step 4.",
   iface="""/* core/src/newvalue.h: what the actions of section 3 write.  Pure. */
#include "record.h"

/* 3.3, 3.9: below 0 gives 0, above 1440 gives 1440. */
int wp_newvalue_minutes(int64_t minutes);

/* 3.6, onto part `part` (0..3) of `day`, at `now`.  *same true: the task
   is already on `day` in `part` and the action does nothing (*out not
   written).  Otherwise *same false and *out = {on_day, day, part, start,
   at = now}, where start is the current start when it is not -1 and
   partOf(start) == part, else -1. */
void wp_newvalue_put_on_day(const wp_place *place, wp_date day, int part, int64_t now, bool *same,
                            wp_place *out);

/* 3.7, for a place with on_day true: `start` 0..1439 sets start and part =
   partOf(start); `start` -1 clears start and keeps part.  day and at
   unchanged. */
wp_place wp_newvalue_start(const wp_place *place, int start);

/* Append the JSON of a place in the form of 1.12 step 4: null, or
   {"day":"YYYY-MM-DD","part":p,"start":s,"at":t} with s an integer or
   null. */
wp_err wp_newvalue_place_json(wp_buf *out, const wp_place *place);
/* Append [b0,b1,b2,b3,b4,b5,b6]. */
wp_err wp_newvalue_budget_json(wp_buf *out, const int budget[7]);

/* 3.8, create: 1 + the largest of pos[0..n), at most 2^53 - 1; 1 when n
   is 0.  pos may be NULL when n is 0. */
int64_t wp_newvalue_step_pos(const int64_t *pos, size_t n);
/* 3.8, move: n steps in the order of 4.3 (indices 0..n-1); step `from`
   (< n) goes before step `before` (< n), or to the end when `before` ==
   n.  Writes the new order to order[0..n) (a permutation of 0..n-1) and
   returns true, or returns false when the new order is the old one (also
   when before == from, or before == from + 1); then order[] is
   unspecified. */
bool wp_newvalue_step_order(size_t n, size_t from, size_t before, size_t *order);""",
   spec=["2.1", "3.3", "3.6", "3.7", "3.8", "3.9", "1.12#4"], reqs=[
       "partOf through wp_values_part_of (ARCH-1).",
       "(3.6) Same day and part means place.on_day and wp_day_compare == 0 and place.part == part; a place that is null is never the same.",
       "(1.12 step 4) No white space; members in the order day, part, start, at; integers by wp_json_write_int; the day by wp_day_format, written as a JSON string with wp_json_write_string.",
       "(3.8) The cap: min(1 + max, 2^53 - 1) computed without overflow (max can be 2^53 - 1).",
       "(3.8) step_order mirrors harness/reference/steps.py move_step after its checks: remove `from`, insert before `before` (or at the end), compare with the old order.",
       "(CONV-4) On WP_ERR_NO_MEMORY `out` is as it was on entry.",
   ], notin="Reading values or making edits (WO-3.08). Whether the step and the step it was dropped before are visible (WO-3.08, WO-3.12).",
   style=["ARCH-1", "PROOF-1", "MEM-2"],
   checks="harness/ctests/newvalue_test.c with harness/vectors newvalue.tsv: minutes at -10^12, -1, 0, 1440, 1441, 10^12; put_on_day for null and for every (part, start in {-1, 0, 719, 720, 1079, 1080, 1439}) against every target part on the same and another day (expected from reference install.put_on_day's rule); start set and cleared; place and budget JSON byte-equal to the value bytes of reference line.write_line; step pos at n = 0, a gap, a tie, 2^53 - 2 and 2^53 - 1; step_order exhaustive for n <= 6 against reference steps.move_step. Every allocation failing in turn. Covers 1.12, 3.3, 3.6, 3.7, 3.8, 3.9.",
   traps="3.6 keeps `start` only when its part is the target part: a 09:30 task put into the afternoon loses its start; put into the morning of another day keeps it. 3.7 keeps `at`; 3.6 sets it to now. Moving a step before the step right after it changes nothing.")

wo(id="WO-3.08", ms="M3", title="User actions of section 3", builder="sonnet",
   deps=["WO-3.05", "WO-3.06", "WO-3.07"],
   files=["core/src/actions.c", "core/src/actions.h"],
   goal="Each rule of 3.2 to 3.9 as one edit, the rule alone (the caller has made the commit of 0.7 and the test of 0.1).",
   iface="""/* core/src/actions.h: the rules of 3.2-3.9.  Each makes at most one edit
   (1.12), whatever is on the screen. */
#include "edits.h"
#include "items.h"

/* What an action works with.  Owned by the caller (core.h); the action
   reads and writes through the pointers during the call only. */
typedef struct wp_act {
    wp_store *store;
    wp_items *items;  /* the actions call wp_items_get themselves */
    wp_arena *arena;  /* this action's writes and values: NOT store->arena,
                         which wp_edits_make resets.  The caller resets it
                         before each user action. */
    int64_t now;      /* the action's "now" (0.1): wp_hlc_now of one reading */
} wp_act;

/* How an action ended.  edited false: it made no edit (the rule says it
   does nothing, or a cleaned title is empty, or 1.9 ran on a cache read
   error); `outcome` is then WP_EDITS_DROPPED and means nothing.  edited
   true: `outcome` is its edit's. */
typedef struct wp_act_result {
    bool edited;
    wp_edits_outcome outcome;
} wp_act_result;

/* Every function: WP_ERR_OK with *result set, or WP_ERR_NO_MEMORY.
   WP_ERR_NO_MEMORY before the edit: nothing was done (an id may have been
   drawn).  When memory runs out after the edit was made (in
   wp_store_after_action), *result IS set and WP_ERR_NO_MEMORY returned:
   the edit stands (waypoint.h, WP_NO_MEMORY).  Texts are a field's
   content: valid UTF-8 with 0.3 applied, `len` bytes, owned by the caller
   and only read. */

/* 3.2.  `part` -1: created in the To-do view, no place; else on `day` in
   `part` (0..3). */
wp_err wp_actions_create_task(const wp_act *a, const uint8_t *text, size_t len, wp_date day,
                              int part, wp_act_result *result);
/* 3.3. */
wp_err wp_actions_set_title(const wp_act *a, const wp_id *task, const uint8_t *text, size_t len,
                            wp_act_result *result);
wp_err wp_actions_set_icon(const wp_act *a, const wp_id *task, int icon, wp_act_result *result);
wp_err wp_actions_set_priority(const wp_act *a, const wp_id *task, int prio, wp_act_result *result);
wp_err wp_actions_set_length(const wp_act *a, const wp_id *task, int64_t minutes,
                             wp_act_result *result);
/* 3.4, 3.5.  The timer rule is M5's: it adds its writes here. */
wp_err wp_actions_tick(const wp_act *a, const wp_id *task, wp_act_result *result);
wp_err wp_actions_untick(const wp_act *a, const wp_id *task, wp_act_result *result);
wp_err wp_actions_delete_task(const wp_act *a, const wp_id *task, wp_act_result *result);
/* 3.6. */
wp_err wp_actions_put_on_todo(const wp_act *a, const wp_id *task, wp_act_result *result);
wp_err wp_actions_put_on_day(const wp_act *a, const wp_id *task, wp_date day, int part,
                             wp_act_result *result);
/* 3.7.  `start` 0..1439, or -1 to clear. */
wp_err wp_actions_set_start(const wp_act *a, const wp_id *task, int start, wp_act_result *result);
/* 3.8.  `before` NULL: at the end. */
wp_err wp_actions_create_step(const wp_act *a, const wp_id *task, const uint8_t *text, size_t len,
                              wp_act_result *result);
wp_err wp_actions_rename_step(const wp_act *a, const wp_id *step, const uint8_t *text, size_t len,
                              wp_act_result *result);
wp_err wp_actions_tick_step(const wp_act *a, const wp_id *step, wp_act_result *result);
wp_err wp_actions_untick_step(const wp_act *a, const wp_id *step, wp_act_result *result);
wp_err wp_actions_delete_step(const wp_act *a, const wp_id *step, wp_act_result *result);
wp_err wp_actions_move_step(const wp_act *a, const wp_id *step, const wp_id *before,
                            wp_act_result *result);
/* 3.9.  `weekday` 0 Monday .. 6. */
wp_err wp_actions_change_budget(const wp_act *a, int weekday, int64_t minutes,
                                wp_act_result *result);""",
   spec=["@Each action is one edit", "3.1", "3.2", "3.3", "3.4", "3.5", "3.6", "3.7", "3.8", "3.9",
         "1.12#1", "1.12#4"], reqs=[
       "One static helper makes every edit: writes (item, field, value) in a->arena; wp_edits_make(a->store, a->now, writes, n, kept, &outcome, &stamp) with `kept` in a->arena; then always wp_store_after_action(a->store) (the reference runs what is due as soon as the edit returns: storage.py _after_this). M4 adds the undo slots of 7.1 to this helper and M5 the timer rule's writes: keep it the one place.",
       "Values in the form of 1.12 step 4: strings by wp_json_write_string, integers by wp_json_write_int, places and budgets by wp_newvalue_*_json, true, false, null as those bytes. Writes in the order the rule names them: create task: created, title, place (only when part >= 0); create step: task, title, pos.",
       "Read current values with wp_items_get at the start of the action (the rule's reads are of effective values, 1.6). A task or step the snapshot does not have reads as all defaults (wp_record_*_init): the rule still applies (the reference does the same). After the helper returned, do not touch any record pointer: the snapshot may have been reloaded.",
       "wp_items_get returning WP_ERR_CACHE: 1.9, as for an edit: store->due = WP_DUE_REBUILD, wp_store_after_action, result {edited false}.",
       "(3.1, 3.2, 3.3, 3.8) Titles: wp_title_clean of the text; empty: nothing (no id drawn).",
       "(3.2, 3.8, waypoint.h wp_random) A new id: one call of host random.bytes for 8 bytes, wp_id_generate with 't' or 's', after the title is known not to be empty and before the edit.",
       "(3.2) created = now; place {day, part, start -1, at now}.",
       "(3.3) set_length writes len = wp_newvalue_minutes(minutes). set_icon writes wp_values_icon_name(icon). set_priority writes prio.",
       "(3.4, 3.5) tick: done = now. untick: done = null. delete: deleted = true.",
       "(3.6) put_on_todo: place = null. put_on_day: wp_newvalue_put_on_day; same: nothing.",
       "(3.7) The place is null: nothing. Else place = wp_newvalue_start(place, start).",
       "(3.8) create_step: pos = wp_newvalue_step_pos over the pos of wp_lists_steps of the task (a task not in the snapshot or not visible has none: pos 1). rename: title. tick/untick: done true/false. delete: deleted true. move: the order of 4.3 of the step's task (task_index of the step; SIZE_MAX: nothing); the step not in it, `before` given and not in it, or before == step: nothing; wp_newvalue_step_order false: nothing; else one edit writing pos = 1, 2, ... to every step in the new order (1.12 step 1 drops the unchanged ones).",
       "(3.9) The budget of the snapshot with [weekday] = wp_newvalue_minutes(minutes), written whole.",
   ], notin="Which control was used and whether it is shown (WO-3.12); the commit of 0.7 (WO-3.11); undo slots (M4); the timer rule (M5); 3.10 (M2, folderchange.c).",
   style=["ARCH-1", "MEM-1", "TIME-5", "CONV-5"],
   checks="harness/ctests/actions_test.c on the H11 fakes with harness/vectors actions.tsv: for each action, a setup (lines applied first), the action with its arguments, now and forced random bytes, run on reference/storage.py App's rule method (create_task, set_title, set_icon, set_priority, set_length, tick, untick, delete, put_on_todo, put_on_day, set_start, create_step, rename_step, tick_step, untick_step, delete_step, move_step, change_budget); expected: the bytes appended to the own log (byte for byte), edited and outcome, the random calls made. Every 'does nothing' case of the spec; behind (own log changed behind the app), refused (a planted line with c = 2^53 - 1), failed (append fails), rebuilt (cache transaction fails); a cache read error during wp_items_get; every allocation failing in turn (no leak; the edit is made or not, never half). Covers 1.12, 3.1-3.9.",
   traps="wp_edits_make resets store->arena: writes, values and the kept array must live in a->arena. The snapshot can be reloaded by wp_store_after_action (a read pass): copy what you need (ids by value) before the helper. A move writes pos to every step of the new order, not only to the moved one; step 1 of 1.12 drops the unchanged writes (hint MoveStepWritesTheMovedStepOnly in harness/compare/hints.json is a planted bug).")

wo(id="WO-3.09", ms="M3", title="Fields: dirty content, what a field shows, the input test",
   builder="sonnet", deps=["WO-3.04", "WO-3.05", "WO-3.06"],
   files=["core/src/fields.c", "core/src/fields.h"],
   goal="The state of 0.7 and its pure parts: which fields are dirty with what content, what a field shows, whether a change is input, and the discards; committing is WO-3.11's.",
   iface="""/* core/src/fields.h: the fields of 0.7. */
#include "views.h"
#include "items.h"

/* One dirty field.  `content` is owned by the slot: valid UTF-8 with 0.3
   applied, and for a number field 0 to 4 ASCII digits; not NUL-terminated. */
typedef struct wp_fields_slot {
    bool dirty;
    wp_field field;  /* the field, as wp_fields_plain gives it */
    wp_buf content;
} wp_fields_slot;

/* One slot per create input and for the field of 6.5, and one for the
   field that edits an existing value (TITLE, LENGTH, STEP_TITLE, BUDGET):
   0.7 allows at most one of those to be dirty at a time. */
typedef struct wp_fields {
    wp_fields_slot existing;
    wp_fields_slot create_task[WP_PART_COUNT];
    wp_fields_slot create_todo;
    wp_fields_slot create_step;
    wp_fields_slot minutes_spent;
} wp_fields;

void wp_fields_init(wp_fields *fields);       /* nothing dirty; allocates nothing */
void wp_fields_free(wp_fields *fields);       /* frees every slot's buffer */
/* A deep copy (wp_test_clone).  `copy` is uninitialised memory; on
   WP_ERR_NO_MEMORY it is left initialised and empty. */
wp_err wp_fields_copy(wp_fields *copy, const wp_fields *fields);

bool wp_fields_existing(wp_field_kind kind); /* TITLE, LENGTH, STEP_TITLE, BUDGET */
bool wp_fields_number(wp_field_kind kind);   /* LENGTH, BUDGET, MINUTES_SPENT */
/* The field as the core keys it: `item` and `index` zeroed where the kind
   uses none; TITLE, LENGTH and CREATE_STEP named with the task of the
   open task view get an all-zero item.  One named with another task keeps
   it, and is then never shown. */
wp_field wp_fields_plain(wp_field field, const wp_ui *ui);
bool wp_fields_equal(wp_field a, wp_field b); /* kind, item bytes, index */

/* The (plain) field is on the screen: CREATE_TASK in the Day view,
   CREATE_TODO in the To-do view, BUDGET in Settings; TITLE, LENGTH,
   CREATE_STEP with an all-zero item while a task view is open; STEP_TITLE
   when its step is a visible step of the open task's view (visible, and
   its task_index is the open task's index); MINUTES_SPENT when `question`
   (6.5; M3 passes false). */
bool wp_fields_shown(wp_field field, const wp_ui *ui, const wp_items *items, bool question);

/* Append what the (plain) field shows (0.7): its dirty content; else, for
   a field that edits an existing value, that value (a title as it is; a
   length or budget in plain decimal digits, "0" for 0; a task or step not
   in the snapshot reads as its defaults); else nothing (the create inputs
   and 6.5's field are empty when not dirty). */
wp_err wp_fields_content(wp_buf *out, const wp_fields *fields, wp_field field, const wp_ui *ui,
                         const wp_items *items);

/* Append what the field holds when an ordinary text field would hold
   `text` (`len` bytes, as the shell passed it): wp_input_clean (0.3),
   then for a number field the filter of 0.7 (wp_numfield_filter). */
wp_err wp_fields_entered(wp_buf *out, wp_field_kind kind, const uint8_t *text, size_t len);

/* 0.7, the test, for the (plain) field: `content` cleaned by 0.3 (not
   filtered) differs from `was`.  `was`: with `before` (has_before true)
   wp_fields_entered(before); without, wp_fields_content when the field is
   shown (`shown`), else "".  `scratch` holds the texts compared. */
wp_err wp_fields_is_input(const wp_fields *fields, wp_field field, const uint8_t *content,
                          size_t len, bool has_before, const uint8_t *before, size_t before_len,
                          bool shown, const wp_ui *ui, const wp_items *items, wp_arena *scratch,
                          bool *input);

/* Input in the (plain, shown) field, after the 0.7 commit of another
   field: the new content is wp_fields_entered(content); `was` is
   wp_fields_entered(before) with `before`, else wp_fields_content.  The
   field becomes dirty with the new content when it is dirty already or
   the new content differs from `was`; otherwise nothing.  The new content
   is built first and swapped in: on WP_ERR_NO_MEMORY nothing changed. */
wp_err wp_fields_input(wp_fields *fields, wp_field field, const uint8_t *content, size_t len,
                       bool has_before, const uint8_t *before, size_t before_len,
                       const wp_ui *ui, const wp_items *items, wp_arena *scratch);

/* The slot of a dirty (plain) field, or NULL when it is not dirty.  The
   pointer is valid until the next call that changes `fields`. */
const wp_fields_slot *wp_fields_dirty(const wp_fields *fields, wp_field field);
/* The dirty field that edits an existing value: true and *field, or false. */
bool wp_fields_existing_dirty(const wp_fields *fields, wp_field *field);
/* The field is no longer dirty (its buffer keeps its memory, MEM-7). */
void wp_fields_clean(wp_fields *fields, wp_field field);

/* 0.7 discards. */
void wp_fields_discard_task_view(wp_fields *fields); /* TITLE, LENGTH, STEP_TITLE, CREATE_STEP */
void wp_fields_discard_all(wp_fields *fields);       /* entering "Folder unavailable" (1.10) */
/* A dirty STEP_TITLE whose step is no longer a visible step of the open
   task's view, and MINUTES_SPENT when not `question`. */
void wp_fields_discard_gone(wp_fields *fields, const wp_ui *ui, const wp_items *items, bool question);""",
   spec=["0.7", "0.3"], reqs=[
       "Mirror harness/reference/fields.py: field_shown, _plain, field_content, _entered, is_input, and steps 7 to 9 of field_changed, exactly. Its comments name the clauses of 0.7 each line implements.",
       "(0.7) A number field's content after input is the filtered text; input whose characters are all dropped is still input (the test compares the cleaned, unfiltered text with `was`), though the content stays as it was and the field is not made dirty by it.",
       "(0.7) Input that had to wait: `was` is the entered form of `before`, whatever the field shows now.",
       "The existing slot holds at most one field: wp_fields_input on a field that edits an existing value while another one is dirty is a programmer error (WP_ASSERT; the caller commits it first).",
       "(MEM-2) Contents have no length limit (a title is cut only when committed, 3.1); they grow through wp_buf.",
       "(CONV-4) Every function that can fail leaves `fields` as it was: build the new content in a fresh buffer, then swap buffers and free the old one.",
       "wp_fields_plain: for CREATE_TODO, CREATE_STEP (with all-zero or open item), TITLE, LENGTH, MINUTES_SPENT index is 0; for kinds without an item the item is all zero.",
   ], notin="Committing a field and the commit before another action (WO-3.11). Checking the arguments the shell passed (WO-3.11). The field of 6.5 being shown (M5 passes `question`).",
   style=["ARCH-1", "MEM-1", "MEM-2", "MEM-7", "CONV-5"],
   checks="harness/ctests/fields_test.c with harness/vectors fields.tsv: from reference fields.py on random states (lines for the snapshot, a wp_ui, dirty fields) and events: is_input, the dirty content after input, wp_fields_content for every field kind, shown, plain; the 0.7 edge cases (a number field input of only letters, input equal to the content, input that waited with a stale `before`, a field named with another task, a step title of an invisible step); discards; copy; every allocation failing in turn leaves the fields unchanged (compare a deep dump before and after). Covers 0.3, 0.7.",
   traps="Compare the cleaned but unfiltered content with `was` in the input test, and the filtered content with `was` when deciding dirty: they differ for a number field (hint InputThatChangesNothingMakesDirty). A field that is dirty stays dirty whatever its new content, even the old value. A pointer from wp_fields_dirty dies at the next change of `fields`: copy the content (or use it before) when a commit may clean the slot.")

wo(id="WO-3.10", ms="M3", title="The screen of what M3 shows", builder="sonnet",
   deps=["WO-3.04", "WO-3.05", "WO-3.06", "WO-3.09"],
   files=["core/src/screen.c", "core/src/screen.h"],
   goal="A wp_screen built from the store, the views, the fields and the snapshot: views, days, lists, cards, the task view with its steps and fields, Settings.",
   iface="""/* core/src/screen.h: the wp_screen of waypoint.h built from the state.
   Later milestones add their parts here (M4: day line, panel, undo lines;
   M5: timer controls, timer display, the question, next_change of 6.5;
   M6: notes). */
#include "fields.h"

/* What a screen is built from; every pointer is the caller's and is only
   read during the call (store: its cache is read). */
typedef struct wp_screen_in {
    wp_store *store;
    const wp_ui *ui;
    const wp_fields *fields;
    const wp_items *items;   /* loaded by the caller (wp_items_get) */
    int64_t now;             /* wp_hlc_now of the clock reading of this screen */
    bool clock_in_range;     /* that reading was 0 <= t < 2^53 (0.1) */
} wp_screen_in;

/* Fill *out with what is shown.  Every text and array is allocated in
   `arena` (the caller's, reset by the caller before; wp_screen_now uses
   core->shown): the screen points into no other memory, so it stays valid
   when the snapshot is reloaded or store->arena reset.  WP_ERR_CACHE:
   reading N (1.9) or (L, C) (1.11) failed; WP_ERR_NO_MEMORY.  On error
   *out is unspecified. */
wp_err wp_screen_build(const wp_screen_in *in, wp_arena *arena, wp_screen *out);""",
   spec=["10.2", "10.6", "10.7", "4.4", "1.14", "@\"Cannot use this folder\" is shown"], reqs=[
       "Start from an all-zero wp_screen (waypoint.h: members of what is not shown or not open are zero).",
       "view = ui->view. banner = WP_LABEL_UNAVAILABLE when store->unavailable, else NULL. can_edit = !store->unavailable. Every wp_input: content NUL-terminated (wp_fields_content), enabled = can_edit.",
       "(10.2) Day view: day = wp_day_format(ui->day); weekday = wp_day_weekday_name(wp_day_weekday); date = wp_day_long_text; day_line = {\"\", plain, false} (M4 fills 5.2 and 5.3); four parts always, heading wp_labels_part, cards of wp_lists_day, create = the CREATE_TASK field of that part.",
       "(4.1) To-do view: only the groups with count > 0, heading wp_labels_group, cards; create_todo = the CREATE_TODO field.",
       "Settings: budgets[i] = the BUDGET field i; folder = store->folder; damaged_lines = wp_fmt_damaged(N) when N (wp_cache_damaged) >= 1; clock_warning = WP_LABEL_CLOCK_WRONG when wp_hlc_clock_wrong(L of wp_entries_newest, now); folder_error = WP_LABEL_FOLDER_ERROR when store->folder_error. These are read only in Settings.",
       "(10.7, 4.4, 10.6) A card: task id, icon (the record's static name), title (NUL-terminated copy), ticked = done, priority = wp_labels_priority, texts in order: start text (wp_fmt_time_of_day) when start >= 0; length text (wp_fmt_minutes) when len > 0; step text (wp_labels_steps of steps_done, steps_visible) when steps_visible > 0; each {text, WP_COLOUR_PLAIN, false}. timer WP_TIMER_NONE, timer_display NULL, length_undo zero (later milestones).",
       "(10.7) Task view, when ui->task_open and the task is a visible task of the snapshot: task = its card; task_title, task_length, create_step = those fields; task_has_start_control = place.on_day; task_start = start (or -1); steps = wp_lists_steps of the task: {step id, title = its STEP_TITLE field, ticked = done}. If ui->task_open but the task is not visible (the caller refreshes before, so this is a programmer error): WP_ASSERT.",
       "next_change: INT64_MAX, except in Settings while the clock warning is shown and clock_in_range: L - 600000.",
       "Card arrays and texts are allocated once per screen (no growth while pointers are handed out: MEM-1).",
   ], notin="Reading the clock, refreshing, loading the snapshot (the caller, WO-3.12). The day line, offers, undo lines (M4); timer controls, the question (M5); notes (M6).",
   style=["MEM-1", "ARCH-1", "PERF-2"],
   checks="harness/ctests/screen_test.c with harness/vectors screen.tsv: states from the reference (setup lines, the view state, dirty fields, unavailable and folder error flags, N, a planted far-ahead line for 1.14) and the expected screen() of the reference under the M3 projection of H13b, as canonical JSON; the test serialises the wp_screen with harness/ctests/screen_json.h (by the test author) and compares the text. Every allocation failing in turn. Covers 1.14 (shown), 4.1, 4.2, 4.4, 10.2, 10.6, 10.7 (cards and task view without timer, note and undo).",
   traps="A title may hold U+0000 (a line from another writer with \\u0000): copy title_len bytes and add the NUL; the shell then sees the text cut there, which the M3 projection expects (docs/PLAN.md, M3 ambiguities). Never strlen a record's title. The step text counts visible steps only. wp_fmt_minutes takes int64_t.")

wo(id="WO-3.11", ms="M3", title="The frame of a user action, and field events", builder="sonnet",
   deps=["WO-3.04", "WO-3.06", "WO-3.08", "WO-3.09"],
   files=["core/src/core.h", "core/src/ui.c", "core/src/ui.h", "core/src/api_fields.c",
          "core/src/api_store.c", "core/src/test_entries.c"],
   extra_checks=["api_store", "test_entries", "golden",
                 "harness/tests/test_sim_core.py",
                 "harness/tests/test_replay.py::test_store_on_the_core"],
   goal="What every user action does around its rule (0.1, 0.7): checks, refresh, folder error, the commit before it, the commit itself; wp_field_changed and wp_field_enter; the core's new state made, copied and freed.",
   iface="""/* core/src/core.h (replaces the M2 text) */
#include "store.h"
#include "items.h"
#include "views.h"
#include "fields.h"

struct wp_core {
    wp_arena *self;     /* the arena this struct was allocated from */
    wp_store store;
    wp_items items;     /* the snapshot (items.c), with its own arenas */
    wp_ui ui;           /* views.c */
    wp_fields fields;   /* fields.c; each dirty content owns its buffer */
    wp_arena *act;      /* one user action's writes (wp_act.arena); reset at
                           the start of each user action, the commit of 0.7
                           being one of its own */
    wp_arena *shown;    /* the last screen's memory; reset only by wp_screen_now */
    wp_screen screen;   /* the last screen; points into `shown` */
};

/* core/src/ui.h: the frame of every user action (0.1, 0.7).  Every
   function: WP_ERR_OK or WP_ERR_NO_MEMORY (cache errors are handled
   inside by 1.9); after any of them look at store.exit. */
#include "core.h"
#include "actions.h"

/* The start of every entry point: store.exit when the app has ended;
   wp_store_ensure_cache; reset store->arena; then wp_ui_refresh.  Returns
   WP_OK to go on, else the status to return. */
wp_status wp_ui_begin(wp_core *core);
/* The status an entry point returns after `e`: store.exit if the app has
   ended, WP_NO_MEMORY for WP_ERR_NO_MEMORY, else WP_OK. */
wp_status wp_ui_status(const wp_core *core, wp_err e);
/* The snapshot, now: wp_items_get; on WP_ERR_CACHE 1.9 (store->due =
   WP_DUE_REBUILD, wp_store_after_action) and one more wp_items_get.
   *ok false when the caller must stop: the second load failed too, or
   the app ended. */
wp_err wp_ui_items(wp_core *core, bool *ok);
/* A wp_act for a new user action: resets core->act, reads the clock once
   (wp_hlc_now). */
wp_act wp_ui_act(wp_core *core);
/* What happens by itself, M3's part (reference views.py refresh): see the
   requirements.  Later milestones add theirs here. */
wp_err wp_ui_refresh(wp_core *core);
/* 0.7: commit the (plain) field: its action once, with its content, as a
   user action of its own.  Not dirty: nothing.  *stopped true when 1.12
   stopped at step 2 or 3 (the field stays dirty); else the field is
   clean afterwards. */
wp_err wp_ui_commit(wp_core *core, wp_field field, bool *stopped);
/* The start of a user action, after wp_ui_begin and the argument checks:
   store->folder_error = false (3.10: "until the user's next action");
   commit the dirty field that edits an existing value unless it is
   `field` (NULL: none), then refresh.  *go_on false when the action must
   not be carried out: that commit stopped at step 2 or 3, or the app
   ended. */
wp_err wp_ui_action(wp_core *core, const wp_field *field, bool *go_on);
/* Checks of a wp_field (waypoint.h WP_INVALID_ARGUMENT): true when valid. */
bool wp_ui_field_valid(const wp_field *field);

/* api_fields.c implements, from waypoint.h exactly as declared there:
   wp_field_changed, wp_field_enter.
   api_store.c: wp_open and wp_close make and free the new state;
   wp_change_folder_tapped and wp_change_folder go through the frame.
   test_entries.c: wp_test_clone copies the new state. */""",
   spec=["0.1", "0.7", "@10.1"], reqs=[
       "Order in every entry point that is a user action: (1) store.exit set: return it; (2) argument checks: WP_INVALID_ARGUMENT, nothing done (not even a refresh); (3) wp_ui_begin; (4) the entry point's own test that it is input (wp_field_changed only); (5) wp_ui_action; (6) the control test; (7) the rule; (8) wp_ui_refresh; (9) wp_ui_status.",
       "wp_ui_refresh (reference views.py refresh, M3's part): store.exit set: nothing. wp_ui_items (not ok: stop here). store->unavailable: wp_fields_discard_all. A task view open whose task is not a visible task of the snapshot: wp_views_close_task and wp_fields_discard_task_view. wp_fields_discard_gone(question false). M4, M5, M6 add the panel, the note, the question and the undo slots.",
       "wp_ui_commit by kind (reference fields.py _commit), each through actions.h with wp_ui_act: TITLE set_title(ui.task); STEP_TITLE rename_step(item); CREATE_TODO create_task(part -1); CREATE_TASK create_task(ui.day, index); CREATE_STEP create_step(ui.task); LENGTH, BUDGET: wp_numfield_value of the content, empty: no action, else set_length(ui.task) / change_budget(index); MINUTES_SPENT: never dirty in M3 (WP_ASSERT; M5 adds 6.5). stopped = edited and outcome BEHIND or REFUSED; not stopped: wp_fields_clean. The content is read from the slot before the action and the slot is not changed during it.",
       "wp_field_changed: content NULL or !wp_ui_field_valid: WP_INVALID_ARGUMENT. Then wp_ui_begin; plain = wp_fields_plain; wp_fields_is_input (shown = wp_fields_shown(plain, question false)); not input: WP_OK, nothing more (it is not a user action: folder_error stays). wp_ui_action(&plain) (go_on false: stop); usable = !store->unavailable and wp_fields_shown(plain); not usable: nothing more; else wp_fields_input. `before` NULL: has_before false.",
       "wp_field_enter: !wp_ui_field_valid: WP_INVALID_ARGUMENT. wp_ui_begin; plain; wp_ui_action(&plain) (go_on false: stop); not usable (as above): stop; kind != MINUTES_SPENT: wp_ui_commit(plain); wp_ui_refresh.",
       "wp_ui_field_valid: kind inside the enum; BUDGET index 0..6; CREATE_TASK index 0..3; STEP_TITLE item a step id (wp_api_values_step_id); TITLE, LENGTH, CREATE_STEP item all zero or a task id; other kinds: item and index not looked at.",
       "wp_open: after wp_store_open succeeded: wp_items_init, wp_fields_init, two new arenas (act, shown), wp_views_init(ui, today) with today = wp_day_today(local_date) (10.1). Any failure: free all, WP_NO_MEMORY, *core NULL. wp_close: wp_fields_free, wp_items_free, free both arenas, then what M2 frees.",
       "wp_change_folder_tapped and wp_change_folder: exit; folder NULL: WP_INVALID_ARGUMENT; wp_ui_begin; wp_ui_action(NULL) (go_on false: stop); no control test yet (WO-3.12 adds it with wp_show_view, so the M2 checks that call these without going to Settings keep passing here); then as in M2 (tapped: nothing more; change: wp_folderchange_run with the action's now, then wp_store_after_action); wp_ui_refresh unless the app ended; status.",
       "wp_folder_changed and wp_thirty_seconds_passed: wp_ui_begin replaces the M2 prologue; then as in M2; then wp_ui_refresh when the app has not ended.",
       "wp_test_clone: the copy gets wp_items_init (no snapshot: it loads its own), the same ui by value, wp_fields_copy, new act and shown arenas; on failure free all. The section-1 texts of wp_test_store_shown come from labels.h (ARCH-1).",
       "WP_NO_MEMORY (waypoint.h): an edit made stays made and its field is clean; the view state is changed only by wp_views_* calls, which cannot fail, after the step that can fail.",
   ], notin="The controls of section 3 and 10.2 and wp_screen_now (WO-3.12). The panel, notes, the question, undo (later milestones).",
   style=["ARCH-1", "ARCH-2", "CONV-5", "MEM-4", "TIME-2"],
   checks="harness/ctests/ui_test.c on the H11 fakes with harness/vectors ui.tsv: field event sequences from reference fields.py (field_changed with and without before, field_enter) interleaved with read passes and the faults that stop a commit (own log changed behind the app, a planted stamp-limit line, append failing): after each event the own log's bytes, every dirty content (through fields.h) and folder_error equal the reference's; WP_INVALID_ARGUMENT for every bad field and NULL content with nothing done; every allocation failing in turn (an edit is either made with its field clean, or not made; no leak). api_store_test.c, test_entries_test.c and golden still pass; the store simulator and the WaypointStore replay still pass. Covers 0.1, 0.7, 10.1.",
   traps=M3_ARENAS + " The commit of 0.7 is a user action of its own: its own now, its own act arena reset, its own wp_store_after_action (inside the actions). After any commit or action re-get the snapshot (wp_ui_items) before reading a record. wp_field_changed that is not input must not clear folder_error. Validation comes before wp_ui_begin: an invalid call changes nothing, not even by refreshing.")

wo(id="WO-3.12", ms="M3", title="Controls, wp_time_passed and wp_screen_now", builder="sonnet",
   deps=["WO-3.10", "WO-3.11"],
   files=["core/src/api_ui.c", "core/src/api_store.c"],
   extra_checks=["api_store", "test_entries", "golden",
                 "harness/tests/test_compare_core.py::test_m3_on_the_core",
                 "harness/tests/test_compare_core.py::test_every_function_of_the_header_is_in_the_library",
                 "harness/tests/test_sim_core.py"],
   goal="Every remaining entry point of waypoint.h, so a shell links against the real core: navigation and the actions of section 3 through the frame of WO-3.11, the controls of later milestones as controls not shown yet, wp_time_passed and wp_screen_now.",
   iface="""/* core/src/api_ui.c implements, from waypoint.h exactly as declared
   there:
     10.2:  wp_show_view, wp_show_previous_day, wp_show_next_day,
            wp_show_today, wp_open_task, wp_close_task, wp_open_panel,
            wp_close_panel, wp_open_note, wp_close_note;
     3:     wp_set_icon, wp_set_priority, wp_tick, wp_untick,
            wp_delete_task, wp_put_on_todo, wp_put_on_day, wp_set_start,
            wp_clear_start, wp_tick_step, wp_untick_step, wp_delete_step,
            wp_move_step;
     later: wp_move_to_next_day, wp_start_timer, wp_stop_timer,
            wp_still_working, wp_stop_now, wp_save_minutes_spent, wp_undo,
            wp_use_usual, wp_keep_length;
     10:    wp_time_passed, wp_screen_now. */""",
   spec=["0.1", "10.2", "10.7", "3.6", "3.7"], reqs=[
       "Every control: the order of WO-3.11 (exit; argument checks; wp_ui_begin; wp_ui_action(NULL); control test; rule; wp_ui_refresh; status). After wp_views_* returned true (a task view closed): wp_fields_discard_task_view.",
       "Argument checks (waypoint.h WP_INVALID_ARGUMENT): view in the enum; task ids by wp_api_values_task_id, step ids (and a non-NULL `before`) by wp_api_values_step_id; day by wp_api_values_day; part 0..3; start 0..1439; prio 0..3; icon non-NULL and wp_values_icon_index >= 0 (by strlen); undo field in its enum and stamp.d 16 lowercase hex and a NUL.",
       "Control tests (reference views.py _control). 'Card shown' = the task is the open task view's, or a visible task the view shows: in the Day view on ui.day (place.on_day, same day), in the To-do view with no place; none in Settings. Editing controls (all of section 3 and every later control) are not shown in 'Folder unavailable' mode.",
       "show_view: always (wp_views_go(view, ui.day)). previous/next day, today: ui.view == DAY (today: wp_views_go(DAY, wp_day_today of local_date)). open_task: card shown. close_task: the open task view is `task`'s. open_panel: shown only when the day shown has offers (5.3, M4): not in M3, so nothing after the frame. close_panel: ui.panel. open_note: shown only for a tappable note (8.4, M6): not in M3. close_note: the opened note is `task`'s.",
       "set_icon, set_priority, delete_task: the open task view is `task`'s. tick / untick: card shown and done is null / not null. put_on_todo, put_on_day: card shown. set_start, clear_start: the open task view is `task`'s and its place is on a day. tick_step / untick_step: a task view is open, the step is a visible step of its task, and its done is false / true. delete_step: a visible step of the open task. move_step: the step and (if given) `before` are visible steps of the open task.",
       "Rules through actions.h with wp_ui_act (icon by wp_values_icon_index; clear_start is set_start(-1)).",
       "Later controls (wp_move_to_next_day, wp_start_timer, wp_stop_timer, wp_still_working, wp_stop_now, wp_save_minutes_spent, wp_undo, wp_use_usual, wp_keep_length): after the frame, their control is not shown (M3's screen shows no offers, timer controls, question, undo offers or notes): nothing more. Their milestones replace the control test and add the rule.",
       "wp_change_folder_tapped and wp_change_folder (api_store.c, made by WO-3.11): add their control test, ui.view == WP_VIEW_SETTINGS, after wp_ui_action. This one change in api_store.c is allowed here (the file is in this work order's list).",
       "wp_time_passed: exit; wp_ui_begin (it refreshes); status. (M4 adds 7.4 and 9.1.)",
       "wp_screen_now: store.exit set: NULL. wp_ui_begin not WP_OK: NULL. wp_ui_items (not ok: NULL). One clock reading r; now = wp_hlc_now(r); in range = (r == now). wp_arena_reset(core->shown); wp_screen_build into core->screen; WP_ERR_CACHE: 1.9 (due rebuild, wp_store_after_action), then wp_ui_refresh and one more build; exit or any error: NULL. Else &core->screen.",
   ], notin="The rules of the later controls (M4: 5.6, 7.3; M5: section 6; M6: 8.5). Anything about the shell.",
   style=["ARCH-1", "ARCH-2", "MEM-4"],
   checks="harness/ctests/api_ui_test.c on the H11 fakes: every entry point with each invalid argument (WP_INVALID_ARGUMENT, nothing done: the own log, the dirty fields and the view unchanged); after an exit status every entry point returns it and wp_screen_now returns NULL; every allocation failing in turn across a scripted session (no leak; WP_NO_MEMORY keeps the core usable); wp_change_folder outside Settings does nothing. api_store_test.c and test_entries_test.c go to Settings (wp_show_view) before wp_change_folder, and so does the store simulator's adapter (harness/sim/core.py). Through H5b and H12: " + M3_DIFF + " test_every_function_of_the_header_is_in_the_library: every function declared in waypoint.h is defined in libwaypoint (nm). Covers 0.1, 0.7, 2.6, 3.2-3.9, 4.1-4.4, 10.1, 10.2, 10.6, 10.7.",
   traps=M3_ARENAS + " The task view of a task closes by itself only in refresh, after the action: a control test reads the state as it is after the commit of 0.7 and its refresh. 'Card shown' includes the open task view's card. wp_screen_now is not a user action: it never clears folder_error. The step of tick_step must be a visible step of the OPEN task view's task, not just any visible step.")



# ---- M4: day fit, undo, midnight (docs/PLAN.md "M4 decomposition") --------
#
# Memory map added by M4 (D-M4-3, D-M4-6):
#   core->undo    the undo slots of 7.1: a sorted array in a wp_buf, each
#                 slot owning its before/after JSON in a wp_buf of its own.
#   core->today   the local date read by the last wp_ui_refresh.

M4_ARENAS = (M3_ARENAS + " M4 adds core->undo (the slots of 7.1; each slot owns its JSON in a "
             "wp_buf; memory only, never on disk) and core->today (the local date of the last "
             "refresh). Offers and undo lines are computed per call into the arena the caller "
             "names; nothing of them is kept between calls.")

M4_DIFF = ("harness/tests/test_compare_core.py::test_m4_on_the_core: the layer 3 comparison of the "
           "core against the reference under the M4 scope (H13c: harness/compare/scope.py), on "
           "the first sequences of the corpus, every file of harness/tests/regressions the scope "
           "admits, and a Hypothesis budget.")

wo(id="WO-4.02", ms="M4", title="Free time and offers of a day", builder="haiku",
   deps=["WO-4.01", "WO-3.03"],
   files=["core/src/offers.c", "core/src/offers.h"],
   goal="5.1 and 5.3 over the records of the snapshot: the free minutes of any day, and the offers of a day in the order of 5.5 with their texts from fit.c.",
   iface="""/* core/src/offers.h: "does the day fit" (5.1, 5.3-5.5) over decoded
   records.  Pure: no cache, no clock, no host.  The caller gives the
   records (wp_items), today and this install's run (ownrun.h). */
#include "fit.h"
#include "record.h"

/* 5.1: budget[weekday of `day`] minus the sum of `len` of the tasks with
   visible true whose place is on `day` (place.on_day and the same day),
   done or not.  Can be far below -1440: int64_t. */
int64_t wp_offers_free(const wp_task_rec *tasks, size_t n, const int budget[7], wp_date day);

/* One offer of the panel (5.3, 5.4). */
typedef struct wp_offers_offer {
    size_t task;        /* index into `tasks` */
    const char *first;  /* 5.4 first line, NUL-terminated, in `arena` */
    bool first_amber;   /* "is still N over" */
    const char *second; /* 5.4 "<weekday> would be N over", or NULL */
    bool blue;          /* the Move button is primary */
} wp_offers_offer;

/* 5.3-5.5: the offers of `day`, in the order of 5.5, allocated in
   `arena`.  `today` is the local date (0.1).  `run_task` and `run_len`:
   the `task` of this install's run (2.4) as bytes, any string; NULL when
   the run is null.  *list NULL when *count is 0.  WP_ERR_NO_MEMORY: *list
   and *count untouched. */
wp_err wp_offers_list(const wp_task_rec *tasks, size_t n, const int budget[7], wp_date day,
                      wp_date today, const uint8_t *run_task, size_t run_len, wp_arena *arena,
                      const wp_offers_offer **list, size_t *count);

/* True when the task with id `task` (17 characters) is in `list`. */
bool wp_offers_has(const wp_offers_offer *list, size_t count, const wp_task_rec *tasks,
                   const wp_id *task);""",
   spec=["5.1", "5.3", "5.4", "5.5"], reqs=[
       "(5.1) Load counts every task with visible true and place.on_day on the same day (wp_day_compare == 0), done or not; invisible tasks never count. Sum in int64_t.",
       "(5.3) No offers when wp_day_compare(day, today) < 0, when day is 9999-12-31 (wp_day_next returns false) or when free(day) >= 0.",
       "(5.3) A task is offered when visible, on `day`, done false, place.start == -1, len > 0, and not the run's task: run_task != NULL, run_len == 17 and memcmp(run_task, task.id.text, 17) == 0 excludes it (a run task of any other length or bytes excludes nothing).",
       "(5.4) free(day) and free(day + 1) computed once per call, not per offer. Texts through wp_fit_offer_lines (ARCH-1) into one scratch wp_buf, then copied NUL-terminated into `arena`; the scratch buffer is freed before returning, also on failure.",
       "(5.5) Order with qsort over an array of {wp_fit_order, index} by wp_fit_offer_cmp (no qsort_r).",
       "wp_offers_has compares the 17 characters of the id (memcmp), never strcmp on a record title.",
       "One pass over the tasks per list (PERF-2).",
   ], notin="Reading the snapshot or the own run (the callers). The panel, the day line on the screen (WO-4.07). Move (WO-4.05).",
   style=["ARCH-1", "PERF-2", "MEM-1", "MEM-2"],
   checks="harness/ctests/offers_test.c with harness/vectors offers.tsv (reference Install.free and Install.offers on random task sets: equal len and id ties, done, deleted, untitled, start set, len 0, tasks on the next day, budgets 0 and 1440, today before, on and after the day, the day 9999-12-31, a run on an offered task and a run task that is not a task id); every allocation failing in turn leaves *list and *count untouched and leaks nothing. Covers 5.1, 5.3, 5.4, 5.5, M1b, M1c.",
   traps="Done tasks count in the load but are never offered. A task on the next day changes free(D + 1) and so the second line and the colour. Today is not the day shown: the panel of a past day is empty even when it is over.")

wo(id="WO-4.03", ms="M4", title="This install's run", builder="haiku",
   deps=[],
   files=["core/src/ownrun.c", "core/src/ownrun.h"],
   goal="The effective `run` of this install's run item (2.4), decoded: the one place the core reads it (5.3 now, the timer of M5 later).",
   iface="""/* core/src/ownrun.h: this install's run (2.4). */
#include "store.h"

/* The effective `run` (1.6) of the item "r" + store->install_id.
   *running false when it is null.  Otherwise *task and *task_len are its
   `task` string decoded (any string, also one holding U+0000), copied into
   `arena`, and *start is its `start`.  WP_ERR_CACHE: reading the cache
   failed (the caller applies 1.9).  WP_ERR_NO_MEMORY.  On error the
   out-parameters are untouched. */
wp_err wp_ownrun_get(wp_store *store, wp_arena *arena, bool *running, const uint8_t **task,
                     size_t *task_len, int64_t *start);""",
   spec=["2.4", "1.6"], reqs=[
       "(1.6) The value through wp_effective_value with item \"r\" followed by the 16 characters of store->install_id (17 bytes) and field \"run\" (ARCH-1: it already applies wp_values_allowed and the default null).",
       "Parse it with wp_json_parse in `arena`; find `task` and `start` by member name (any order); `task` is the decoded string of the node (doc->strings, as record.c reads strings); `start` through wp_values_int.",
       "An empty `task` string gives *task pointing to a static \"\" with *task_len 0 and allocates nothing.",
       "Never pass store->arena unless the caller gave it: the caller decides what the result outlives.",
   ], notin="Any timer rule (M5). Which tasks are offered (WO-4.02).",
   style=["ARCH-1", "MEM-4", "MEM-6"],
   checks="harness/ctests/ownrun_test.c on a cache made with wp_cache_create and filled with wp_entries_apply (vectors ownrun.tsv from reference Install.own_run): no entry; null; a run on a task id; on a string that is not a task id, on \"\" and on a string with \\u0000; a value that is not allowed (default null); a run of another install id (not this one's); a cache read failing (WP_ERR_CACHE, out-parameters untouched); every allocation failing in turn. Covers 2.4, 1.6.",
   traps="The item id is \"r\" plus the install id, 17 bytes, not NUL-terminated in the call: pass the length. A `task` holding \\u0000 must keep its length (never strlen).")

wo(id="WO-4.04", ms="M4", title="Undo slots", builder="sonnet",
   deps=[],
   files=["core/src/undo.c", "core/src/undo.h"],
   goal="The undo slots of 7.1 as plain memory with their rules: fill or empty a slot after a written edit, whether undo is on offer (7.2), emptying all at a change of the local date (7.4).",
   iface="""/* core/src/undo.h: the undo slots (7.1, 7.2, 7.4).  Memory only: never on
   disk, never in a log.  Owned by wp_core (core->undo). */
#include "waypoint.h" /* wp_id, wp_stamp, wp_undo_field */
#include "buf.h"
#include "cache.h"
#include "day.h"

typedef struct wp_undo_slot {
    wp_id task;
    wp_undo_field field;
    wp_stamp stamp;      /* the stamp of the edit that filled it */
    wp_buf value;        /* `before` JSON, then `after` JSON, owned */
    size_t before_len;   /* value.data[0 .. before_len) is `before` */
} wp_undo_slot;

typedef struct wp_undo_slots {
    wp_buf slots;        /* an array of wp_undo_slot, sorted by (task text, field) */
    size_t count;
    wp_date day;         /* the local date the slots belong to (7.4) */
} wp_undo_slots;

void wp_undo_init(wp_undo_slots *undo, wp_date today); /* no slots, allocates nothing */
void wp_undo_free(wp_undo_slots *undo);                /* frees every slot's value */
/* An independent copy (wp_test_clone).  WP_ERR_NO_MEMORY: *to is empty
   (initialised) and owns nothing. */
wp_err wp_undo_copy(const wp_undo_slots *from, wp_undo_slots *to);

/* 7.4, 9.1: when `today` is not undo->day, empty every slot; then
   undo->day = today.  Cannot fail. */
void wp_undo_expire(wp_undo_slots *undo, wp_date today);

/* "place", "len", "deleted": the field's name in the log. */
const char *wp_undo_field_name(wp_undo_field field);

/* 7.1 for one write that step 1 of 1.12 kept in an edit that was written
   (outcome WRITTEN): `before` is the field's effective value just before
   the edit, `after` the value written, both JSON text.  For PLACE the slot
   is emptied instead when `creating` (a write of 3.2) or when both are
   null or both are places on the same `day`.  Otherwise the slot is set
   (replacing any earlier one).  `scratch` holds the parse of the two
   places.  WP_ERR_NO_MEMORY: the slot is emptied (emptying cannot fail)
   and the error returned (docs/PLAN.md D-M4-5). */
wp_err wp_undo_note(wp_undo_slots *undo, const wp_id *task, wp_undo_field field, const uint8_t *before,
                    size_t before_len, const uint8_t *after, size_t after_len,
                    const wp_stamp *stamp, bool creating, wp_arena *scratch);

/* The slot of (task, field), or NULL when it is empty.  Valid until the
   next call that changes `undo`.  Binary search. */
const wp_undo_slot *wp_undo_find(const wp_undo_slots *undo, const wp_id *task, wp_undo_field field);

/* 7.3: empty the slot; nothing when it is empty. */
void wp_undo_remove(wp_undo_slots *undo, const wp_id *task, wp_undo_field field);

/* 7.2: the slot is not empty, the stamp of the cache entry of (task,
   field) equals the slot's stamp (l, c and d), and the raw cache value
   equals (0.6) the slot's `after`.  `arena` holds the entry and the two
   parses.  WP_ERR_CACHE, WP_ERR_NO_MEMORY: *offered untouched. */
wp_err wp_undo_offered(const wp_undo_slots *undo, wp_cache *cache, const wp_id *task,
                       wp_undo_field field, wp_arena *arena, bool *offered);""",
   spec=["7.1", "7.2", "7.4", "9.1"], reqs=[
       "(7.1) Mirror harness/reference/install.py Install._act's slot part and _slots: set, empty, or leave; the 'leave' case (the edit wrote nothing for the field) is the caller's: it does not call wp_undo_note.",
       "(7.1) The day of a place: parse with wp_json_parse in `scratch`; null has no day; an object's `day` member by name, compared as decoded strings (the values were allowed, so both are days). Null and a day differ; two different days differ.",
       "(7.2) wp_entries_get for the entry; no entry: not offered. Stamp equal when l, c and the 16 characters of d are equal. Values compared by parsing both and wp_json_equal (ARCH-1: never by bytes).",
       "Slots sorted by (memcmp of the 17 id characters, field); insert with wp_buf_reserve first, so a failed insert changes nothing (CONV-4). A slot's value buffer is built completely before it replaces the old one.",
       "(7.4) wp_undo_expire compares days with wp_day_compare; it frees every slot's value and sets count 0, keeping the array's capacity (MEM-7).",
       "No pointer into undo->slots is kept across a call that can grow it (MEM-1).",
   ], notin="Reading `before` and running the edit (WO-4.05); undo lines and their texts (WO-4.06); where the date comes from (WO-4.05 reads it in the refresh).",
   style=["MEM-1", "MEM-7", "CONV-5", "ARCH-1", "TIME-2"],
   checks="harness/ctests/undo_test.c with harness/vectors undo.tsv (reference Install._act, undo_offered and undo on random sequences of create, put_on_day, put_on_todo, set_length, delete, undo, lines of another install with a greater stamp and lines with the same stamp and a greater value, and date changes; expected: the slots after each step and undo_offered for every task and field), on a cache filled with wp_entries_apply; copy equals original and is independent; every allocation failing in turn (note empties the slot; copy leaves *to empty; no leak). Covers 7.1, 7.2, 7.4, 9.1, U1, U4.",
   traps="A place written within the same day (another part, a start time) EMPTIES the slot; it does not keep the old one. Stamp equality includes d: another install's write with the same l and c is a different stamp. A later write of the same value has another stamp: not on offer.")

wo(id="WO-4.05", ms="M4", title="Undo slots in the core, Move and Undo", builder="sonnet",
   deps=["WO-4.02", "WO-4.03", "WO-4.04", "WO-3.08", "WO-3.11", "WO-3.12"],
   files=["core/src/actions.c", "core/src/actions.h", "core/src/core.h", "core/src/ui.c",
          "core/src/api_store.c", "core/src/api_ui.c", "core/src/test_entries.c",
          "core/src/screen.h"],
   extra_checks=["actions", "ui", "api_ui", "api_store", "test_entries", "golden",
                 "harness/tests/test_sim_core.py"],
   goal="The undo slots live in wp_core and the one edit helper of actions.c fills them (7.1); the rules of 5.6 (Move) and 7.3 (Undo); today read in every refresh, emptying the slots when it changes (7.4, 9.1).",
   iface="""/* core.h, added to struct wp_core: */
    wp_undo_slots undo;     /* 7.1 slots (undo.c); memory only */
    wp_date today;    /* the local date read by the last wp_ui_refresh (0.1) */

/* actions.h, added to struct wp_act: */
    wp_undo_slots *undo;    /* the slots the helper fills (7.1) */

/* actions.h, added: */
/* 5.6: a tap on Move for `task` in the panel of `day`.  Acts only if the
   task is offered on `day` at this moment (offers.h with the snapshot,
   a->today and the own run); then place = {day + 1, its part, start null,
   at now}. */
wp_err wp_actions_move_to_next_day(const wp_act *a, const wp_id *task, wp_date day,
                                   wp_act_result *result);
/* 7.3: Undo of (task, field): only when on offer (7.2); one edit writing
   the slot's `before`; the slot is emptied when the outcome is WRITTEN or
   DROPPED, and kept otherwise (section 3, first paragraph).  Fills no
   slot. */
wp_err wp_actions_undo(const wp_act *a, const wp_id *task, wp_undo_field field,
                       wp_act_result *result);

/* actions.h, wp_act also gets: */
    wp_date today;    /* core->today, for 5.3 "today or later" */

/* screen.h, added to wp_screen_in (screen.c reads them from WO-4.07 on): */
    const wp_undo_slots *undo;
    wp_date today;""",
   spec=["@Each action is one edit", "7.1", "7.3", "7.4", "5.6", "9.1"], reqs=[
       "(7.1, D-M4-4) In the one edit helper of actions.c: before wp_edits_make, for each write whose item is a task (wp_id_kind TASK) and whose field is place, len or deleted, read its effective value with wp_effective_value into a->arena (a cache read error: 1.9 as act_read does, nothing written, result {edited false}). After wp_edits_make, when the outcome is WRITTEN, for each such write with kept[i] true: wp_undo_note(a->undo, ..., creating) with `creating` true only for wp_actions_create_task. Then, as now, wp_store_after_action. Slots are filled before wp_store_after_action.",
       "The helper takes a flag 'fills no slot' used only by wp_actions_undo (7.1: Undo itself does not fill a slot).",
       "WP_ERR_NO_MEMORY from wp_undo_note after a written edit: result stays {edited true, WRITTEN}, wp_store_after_action still runs, and WP_ERR_NO_MEMORY is returned (D-M4-5).",
       "(5.6) wp_actions_move_to_next_day: wp_items_get (cache error: 1.9 as act_read), wp_ownrun_get (same), wp_offers_list(..., day, a->today, run ...) in a->arena; task not offered: nothing. Else one write place = wp_newvalue_place_json of {on_day, wp_day_next(day), the record's part, start -1, at a->now}.",
       "(7.3) wp_actions_undo: wp_undo_find; none: nothing. wp_undo_offered (cache error: 1.9); not offered: nothing. Copy the slot's `before` into a->arena first (the slot may move), then one write (task, wp_undo_field_name(field), before) through the helper with 'fills no slot'. WRITTEN or DROPPED: wp_undo_remove.",
       "core.h: wp_open (api_store.c) does wp_undo_init(&core->undo, today) with today = wp_day_today of local_date and sets core->today; wp_close frees it; wp_test_clone (test_entries.c) copies it with wp_undo_copy and core->today by value (failure: free all, as for the other parts).",
       "ui.c: wp_ui_act sets a.undo = &core->undo and a.today = core->today. wp_ui_refresh begins (before what M3 does) with: store.exit set: nothing; core->today = wp_day_today(local_date); wp_undo_expire(&core->undo, core->today) (7.4, 9.1: also when only wp_time_passed or a test entry point runs). The view's day does not change (9.1).",
       "api_ui.c: wp_screen_now sets the two new wp_screen_in members (&core->undo, core->today). Nothing else changes in api_ui.c here.",
       "wp_test_edit (M2, raw writes, App.edit of the reference) fills no slot: it does not go through the helper and stays as it is.",
   ], notin="Whether the Move and Undo controls are shown (WO-4.09); the panel closing (WO-4.09); undo lines and the screen (WO-4.06, WO-4.07); the timer rule (M5); 8.5 (M6, which calls the same helper and so fills the len slot for free).",
   style=["ARCH-1", "MEM-1", "TIME-2", "CONV-5"],
   checks="harness/ctests/actions_test.c, added cases with harness/vectors actions.tsv extended (reference storage.py App on the H11 fakes): after each action of section 3, move and undo, the slots equal the reference's _slot (task, field, before, after, stamp); create task empties place; put_on_day within the same day empties; a dropped write leaves the slot; behind, refused, failed, rebuilt fill nothing; undo of a slot whose write step 1 drops empties it; undo that is behind keeps it; move of a task no longer offered does nothing; move on 9999-12-31 and on a past day does nothing; every allocation failing in turn (the edit stands, the slot is emptied). harness/ctests/ui_test.c: a local date change between two calls empties the slots; the view's day stays. All M3 ctests as extra checks. Covers 5.6, 7.1, 7.3, 7.4, 9.1, U2, U3.",
   traps=M4_ARENAS + " The `before` read must happen before wp_edits_make, which resets store->arena and may rebuild the cache. The slot pointer from wp_undo_find is invalid after wp_undo_note or wp_undo_remove: copy `before` first. Undo's own edit must not fill a slot, or the next Undo would undo the Undo.")

wo(id="WO-4.06", ms="M4", title="Undo lines", builder="haiku",
   deps=["WO-4.04", "WO-3.05"],
   files=["core/src/undoline.c", "core/src/undoline.h"],
   goal="Where an undo offer is shown and its text (7.5): the length line of a card, the moved line at the top of a day or the To-do list, the deleted line at the bottom.",
   iface="""/* core/src/undoline.h: the three undo lines of 7.5. */
#include "items.h"
#include "undo.h"

typedef struct wp_undoline {
    bool shown;
    wp_id task;
    wp_undo_field field;
    wp_stamp stamp;   /* the slot's stamp, which a tap on Undo names */
    const char *text; /* the whole line, NUL-terminated, in `arena`; NULL when not shown */
} wp_undoline;

/* 7.5 `len`: the line on the card of items->tasks[t] (visible). */
wp_err wp_undoline_length(const wp_undo_slots *undo, wp_cache *cache, const wp_items *items, size_t t,
                          wp_arena *arena, wp_undoline *out);
/* 7.5 `place`: the line at the top of `day` (on_day true) or of the To-do
   list (on_day false). */
wp_err wp_undoline_moved(const wp_undo_slots *undo, wp_cache *cache, const wp_items *items, bool on_day,
                         wp_date day, wp_arena *arena, wp_undoline *out);
/* 7.5 `deleted`: the line at the bottom of the screen. */
wp_err wp_undoline_deleted(const wp_undo_slots *undo, wp_cache *cache, const wp_items *items,
                           wp_arena *arena, wp_undoline *out);
/* Every function: WP_ERR_CACHE or WP_ERR_NO_MEMORY leave *out untouched. */""",
   spec=["7.5", "0.4"], reqs=[
       "Mirror harness/reference/lists.py len_undo_line, moved_line and deleted_line exactly, with wp_undo_offered for 'on offer' (ARCH-1).",
       "(7.5 len) Only for a visible task; `before` read with wp_values_int; 0: \"Changed from no length · Undo\"; else \"Changed from \" + wp_fmt_minutes(before) + \" · Undo\". The separator is WP_TEXT_SEPARATOR.",
       "(7.5 place) Over the PLACE slots on offer whose task is visible (snapshot record) and whose `before` is null (To-do) or a place on `day` as asked: the one with the greatest stamp (wp_stamp_cmp). Text \"Moved \" + title + \" to \" + (after null: \"To-do\"; else wp_day_weekday_name of after's day) + \" · Undo\".",
       "(7.5 deleted) Over the DELETED slots on offer whose `before` is JSON false: the greatest stamp. Text \"Deleted \" + title + \" · Undo\"; the title is the task's effective title from the snapshot, \"\" when the snapshot has no record of it.",
       "Titles are copied with their bytes; the result is NUL-terminated, so a title holding U+0000 cuts the line there (docs/PLAN.md D-M4-10).",
       "Scan the slots once per call (no loop over slots per slot: PERF-2).",
   ], notin="Whether a line's card or view is shown (WO-4.07); the Undo control (WO-4.09).",
   style=["ARCH-1", "PERF-2", "MEM-1"],
   checks="harness/ctests/undoline_test.c with harness/vectors undoline.tsv (reference Install on random action sequences as for undo.tsv; expected: len_undo_line of every task, moved_line of each day used and of the To-do list, deleted_line, with the slot stamps); every allocation failing in turn. Covers 7.5, 0.4.",
   traps="The moved line belongs to the day the task LEFT (before), and names the day it went to (after). The deleted line is about a task that is not visible: do not filter it by visibility. Several moves off one day: only the greatest slot stamp.")

wo(id="WO-4.07", ms="M4", title="The screen of what M4 shows", builder="sonnet",
   deps=["WO-4.02", "WO-4.03", "WO-4.05", "WO-4.06", "WO-3.10"],
   files=["core/src/screen.c"],
   goal="The parts of wp_screen that M4 owns: the day line (5.2) and whether it opens the panel (5.3), the panel's offers (5.4, 5.5), the three undo lines (7.5).",
   iface="""/* No new declarations: screen.c fills more members of wp_screen (waypoint.h)
   from the wp_screen_in members that WO-4.05 added (undo, today). */""",
   spec=["5.2", "5.3", "5.4", "5.5", "7.5"], reqs=[
       "Own run once per screen (wp_ownrun_get in the screen's arena) and the offers of ui->day once (wp_offers_list with in->today); WP_ERR_CACHE propagates (the caller applies 1.9).",
       "(5.2, 5.3) Day view: day_line = {text of wp_fit_day_line(wp_offers_free(ui->day)), WP_COLOUR_AMBER when amber else PLAIN, tappable = the offer count of ui->day > 0} (reference screen.py _day_view).",
       "(5.3-5.5) ui->panel: panel_open true, offers = one wp_offer per offer in order: task id, title (NUL-terminated copy of the record's title), length (wp_fmt_minutes of len), lines[0] = {first, AMBER when first_amber}, lines[1] = {second, AMBER} when there is one, line_count, primary = blue. ui->panel with no offers: WP_ASSERT (the refresh closed it: D-M4-9).",
       "(7.5) Every card, the task view's card included: length_undo from wp_undoline_length ({text, task, WP_UNDO_LENGTH, stamp}; all zero when not shown). Day view: move_undo = wp_undoline_moved(on_day, ui->day). To-do view: move_undo = wp_undoline_moved(not on_day). Every view: delete_undo = wp_undoline_deleted.",
       "Everything in the screen's arena (MEM-1 as in M3); nothing points into the snapshot or the slots.",
   ], notin="Refresh and controls (WO-4.09); timer parts and the question (M5); notes (M6).",
   style=["ARCH-1", "MEM-1", "PERF-2"],
   checks="harness/ctests/screen_test.c, added cases with harness/vectors screen.tsv extended (reference states after M4 operations and their screen() under the M4 projection, compared with screen_json.h): day lines in every form, the panel with blue and outlined offers and second lines, each undo line in its view, a deleted line in Settings. Covers 5.2-5.5, 7.5, 10.2.",
   traps="The day line is tappable whenever the day has offers, also while the panel is already open (the reference does the same). The length line is on the card of the task view too. A day in the past has no offers even when it is over: the line is amber but not tappable.")

wo(id="WO-4.08", ms="M4", title="Test entry points of M4", builder="sonnet",
   deps=["WO-4.02", "WO-4.03", "WO-4.05"],
   files=["core/src/test_entries.c", "core/include/waypoint_test.h"],
   extra_checks=["test_entries", "golden",
                 "harness/tests/test_replay.py::test_move_3days_on_the_core",
                 "harness/tests/test_replay.py::test_move_zero_on_the_core",
                 "harness/tests/test_replay.py::test_undo_on_the_core",
                 "harness/tests/test_sim_core.py"],
   goal="The entry points of waypoint_test.h that the WaypointMove and WaypointUndo replays and the M4 simulator kinds use: the day, the offers, undo on offer, and any user action without its control.",
   iface="""/* waypoint_test.h: wp_test_user_action gets an out-parameter (docs/PLAN.md
   D-M4-7); its comment gains the last two sentences: */
/* A user action of sections 3, 5.6, 6, 7.3 and 8.5 carried out as if its
   control had been used, without the navigation and fields the screen
   needs for it (the simulator acts on tasks it does not show).  `name`
   and `args_json` (a JSON array) are those of the methods of
   harness/sim/adapter.py Install, e.g. "set_length", "[\\"t...\\", 30]".
   *result_json is the method's return value as JSON text: the new id for
   create_task and create_step when one was made, else "null".  A name
   whose milestone has not come yet returns WP_INVALID_ARGUMENT. */
wp_status wp_test_user_action(wp_core *core, const char *name, const char *args_json,
                              const char **result_json);

/* test_entries.c implements, as waypoint_test.h declares them:
   wp_test_day, wp_test_offers, wp_test_undo_offered, wp_test_user_action. */""",
   spec=["5.1", "5.2", "5.3", "7.2"], reqs=[
       "Every one of them: store.exit set: return it; argument checks (WP_INVALID_ARGUMENT, nothing done); wp_ui_begin (which refreshes: the slots expire, 7.4); wp_ui_items (not ok: status); then its own part; wp_ui_status. Results in store->arena, as wp_test_value does (valid until the next call).",
       "wp_test_day: day by wp_api_values_day; free = wp_offers_free; line = wp_fit_day_line, NUL-terminated.",
       "wp_test_offers: wp_ownrun_get, wp_offers_list(day, core->today, run); each(arg, task id, blue) in order.",
       "wp_test_undo_offered: task id and field checked; wp_undo_offered.",
       "wp_test_user_action: parse args_json with wp_json_parse (not valid JSON, not an array, wrong count or kinds: WP_INVALID_ARGUMENT). Names and arguments as harness/sim/adapter.py Host: create_task [text, day|null, part|null], set_title, set_icon (name), set_priority, set_length, tick, untick, delete, put_on_todo, put_on_day [task, day, part], set_start [task, start|null], change_budget [index, minutes], create_step, rename_step, tick_step, untick_step, delete_step, move_step [step, before|null], move [task, day], undo [task, \"place\"|\"len\"|\"deleted\"]. Integers: JSON integers with |v| < 2^53. Ids and days checked as the public entry points check them. Then the rule through actions.h with wp_ui_act; no wp_ui_action (no commit of 0.7, folder_error untouched), no control test: as the reference App methods. start_timer, stop_timer, still_working, stop_now, save_minutes: WP_INVALID_ARGUMENT until M5.",
       "Text arguments go to the rules as the reference's entered_text would give them: the bytes of the JSON string; a string that is not valid UTF-8 cannot arise from JSON, a NUL inside it is kept (length, not strlen).",
   ], notin="Anything a shell calls. The replays and the simulator themselves (harness items H12b, H15b).",
   style=["ARCH-1", "MEM-4", "ARCH-2"],
   checks="harness/ctests/test_entries_test.c, added cases: each new entry point with invalid arguments, after an exit status, and every allocation failing in turn; wp_test_user_action create_task returns the id the forced random bytes give. Through H5b and H12b: the WaypointMove replays (3days, zero) and the WaypointUndo replay with the core behind the adapters, and the M4 simulator kinds (H15b) in test_sim_core.py. Covers 5.1-5.6, 7.1-7.4, M1-M4, U1-U4.",
   traps=M4_ARENAS + " create_task with day null makes a To-do task (part ignored), as the reference. 'move' names the panel's day, not the task's: a task not offered on that day does nothing.")

wo(id="WO-4.09", ms="M4", title="M4 controls and the panel in the refresh", builder="sonnet",
   deps=["WO-4.02", "WO-4.03", "WO-4.05", "WO-4.06"],
   files=["core/src/ui.c", "core/src/api_ui.c"],
   extra_checks=["ui", "api_ui", "api_store", "test_entries", "golden",
                 "harness/tests/test_compare_core.py::test_m3_on_the_core",
                 "harness/tests/test_sim_core.py"],
   goal="The panel closes by itself when its day has no offers (5.3, 9.1); the controls of M4 become real: wp_open_panel, wp_move_to_next_day and wp_undo.",
   iface="""/* No new declarations: ui.c (wp_ui_refresh) and api_ui.c (wp_open_panel,
   wp_move_to_next_day, wp_undo) as waypoint.h and ui.h declare them. */""",
   spec=["0.1", "5.3", "5.6", "7.3", "7.5", "9.1"], reqs=[
       "wp_ui_refresh, after the M3 steps that close the task view (reference views.py refresh order: slots, task view, panel, fields): when ui.panel and (ui.view != DAY or the offers of ui.day are none: wp_ownrun_get, wp_offers_list with core->today, computed in store->arena), wp_views_close_panel. A cache error there: 1.9 as wp_ui_items does.",
       "wp_open_panel: the M3 frame; control shown (reference views.py _control open_panel): ui.view == DAY and the offers of ui.day are not none. Not an editing control: shown in 'Folder unavailable' mode too. Rule: wp_views_open_panel; true: wp_fields_discard_task_view.",
       "wp_move_to_next_day(task): task id checked; frame; control: not unavailable, ui.panel, and task is offered on ui.day (wp_offers_has). Rule: wp_actions_move_to_next_day(a, task, ui.day).",
       "wp_undo(task, field, stamp): arguments as M3 checks them; frame; control (reference _undo_control): not unavailable; LENGTH: the card of task is shown (M3's card test) and wp_undoline_length of it is shown; PLACE: the moved line of the view shown (Day: ui.day; To-do: the To-do list; Settings: none) is shown and is task's; DELETED: wp_undoline_deleted is shown and is task's; and in each case the line's stamp equals `stamp` (l, c and d). Rule: wp_actions_undo.",
       "wp_time_passed: unchanged (wp_ui_begin refreshes: slots expire and the panel closes). Its comment in waypoint.h already says so.",
   ], notin="The screen (WO-4.07); the rules themselves (WO-4.05); M5 and M6 controls (still 'not shown').",
   style=["ARCH-1", "ARCH-2", "MEM-4"],
   checks="harness/ctests/ui_test.c and api_ui_test.c, added cases on the H11 fakes: the panel closes after a move that ends the last offer, after an edit from another install read in a pass, after midnight on a day that became the past; open_panel on a day without offers does nothing; Move of a task not offered, Undo with a stale stamp, Undo of a line not shown in this view, each does nothing; every invalid argument; every allocation failing in turn. On the integration branch of wave 3: " + M4_DIFF + " Covers 0.1, 5.3, 5.6, 7.3, 7.5, 9.1.",
   traps=M4_ARENAS + " 0.1: an Undo control is the same control only with the same slot stamp; a newer change to the field makes the old tap do nothing. The control test reads the state after the commit of 0.7 and its refresh.")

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
