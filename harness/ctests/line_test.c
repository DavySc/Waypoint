/* Checks of WO-1.09 (core/src/line.h) against harness/vectors line.tsv:
   validity of each line (1.3, 1.4) and, for a valid one, its stamp and
   writes in order. */
// covers: 1.3, 1.4
#include <inttypes.h>

#include "buf.h"
#include "crc32.h"
#include "json.h"
#include "line.h"
#include "vec.h"

/* WO-2.02 puts it in line.h; the fallback lets the check build before. */
#ifndef WP_LINE_MAX
#define WP_LINE_MAX 65536
#endif

static void hex(wp_buf *out, const uint8_t *p, size_t n)
{
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        if (wp_buf_append_byte(out, (uint8_t)digits[p[i] >> 4]) != WP_ERR_OK ||
            wp_buf_append_byte(out, (uint8_t)digits[p[i] & 15]) != WP_ERR_OK)
            vec_die("out of memory");
    }
}

static void text(wp_buf *out, const wp_json_doc *doc, size_t node)
{
    const wp_json_node *n = &doc->nodes[node];
    if (n->kind != WP_JSON_STRING)
        vec_die("item or field is not a STRING node");
    hex(out, doc->strings + n->text.off, n->text.len);
}

int main(int argc, char **argv)
{
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_buf got;
    wp_buf_init(&got);
    vec_file v;
    bool seen_below = false, seen_at = false, seen_above = false;
    vec_open(&v, vec_path(argc, argv, "line.tsv"));
    while (vec_next(&v)) {
        size_t len;
        uint8_t *line = vec_bytes(&v, 1, &len);
        bool want = vec_int(&v, 2) == 1;
        bool valid = !want;
        seen_below |= len == WP_LINE_MAX - 1;
        seen_at |= len == WP_LINE_MAX;
        seen_above |= len == WP_LINE_MAX + 1;
        if (len > WP_LINE_MAX) {
            /* 1.3 h, MEM-2: refused before any memory is used: the first allocation would fail. */
            wp_arena *fresh = NULL;
            if (wp_arena_new(&fresh) != WP_ERR_OK)
                vec_die("out of memory");
            bool refused = true;
            wp_edit unused;
            wp_buf_fail_after(0);
            wp_err e = wp_line_parse(line, len, fresh, &refused, &unused);
            wp_buf_fail_after(-1);
            vec_check(e == WP_ERR_OK && !refused, &v, "1.3",
                      "a line of %zu bytes was not refused without allocating (error %d)", len,
                      (int)e);
            wp_arena_free(fresh);
        }
        wp_edit edit;
        wp_arena_reset(arena);
        wp_err e = wp_line_parse(line, len, arena, &valid, &edit);
        vec_check(e == WP_ERR_OK, &v, "1.4", "error %d", (int)e);
        vec_check(valid == want, &v, "1.4", "valid %d, want %d", valid, want);
        if (e == WP_ERR_OK && valid && want) {
            char want_l[32], want_c[32];
            snprintf(want_l, sizeof want_l, "%" PRId64, edit.stamp.l);
            snprintf(want_c, sizeof want_c, "%" PRId64, edit.stamp.c);
            vec_check(strcmp(want_l, vec_str(&v, 3)) == 0 && strcmp(want_c, vec_str(&v, 4)) == 0 &&
                          strcmp(edit.stamp.d, vec_str(&v, 5)) == 0,
                      &v, "1.3", "stamp %s %s %s", want_l, want_c, edit.stamp.d);
            wp_buf_clear(&got);
            for (size_t i = 0; i < edit.write_count; i++) {
                const wp_write *w = &edit.writes[i];
                if (i && wp_buf_append_byte(&got, ';') != WP_ERR_OK)
                    vec_die("out of memory");
                text(&got, &edit.doc, w->item);
                if (wp_buf_append_byte(&got, ':') != WP_ERR_OK)
                    vec_die("out of memory");
                text(&got, &edit.doc, w->field);
                if (wp_buf_append_byte(&got, ':') != WP_ERR_OK)
                    vec_die("out of memory");
                const wp_span raw = edit.doc.nodes[w->value].raw;
                hex(&got, edit.doc.input + raw.off, raw.len);
            }
            if (wp_buf_terminate(&got) != WP_ERR_OK)
                vec_die("out of memory");
            const char *want_w = strcmp(vec_str(&v, 6), "-") == 0 ? "" : vec_str(&v, 6);
            vec_check(strcmp((const char *)got.data, want_w) == 0, &v, "1.3", "writes %s, want %s",
                      (const char *)got.data, want_w);
        }
        free(line);
    }

    vec_check(seen_below && seen_at && seen_above, NULL, "1.3",
              "line.tsv lacks lines of WP_LINE_MAX - 1, WP_LINE_MAX and WP_LINE_MAX + 1 bytes");

    /* CONV-4: out of memory is an error, never "invalid". */
    static const uint8_t ok[] = "8c027d8f {\"l\":1,\"c\":0,\"d\":\"0123456789abcdef\","
                                "\"w\":[[\"a\",\"b\",1]]}\n";
    for (long k = 0; k < 6; k++) {
        wp_arena *fresh = NULL;
        if (wp_arena_new(&fresh) != WP_ERR_OK)
            vec_die("out of memory");
        bool valid = false;
        wp_edit edit;
        wp_buf_fail_after(k);
        wp_err e = wp_line_parse(ok, sizeof ok - 1, fresh, &valid, &edit);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "CONV-4",
                  "out of memory at allocation %ld gave error %d", k, (int)e);
        wp_arena_free(fresh);
    }
    /* 1.3 e: l and c are integers below 2^53 (0.6): a number with a fraction or exponent is not
       one, and "0" is (the only number that starts with 0 and has no fraction).  The lines are
       made here with their true CRC. */
    static const struct {
        const char *json;
        bool valid;
    } numbers[] = {
        {"{\"l\":0,\"c\":0,\"d\":\"0123456789abcdef\",\"w\":[[\"a\",\"b\",1]]}", true},
        {"{\"l\":10,\"c\":0,\"d\":\"0123456789abcdef\",\"w\":[[\"a\",\"b\",1]]}", true},
        {"{\"l\":0.5,\"c\":0,\"d\":\"0123456789abcdef\",\"w\":[[\"a\",\"b\",1]]}", false},
        {"{\"l\":1,\"c\":0.0,\"d\":\"0123456789abcdef\",\"w\":[[\"a\",\"b\",1]]}", false},
        {"{\"l\":1.0,\"c\":0,\"d\":\"0123456789abcdef\",\"w\":[[\"a\",\"b\",1]]}", false},
        {"{\"l\":1e0,\"c\":0,\"d\":\"0123456789abcdef\",\"w\":[[\"a\",\"b\",1]]}", false},
        {"{\"l\":-0,\"c\":0,\"d\":\"0123456789abcdef\",\"w\":[[\"a\",\"b\",1]]}", false},
    };
    for (size_t i = 0; i < sizeof numbers / sizeof *numbers; i++) {
        size_t jlen = strlen(numbers[i].json);
        size_t total = 9 + jlen + 1;
        uint8_t *ln = malloc(total);
        if (!ln)
            vec_die("out of memory");
        snprintf((char *)ln, 10, "%08x ",
                 (unsigned)wp_crc32((const uint8_t *)numbers[i].json, jlen));
        memcpy(ln + 9, numbers[i].json, jlen);
        ln[total - 1] = '\n';
        bool valid = !numbers[i].valid;
        wp_edit edit;
        wp_arena_reset(arena);
        wp_err e = wp_line_parse(ln, total, arena, &valid, &edit);
        vec_check(e == WP_ERR_OK && valid == numbers[i].valid, NULL, "1.3",
                  "number case %zu: error %d valid %d, want %d", i, (int)e, valid,
                  numbers[i].valid);
        free(ln);
    }

    /* CONV-4: the arena running out of room after the JSON is parsed (the two arrays of the
       edit): every combination of a failing allocation and leftover room in the first block. */
    for (long k = 0; k < 24; k++) {
        for (size_t left = 0; left <= 1024; left += 16) {
            wp_arena *fresh = NULL;
            if (wp_arena_new(&fresh) != WP_ERR_OK || !wp_arena_alloc(fresh, 65536 - left))
                vec_die("out of memory");
            bool valid = false;
            wp_edit edit;
            wp_buf_fail_after(k);
            wp_err e = wp_line_parse(ok, sizeof ok - 1, fresh, &valid, &edit);
            wp_buf_fail_after(-1);
            vec_check(e == WP_ERR_OK ? valid : e == WP_ERR_NO_MEMORY, NULL, "CONV-4",
                      "allocation %ld, %zu bytes left: error %d valid %d", k, left, (int)e, valid);
            wp_arena_free(fresh);
        }
    }
    wp_buf_free(&got);
    wp_arena_free(arena);
    return vec_done("line");
}
