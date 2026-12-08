#include "line.h"

#include <string.h>

#include "crc32.h"
#include "err.h"

/* Value of a lowercase hex digit, or -1. */
static int line_hex_value(uint8_t c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1;
}

/* The 8 hex digits at `s` as a CRC-32 value; false if one is not lowercase hex. */
static bool line_crc_text(const uint8_t *s, uint32_t *crc)
{
    uint32_t v = 0;
    for (size_t i = 0; i < 8; i++) {
        int d = line_hex_value(s[i]);
        if (d < 0)
            return false;
        v = (v << 4) | (uint32_t)d;
    }
    *crc = v;
    return true;
}

/* An integer (0.6) with 0 <= value < 2^53, decided from its text (1.3 e, MEM-4).
   The text is checked before it is converted, so the conversion cannot overflow. */
static bool line_small_integer(const uint8_t *s, size_t len, int64_t *value)
{
    if (len == 0 || len > 16)
        return false;
    if (len > 1 && s[0] == '0')
        return false;
    int64_t v = 0;
    for (size_t i = 0; i < len; i++) {
        if (s[i] < '0' || s[i] > '9')
            return false;
        v = v * 10 + (s[i] - '0');
    }
    if (v >= WP_INT_LIMIT)
        return false;
    *value = v;
    return true;
}

/* The value node of the object's member `name`, or WP_JSON_NONE.  A name node's
   next is its value; a value's next is the next name. */
static size_t line_member(const wp_json_doc *doc, size_t obj, const char *name)
{
    size_t n = strlen(name);
    size_t m = doc->nodes[obj].first;
    while (m != WP_JSON_NONE) {
        size_t v = doc->nodes[m].next;
        const wp_span t = doc->nodes[m].text;
        if (t.len == n && (n == 0 || memcmp(doc->strings + t.off, name, n) == 0))
            return v;
        m = doc->nodes[v].next;
    }
    return WP_JSON_NONE;
}

static bool line_is_kind(const wp_json_doc *doc, size_t node, wp_json_kind kind)
{
    return node != WP_JSON_NONE && doc->nodes[node].kind == kind;
}

/* Order of two STRING nodes by their decoded bytes. */
static int line_str_cmp(const wp_json_doc *doc, size_t a, size_t b)
{
    wp_span x = doc->nodes[a].text, y = doc->nodes[b].text;
    size_t m = x.len < y.len ? x.len : y.len;
    int c = m ? memcmp(doc->strings + x.off, doc->strings + y.off, m) : 0;
    if (c)
        return c;
    return x.len < y.len ? -1 : (x.len > y.len ? 1 : 0);
}

/* Order of two writes (indices into `w`) by (item, field). */
static int line_pair_cmp(const wp_json_doc *doc, const wp_write *w, size_t a, size_t b)
{
    int c = line_str_cmp(doc, w[a].item, w[b].item);
    return c ? c : line_str_cmp(doc, w[a].field, w[b].field);
}

static void line_sift(const wp_json_doc *doc, const wp_write *w, size_t *ord, size_t root, size_t n)
{
    for (;;) {
        size_t child = 2 * root + 1;
        if (child >= n)
            return;
        if (child + 1 < n && line_pair_cmp(doc, w, ord[child], ord[child + 1]) < 0)
            child++;
        if (line_pair_cmp(doc, w, ord[root], ord[child]) >= 0)
            return;
        size_t t = ord[root];
        ord[root] = ord[child];
        ord[child] = t;
        root = child;
    }
}

/* Heap sort of the write indices in `ord` by (item, field): O(n log n) (PERF-2). */
static void line_sort(const wp_json_doc *doc, const wp_write *w, size_t *ord, size_t n)
{
    for (size_t i = n / 2; i-- > 0;)
        line_sift(doc, w, ord, i, n);
    for (size_t e = n; e > 1; e--) {
        size_t t = ord[0];
        ord[0] = ord[e - 1];
        ord[e - 1] = t;
        line_sift(doc, w, ord, 0, e - 1);
    }
}

/* Reads the line. *ok is set when the line is valid; *edit is written only then.
   Returns an error only for WP_ERR_NO_MEMORY. */
static wp_err line_read(const uint8_t *line, size_t len, wp_arena *arena, bool *ok, wp_edit *edit)
{
    *ok = false;

    /* 1.3 h: the length test comes first, before any CRC, parse or allocation (MEM-2). */
    if (len > WP_LINE_MAX)
        return WP_ERR_OK;

    /* 1.3: a line ends with its '\n'; a line without one is invalid. */
    if (len == 0 || line[len - 1] != '\n')
        return WP_ERR_OK;
    /* A '\n' before the last byte is a caller error. */
    WP_ASSERT(memchr(line, '\n', len - 1) == NULL);

    /* 8 lowercase hex digits, a space, then J. */
    size_t n = len - 1;
    if (n < 9 || line[8] != ' ')
        return WP_ERR_OK;
    uint32_t want = 0;
    if (!line_crc_text(line, &want))
        return WP_ERR_OK;
    const uint8_t *j = line + 9;
    size_t jlen = n - 9;

    /* 1.3 a: the CRC-32 of J. */
    if (wp_crc32(j, jlen) != want)
        return WP_ERR_OK;

    /* 1.3 b, b2, c: J is a JSON text with no repeated names. */
    wp_json_doc doc;
    bool json_ok = false;
    wp_err err = wp_json_parse(j, jlen, arena, &json_ok, &doc);
    if (err != WP_ERR_OK)
        return err;
    if (!json_ok)
        return WP_ERR_OK;

    /* 1.3 d: J is an object with l, c, d and w. */
    if (doc.nodes[0].kind != WP_JSON_OBJECT)
        return WP_ERR_OK;

    /* 1.3 e: l and c are integers below 2^53 (MEM-4). */
    wp_stamp stamp;
    size_t lnode = line_member(&doc, 0, "l");
    size_t cnode = line_member(&doc, 0, "c");
    if (!line_is_kind(&doc, lnode, WP_JSON_NUMBER) ||
        !line_small_integer(doc.input + doc.nodes[lnode].raw.off, doc.nodes[lnode].raw.len,
                            &stamp.l))
        return WP_ERR_OK;
    if (!line_is_kind(&doc, cnode, WP_JSON_NUMBER) ||
        !line_small_integer(doc.input + doc.nodes[cnode].raw.off, doc.nodes[cnode].raw.len,
                            &stamp.c))
        return WP_ERR_OK;

    /* 1.3 f: d is a string of exactly 16 lowercase hex digits. */
    size_t dnode = line_member(&doc, 0, "d");
    if (!line_is_kind(&doc, dnode, WP_JSON_STRING) || doc.nodes[dnode].text.len != 16)
        return WP_ERR_OK;
    const uint8_t *dtext = doc.strings + doc.nodes[dnode].text.off;
    for (size_t i = 0; i < 16; i++) {
        if (line_hex_value(dtext[i]) < 0)
            return WP_ERR_OK;
    }
    memcpy(stamp.d, dtext, 16);
    stamp.d[16] = '\0';

    /* 1.3 g: w is a non-empty array of [item, field, value] with string item and field. */
    size_t wnode = line_member(&doc, 0, "w");
    if (!line_is_kind(&doc, wnode, WP_JSON_ARRAY) || doc.nodes[wnode].count == 0)
        return WP_ERR_OK;
    const size_t count = doc.nodes[wnode].count;
    size_t e = doc.nodes[wnode].first;
    for (size_t i = 0; i < count; i++) {
        /* count elements are linked from first: each one is read after the kind test. */
        if (!line_is_kind(&doc, e, WP_JSON_ARRAY) || doc.nodes[e].count != 3)
            return WP_ERR_OK;
        size_t item = doc.nodes[e].first;
        size_t field = doc.nodes[item].next;
        if (!line_is_kind(&doc, item, WP_JSON_STRING) || !line_is_kind(&doc, field, WP_JSON_STRING))
            return WP_ERR_OK;
        e = doc.nodes[e].next;
    }

    if (count > SIZE_MAX / sizeof(wp_write))
        return WP_ERR_NO_MEMORY;
    wp_write *writes = wp_arena_alloc(arena, count * sizeof *writes);
    size_t *ord = wp_arena_alloc(arena, count * sizeof *ord);
    if (!writes || !ord)
        return WP_ERR_NO_MEMORY;
    e = doc.nodes[wnode].first;
    for (size_t i = 0; i < count; i++) {
        size_t item = doc.nodes[e].first;
        writes[i].item = item;
        writes[i].field = doc.nodes[item].next;
        writes[i].value = doc.nodes[writes[i].field].next;
        ord[i] = i;
        e = doc.nodes[e].next;
    }

    /* 1.3 g: no two writes with the same (item, field); equal pairs are adjacent once sorted. */
    line_sort(&doc, writes, ord, count);
    for (size_t i = 1; i < count; i++) {
        if (line_pair_cmp(&doc, writes, ord[i - 1], ord[i]) == 0)
            return WP_ERR_OK;
    }

    edit->stamp = stamp;
    edit->doc = doc;
    edit->writes = writes;
    edit->write_count = count;
    *ok = true;
    return WP_ERR_OK;
}

wp_err wp_line_parse(const uint8_t *line, size_t len, wp_arena *arena, bool *valid, wp_edit *edit)
{
    bool ok = false;
    wp_edit got;
    wp_err err = line_read(line, len, arena, &ok, &got);
    if (err != WP_ERR_OK)
        return err;
    *valid = ok;
    if (ok)
        *edit = got;
    return WP_ERR_OK;
}
