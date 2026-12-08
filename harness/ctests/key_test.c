/* Checks of WO-1.17 (core/src/key.h) against harness/vectors key.tsv:
   the key of a title (8.1). */
// covers: 8.1
#include "buf.h"
#include "key.h"
#include "vec.h"

int main(int argc, char **argv)
{
    wp_buf b;
    wp_buf_init(&b);
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "key.tsv"));
    while (vec_next(&v)) {
        size_t len, want_len;
        uint8_t *in = vec_bytes(&v, 1, &len);
        uint8_t *want = vec_bytes(&v, 2, &want_len);
        wp_buf_clear(&b);
        if (wp_buf_append_str(&b, ">") != WP_ERR_OK || wp_key(&b, in, len) != WP_ERR_OK)
            vec_die("out of memory");
        vec_check(b.len == want_len + 1 && b.data[0] == '>' &&
                      (want_len == 0 || memcmp(b.data + 1, want, want_len) == 0),
                  &v, "8.1", "key differs (%zu bytes, want %zu)", b.len - 1, want_len);
        free(in);
        free(want);
    }
    wp_buf_free(&b);
    return vec_done("key");
}
