/* Checks of WO-5.02 (core/src/timertext.h) against harness/vectors timertext.tsv. */
// covers: 6.5, 10.4, 10.5
#include <inttypes.h>

#include "buf.h"
#include "timertext.h"
#include "vec.h"
#include "vec_buf.h"

enum { NOW, DISPLAY, TOOK };

/* Calls the text function `which` with every room up to the text's
   length and the growing allocation failing (CONV-4), then checks the
   text and *amber. */
static void check_text(const vec_file *v, int which, int len, int64_t a, int64_t b_,
                       const char *want, bool want_amber, bool every_room, const char *rules)
{
    size_t n = strlen(want);
    for (size_t room = every_room ? 0 : n; room <= n + 1; room++) {
        wp_buf b;
        vec_buf_room(&b, room);
        bool amber = !want_amber;
        /* The last room has no failing allocation: the call must succeed. */
        bool hooked = room <= n;
        wp_buf_fail_after(hooked ? 0 : -1);
        wp_err e = which == NOW       ? wp_timertext_now(&b, len, a, &amber)
                   : which == DISPLAY ? wp_timertext_display(&b, len, a, b_)
                                      : wp_timertext_took(&b, len, a);
        wp_buf_fail_after(-1);
        if (e == WP_ERR_OK) {
            vec_check(vec_buf_is(&b, want), v, rules, "gave \"%.*s\", want \"%s\"",
                      (int)(b.len - VEC_BUF_PREFIX), (const char *)b.data + VEC_BUF_PREFIX, want);
            if (which == NOW)
                vec_check(amber == want_amber, v, rules, "*amber %d, want %d", amber, want_amber);
        } else {
            vec_check(hooked && e == WP_ERR_NO_MEMORY && vec_buf_is(&b, "") &&
                          (which != NOW || amber == !want_amber),
                      v, rules, "a failed call changed out or *amber (room %zu)", room);
        }
        wp_buf_free(&b);
    }
}

int main(int argc, char **argv)
{
    long texts = 0;
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "timertext.tsv"));
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        bool every_room = texts % 23 == 0;
        if (strcmp(kind, "elapsed") == 0) {
            int64_t now = vec_int(&v, 1), start = vec_int(&v, 2);
            int64_t got = wp_timertext_elapsed(now, start);
            vec_check(got == vec_int(&v, 3), &v, "6.5",
                      "elapsed(%" PRId64 ", %" PRId64 ") gave %" PRId64 ", want %lld", now, start,
                      got, vec_int(&v, 3));
        } else if (strcmp(kind, "now") == 0) {
            texts++;
            check_text(&v, NOW, (int)vec_int(&v, 1), vec_int(&v, 2), 0, vec_str(&v, 3),
                       vec_int(&v, 4) != 0, every_room, "10.4");
        } else if (strcmp(kind, "display") == 0) {
            texts++;
            check_text(&v, DISPLAY, (int)vec_int(&v, 1), vec_int(&v, 2), vec_int(&v, 3),
                       vec_str(&v, 4), false, every_room, "10.4");
        } else if (strcmp(kind, "took") == 0) {
            texts++;
            check_text(&v, TOOK, (int)vec_int(&v, 1), vec_int(&v, 2), 0, vec_str(&v, 3), false,
                       every_room, "10.5");
        } else {
            vec_die("%s:%ld: unknown vector kind %s", v.path, v.number, kind);
        }
    }
    return vec_done("timertext");
}
