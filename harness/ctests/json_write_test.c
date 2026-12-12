/* Checks of WO-1.08 (core/src/json_write.h) against harness/vectors
   json_write.tsv: parsed values, strings and integers written as 1.12
   step 4 writes them, byte for byte. */
// covers: 1.12
#include <inttypes.h>

#include "buf.h"
#include "json.h"
#include "json_write.h"
#include "vec.h"

static void expect(vec_file *v, const wp_buf *out, const char *rules)
{
    size_t want_len;
    uint8_t *want = vec_bytes(v, 2, &want_len);
    vec_check(out->len == want_len + 1 && out->data[0] == '>' &&
                  memcmp(out->data + 1, want, want_len) == 0,
              v, rules, "written text differs (%zu bytes, want %zu)", out->len - 1, want_len);
    free(want);
}

int main(int argc, char **argv)
{
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_buf out;
    wp_buf_init(&out);
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "json_write.tsv"));
    while (vec_next(&v)) {
        const char *what = vec_str(&v, 0);
        wp_buf_clear(&out);
        /* A leading byte checks that the writers append. */
        if (wp_buf_append_str(&out, ">") != WP_ERR_OK)
            vec_die("out of memory");
        wp_err e;
        if (strcmp(what, "node") == 0) {
            size_t len;
            uint8_t *in = vec_bytes(&v, 1, &len);
            wp_json_doc doc;
            bool valid = false;
            wp_arena_reset(arena);
            if (wp_json_parse(in, len, arena, &valid, &doc) != WP_ERR_OK || !valid)
                vec_die("vector does not parse");
            e = wp_json_write_node(&out, &doc, 0);
            free(in);
        } else if (strcmp(what, "string") == 0) {
            size_t len;
            uint8_t *in = vec_bytes(&v, 1, &len);
            e = wp_json_write_string(&out, in, len);
            free(in);
        } else {
            int64_t n = 0;
            if (sscanf(vec_str(&v, 1), "%" SCNd64, &n) != 1)
                vec_die("bad integer in vector");
            e = wp_json_write_int(&out, n);
        }
        if (e != WP_ERR_OK)
            vec_die("out of memory");
        if (strcmp(what, "int") == 0) {
            const char *want = vec_str(&v, 2);
            vec_check(out.len == strlen(want) + 1 && memcmp(out.data + 1, want, out.len - 1) == 0,
                      &v, "1.12", "integer written differently");
        } else {
            expect(&v, &out, "1.12");
        }
    }

    /* CONV-4: out of memory is reported, never a short text. */
    static const uint8_t big[] = "{\"at\":5,\"start\":null,\"part\":1,\"day\":\"2026-12-07\","
                                 "\"x\":[\"a long string that needs to grow the buffer\",1,2]}";
    wp_json_doc doc;
    bool valid = false;
    wp_arena_reset(arena);
    if (wp_json_parse(big, sizeof big - 1, arena, &valid, &doc) != WP_ERR_OK || !valid)
        vec_die("parse failed");
    for (long k = 0; k < 4; k++) {
        wp_buf fresh;
        wp_buf_init(&fresh);
        wp_buf_fail_after(k);
        wp_err e = wp_json_write_node(&fresh, &doc, 0);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "CONV-4",
                  "out of memory at allocation %ld gave error %d", k, (int)e);
        wp_buf_free(&fresh);
    }
    /* Every allocation failing in turn on documents with long arrays, plain objects and section
       objects (place, seg, run): the error is reported, the output is as it was, and the first
       run that succeeds writes the document with the section members in their order. */
    static const uint8_t sweep[] =
        "{\"z\":[1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20],"
        "\"y\":{\"b\":1,\"a\":2,\"c\":[{\"start\":1,\"day\":\"d\",\"at\":2,\"part\":3}]},"
        "\"w\":{\"end\":4,\"by\":5,\"start\":6,\"task\":\"t\"},\"v\":{\"start\":7,\"task\":\"u\"}}";
    static const char sweep_out[] =
        "{\"z\":[1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20],"
        "\"y\":{\"b\":1,\"a\":2,\"c\":[{\"day\":\"d\",\"part\":3,\"start\":1,\"at\":2}]},"
        "\"w\":{\"task\":\"t\",\"by\":5,\"start\":6,\"end\":4},\"v\":{\"task\":\"u\",\"start\":7}}";
    wp_arena_reset(arena);
    if (wp_json_parse(sweep, sizeof sweep - 1, arena, &valid, &doc) != WP_ERR_OK || !valid)
        vec_die("parse failed");
    bool done = false;
    for (long k = 0; k < 200 && !done; k++) {
        wp_buf fresh;
        wp_buf_init(&fresh);
        if (wp_buf_append_str(&fresh, ">") != WP_ERR_OK)
            vec_die("out of memory");
        wp_buf_fail_after(k);
        wp_err e = wp_json_write_node(&fresh, &doc, 0);
        wp_buf_fail_after(-1);
        if (e == WP_ERR_OK) {
            done = true;
            vec_check(fresh.len == sizeof sweep_out &&
                          memcmp(fresh.data + 1, sweep_out, fresh.len - 1) == 0,
                      NULL, "1.12", "document written differently after %ld allocations", k);
        } else {
            vec_check(e == WP_ERR_NO_MEMORY && fresh.len == 1, NULL, "CONV-4",
                      "allocation %ld: error %d, %zu bytes kept", k, (int)e, fresh.len);
        }
        wp_buf_free(&fresh);
    }
    vec_check(done, NULL, "CONV-4", "the document was never written");
    /* One allocation failing, with the output buffer already holding `pad` bytes so that its
       growth falls on each byte of the text in turn (and the stack's growth on each step). */
    for (size_t pad = 0; pad < 320; pad++) {
        for (long k = 0; k < 6; k++) {
            wp_buf fresh;
            wp_buf_init(&fresh);
            for (size_t i = 0; i < pad; i++)
                if (wp_buf_append_byte(&fresh, 'x') != WP_ERR_OK)
                    vec_die("out of memory");
            wp_buf_fail_after(k);
            wp_err e = wp_json_write_node(&fresh, &doc, 0);
            wp_buf_fail_after(-1);
            vec_check(e == WP_ERR_OK
                          ? fresh.len == pad + sizeof sweep_out - 1 &&
                                memcmp(fresh.data + pad, sweep_out, sizeof sweep_out - 1) == 0
                          : e == WP_ERR_NO_MEMORY && fresh.len == pad,
                      NULL, "CONV-4", "after %zu bytes, allocation %ld: error %d, length %zu", pad,
                      k, (int)e, fresh.len);
            wp_buf_free(&fresh);
        }
    }
    wp_buf_free(&out);
    wp_arena_free(arena);
    return vec_done("json_write");
}
