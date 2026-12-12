/* Checks of WO-1.10 (core/src/line_build.h) against harness/vectors
   line_build.tsv: lines byte for byte as the reference writes them, and
   each read back by wp_line_parse into the same edit. */
// covers: 1.3, 1.12
#include <inttypes.h>

#include "buf.h"
#include "json.h"
#include "line.h"
#include "line_build.h"
#include "vec.h"

/* Parse "hex:hex:hex;..." into writes whose bytes live in `store`. */
static size_t writes_of(const char *s, wp_out_write *w, uint8_t *store)
{
    size_t n = 0, at = 0;
    while (*s) {
        const uint8_t *part[3];
        size_t len[3];
        for (int k = 0; k < 3; k++) {
            part[k] = store + at;
            len[k] = 0;
            while (*s && *s != ':' && *s != ';') {
                unsigned b;
                if (sscanf(s, "%2x", &b) != 1)
                    vec_die("bad hex in vector");
                store[at++] = (uint8_t)b;
                len[k]++;
                s += 2;
            }
            if (*s)
                s++;
        }
        w[n++] = (wp_out_write){part[0], len[0], part[1], len[1], part[2], len[2]};
    }
    return n;
}

static bool same(const wp_json_doc *doc, size_t node, const uint8_t *p, size_t n, bool raw)
{
    const wp_json_node *x = &doc->nodes[node];
    const uint8_t *q = raw ? doc->input + x->raw.off : doc->strings + x->text.off;
    size_t len = raw ? x->raw.len : x->text.len;
    return len == n && (n == 0 || memcmp(q, p, n) == 0);
}

int main(int argc, char **argv)
{
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_buf out;
    wp_buf_init(&out);
    static wp_out_write w[16];
    static uint8_t store[1 << 16];
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "line_build.tsv"));
    while (vec_next(&v)) {
        wp_stamp st;
        if (sscanf(vec_str(&v, 1), "%" SCNd64, &st.l) != 1 ||
            sscanf(vec_str(&v, 2), "%" SCNd64, &st.c) != 1 || strlen(vec_str(&v, 3)) != 16)
            vec_die("bad stamp in vector");
        memcpy(st.d, vec_str(&v, 3), 17);
        if (strlen(vec_str(&v, 4)) / 2 > sizeof store)
            vec_die("vector too long");
        size_t n = writes_of(vec_str(&v, 4), w, store);
        size_t want_len;
        uint8_t *want = vec_bytes(&v, 5, &want_len);
        wp_buf_clear(&out);
        if (wp_buf_append_str(&out, ">") != WP_ERR_OK ||
            wp_line_build(&out, &st, w, n) != WP_ERR_OK)
            vec_die("out of memory");
        vec_check(out.len == want_len + 1 && out.data[0] == '>' &&
                      memcmp(out.data + 1, want, want_len) == 0,
                  &v, "1.12", "line differs (%zu bytes, want %zu)", out.len - 1, want_len);

        /* Round trip through wp_line_parse. */
        bool valid = false;
        wp_edit e;
        wp_arena_reset(arena);
        if (wp_line_parse(out.data + 1, out.len - 1, arena, &valid, &e) != WP_ERR_OK)
            vec_die("out of memory");
        bool ok = valid && e.stamp.l == st.l && e.stamp.c == st.c && strcmp(e.stamp.d, st.d) == 0 &&
                  e.write_count == n;
        for (size_t i = 0; ok && i < n; i++)
            ok = same(&e.doc, e.writes[i].item, w[i].item, w[i].item_len, false) &&
                 same(&e.doc, e.writes[i].field, w[i].field, w[i].field_len, false) &&
                 same(&e.doc, e.writes[i].value, w[i].value, w[i].value_len, true);
        vec_check(ok, &v, "1.3", "the built line does not read back as the same edit");
        free(want);
    }

    /* CONV-4: out of memory is reported. */
    wp_stamp st = {1, 0, "0123456789abcdef"};
    static const uint8_t item[] = "t0123456789abcdef", field[] = "title",
                         value[] = "\"a title long enough to need the buffer to grow twice\"";
    wp_out_write one = {item, sizeof item - 1, field, sizeof field - 1, value, sizeof value - 1};
    for (long k = 0; k < 4; k++) {
        wp_buf fresh;
        wp_buf_init(&fresh);
        wp_buf_fail_after(k);
        wp_err e = wp_line_build(&fresh, &st, &one, 1);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "CONV-4",
                  "out of memory at allocation %ld gave error %d", k, (int)e);
        wp_buf_free(&fresh);
    }
    /* CONV-4: the first growth of the buffer failing at every position of a two-write line
       (the padding before the line puts the growth at each byte): the error is reported and the
       buffer is as it was; a line that fits is the line of the reference. */
    static const uint8_t item2[] = "t89abcdef01234567", field2[] = "done", value2[] = "true";
    wp_out_write two[2] = {
        one, {item2, sizeof item2 - 1, field2, sizeof field2 - 1, value2, sizeof value2 - 1}};
    wp_buf whole;
    wp_buf_init(&whole);
    if (wp_line_build(&whole, &st, two, 2) != WP_ERR_OK)
        vec_die("out of memory");
    bool failed = false;
    for (size_t pad = 0; pad < 700; pad++) {
        wp_buf fresh;
        wp_buf_init(&fresh);
        for (size_t i = 0; i < pad; i++)
            if (wp_buf_append_byte(&fresh, 'x') != WP_ERR_OK)
                vec_die("out of memory");
        wp_buf_fail_after(0);
        wp_err e = wp_line_build(&fresh, &st, two, 2);
        wp_buf_fail_after(-1);
        if (e == WP_ERR_OK) {
            vec_check(fresh.len == pad + whole.len &&
                          memcmp(fresh.data + pad, whole.data, whole.len) == 0,
                      NULL, "1.12", "line after %zu bytes differs", pad);
        } else {
            failed = true;
            vec_check(e == WP_ERR_NO_MEMORY && fresh.len == pad, NULL, "CONV-4",
                      "line after %zu bytes: error %d, length %zu", pad, (int)e, fresh.len);
        }
        wp_buf_free(&fresh);
    }
    vec_check(failed, NULL, "CONV-4", "no growth ever failed");
    wp_buf_free(&whole);
    wp_buf_free(&out);
    wp_arena_free(arena);
    return vec_done("line_build");
}
