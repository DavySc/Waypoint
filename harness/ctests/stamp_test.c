/* Checks of WO-1.11 (core/src/stamp.h) against harness/vectors stamp.tsv:
   the order of stamps and of (stamp, value) entries (1.5, 0.5). */
// covers: 1.5, 0.5
#include <inttypes.h>

#include "line.h"
#include "stamp.h"
#include "vec.h"

static int sign(int x)
{
    return (x > 0) - (x < 0);
}

static void stamp(vec_file *v, int col, wp_stamp *s)
{
    if (sscanf(vec_str(v, col), "%" SCNd64, &s->l) != 1 ||
        sscanf(vec_str(v, col + 1), "%" SCNd64, &s->c) != 1 || strlen(vec_str(v, col + 2)) != 16)
        vec_die("bad stamp in vector");
    memcpy(s->d, vec_str(v, col + 2), 17);
}

int main(int argc, char **argv)
{
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "stamp.tsv"));
    while (vec_next(&v)) {
        wp_stamp a, b;
        size_t la, lb;
        stamp(&v, 1, &a);
        uint8_t *va = vec_bytes(&v, 4, &la);
        stamp(&v, 5, &b);
        uint8_t *vb = vec_bytes(&v, 8, &lb);
        int want = (int)vec_int(&v, 9), want_stamp = (int)vec_int(&v, 10);
        vec_check(sign(wp_stamp_cmp(&a, &b)) == want_stamp, &v, "1.5", "stamp order");
        vec_check(sign(wp_stamp_cmp(&b, &a)) == -want_stamp, &v, "1.5", "stamp order reversed");
        vec_check(sign(wp_stamp_entry_cmp(&a, va, la, &b, vb, lb)) == want, &v, "0.5",
                  "entry order");
        vec_check(sign(wp_stamp_entry_cmp(&b, vb, lb, &a, va, la)) == -want, &v, "0.5",
                  "entry order reversed");
        free(va);
        free(vb);
    }
    return vec_done("stamp");
}
