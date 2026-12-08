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
-Werror -Wconversion -Wsign-conversion. Names wp_<module>_<verb>, types
lower snake case without _t, constants WP_UPPER. clang-format decides
layout. A function that can fail returns wp_err (WP_ERR_OK,
WP_ERR_NO_MEMORY, ...) and leaves its out-parameters untouched on failure;
invalid input is not an error, it sets bool *valid. Memory grows only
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
check: wo-check {w['id']}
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
