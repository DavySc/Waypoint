/* Checks of WO-1.05 (core/src/title.h) against harness/vectors title.tsv. */
// covers: 0.5, 3.1
#include "buf.h"
#include "title.h"
#include "vec.h"

int main(int argc, char **argv)
{
    wp_buf b;
    wp_buf_init(&b);
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "title.tsv"));
    while (vec_next(&v)) {
        size_t len, want_len;
        uint8_t *in = vec_bytes(&v, 1, &len);
        uint8_t *want = vec_bytes(&v, 2, &want_len);
        wp_buf_clear(&b);
        if (wp_buf_append_str(&b, ">") != WP_ERR_OK || wp_title_clean(in, len, &b) != WP_ERR_OK)
            vec_die("out of memory");
        vec_check(b.len == want_len + 1 && b.data[0] == '>' &&
                      (want_len == 0 || memcmp(b.data + 1, want, want_len) == 0),
                  &v, "3.1", "cleaned title differs (%zu bytes, want %zu)", b.len - 1, want_len);
        free(in);
        free(want);
    }
    wp_buf_free(&b);
    return vec_done("title");
}
