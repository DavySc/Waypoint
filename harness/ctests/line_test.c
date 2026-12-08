/* Checks of WO-1.09 (core/src/line.h) against harness/vectors line.tsv:
   validity of each line (1.3, 1.4) and, for a valid one, its stamp and
   writes in order. */
// covers: 1.3, 1.4
#include <inttypes.h>

#include "buf.h"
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
    wp_buf_free(&got);
    wp_arena_free(arena);
    return vec_done("line");
}
