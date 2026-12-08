/* Checks of WO-1.04 (core/src/input.h) against harness/vectors input.tsv. */
// covers: 0.3
#include "buf.h"
#include "input.h"
#include "vec.h"

int main(int argc, char **argv)
{
    wp_buf b;
    wp_buf_init(&b);
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "input.tsv"));
    while (vec_next(&v)) {
        size_t len, want_len;
        uint8_t *in = vec_bytes(&v, 1, &len);
        uint8_t *want = vec_bytes(&v, 2, &want_len);
        wp_buf_clear(&b);
        if (wp_buf_append_str(&b, ">") != WP_ERR_OK || wp_input_clean(in, len, &b) != WP_ERR_OK)
            vec_die("out of memory");
        vec_check(b.len == want_len + 1 && b.data[0] == '>' &&
                      (want_len == 0 || memcmp(b.data + 1, want, want_len) == 0),
                  &v, "0.3", "cleaned text differs (%zu bytes, want %zu)", b.len - 1, want_len);
        free(in);
        free(want);
    }
    /* CONV-4: on failure the buffer keeps its old length. */
    for (long k = 0; k < 4; k++) {
        wp_buf c;
        wp_buf_init(&c);
        if (wp_buf_append_str(&c, "keep") != WP_ERR_OK)
            vec_die("out of memory");
        static const uint8_t text[] = "a long enough text that the buffer has to grow past 64 bytes"
                                      " at least once, maybe twice, to hold it all";
        wp_buf_fail_after(k);
        wp_err e = wp_input_clean(text, sizeof text - 1, &c);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || (e == WP_ERR_NO_MEMORY && c.len == 4), NULL, "CONV-4",
                  "failed clean changed the length to %zu", c.len);
        wp_buf_free(&c);
    }
    wp_buf_free(&b);
    return vec_done("input");
}
