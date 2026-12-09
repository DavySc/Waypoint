/* Checks of WO-2.04 (core/src/hlc.h) against harness/vectors hlc.tsv: the
   clock reading clamp (0.1), the stamp of a new edit (1.11, 1.12 step 3)
   and the clock warning (1.14), from the reference's Install.now,
   merge.next_stamp and App.clock_warning. */
// covers: 0.1, 1.11, 1.12, 1.14
#include <inttypes.h>

#include "hlc.h"
#include "stamp.h"
#include "vec.h"

static int64_t int64_at(const vec_file *v, int i)
{
    int64_t n;
    if (sscanf(vec_str(v, i), "%" SCNd64, &n) != 1)
        vec_die("%s:%ld: field %d is not an int64", v->path, v->number, i);
    return n;
}

int main(int argc, char **argv)
{
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "hlc.tsv"));
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        if (strcmp(kind, "now") == 0) {
            vec_check(wp_hlc_now(int64_at(&v, 1)) == int64_at(&v, 2), &v, "0.1", "reading %s",
                      vec_str(&v, 1));
        } else if (strcmp(kind, "next") == 0) {
            /* The reading is clamped first, as an action does (0.1). */
            const int64_t big_l = int64_at(&v, 1), big_c = int64_at(&v, 2);
            const int64_t now = wp_hlc_now(int64_at(&v, 3));
            const char *id = vec_str(&v, 4);
            const bool want = strcmp(vec_str(&v, 5), "-") != 0;
            wp_stamp s;
            memset(&s, 0x5a, sizeof s);
            wp_stamp before = s;
            bool got = wp_hlc_next(big_l, big_c, now, id, &s);
            vec_check(got == want, &v, "1.12", "next gave %d, want %d", got, want);
            if (want && got) {
                vec_check(s.l == int64_at(&v, 5) && s.c == int64_at(&v, 6) &&
                              strcmp(s.d, vec_str(&v, 7)) == 0,
                          &v, "1.12", "stamp %" PRId64 " %" PRId64 " %s, want %s %s %s", s.l, s.c,
                          s.d, vec_str(&v, 5), vec_str(&v, 6), vec_str(&v, 7));
                vec_check(s.l < WP_INT_LIMIT && s.c < WP_INT_LIMIT, &v, "1.12",
                          "stamp not below 2^53");
            } else {
                vec_check(memcmp(&s, &before, sizeof s) == 0, &v, "1.12",
                          "stamp written on refusal");
            }
        } else if (strcmp(kind, "warn") == 0) {
            const int64_t now = wp_hlc_now(int64_at(&v, 2));
            vec_check(wp_hlc_clock_wrong(int64_at(&v, 1), now) == (vec_int(&v, 3) == 1), &v, "1.14",
                      "L %s reading %s", vec_str(&v, 1), vec_str(&v, 2));
        } else {
            vec_die("%s:%ld: unknown vector kind %s", v.path, v.number, kind);
        }
    }
    return vec_done("hlc");
}
