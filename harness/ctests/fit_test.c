/* Checks of WO-4.01 (core/src/fit.h) against harness/vectors fit.tsv. */
// covers: 5.2, 5.4, 5.5, M1c
#include <inttypes.h>

#include "buf.h"
#include "fit.h"
#include "vec.h"
#include "vec_buf.h"

static bool span_is(const wp_buf *b, wp_span s, const char *want)
{
    size_t n = strlen(want);
    return s.len == n && s.off >= VEC_BUF_PREFIX && s.off + s.len <= b->len &&
           (n == 0 || memcmp(b->data + s.off, want, n) == 0);
}

static void check_day(const vec_file *v)
{
    int64_t free = vec_int(v, 1);
    const char *text = vec_str(v, 2);
    bool want_amber = vec_int(v, 3) != 0;
    for (size_t room = 0; room <= strlen(text) + 1; room++) {
        wp_buf b;
        vec_buf_room(&b, room);
        bool amber = !want_amber;
        /* The last room has no failing allocation: the call must succeed. */
        bool hooked = room <= strlen(text);
        wp_buf_fail_after(hooked ? 0 : -1);
        wp_err e = wp_fit_day_line(&b, free, &amber);
        wp_buf_fail_after(-1);
        if (e == WP_ERR_OK)
            vec_check(vec_buf_is(&b, text) && amber == want_amber, v, "5.2",
                      "day line for free %" PRId64 " is wrong (want \"%s\", amber %d)", free, text,
                      want_amber);
        else
            vec_check(hooked && e == WP_ERR_NO_MEMORY && vec_buf_is(&b, "") && amber == !want_amber,
                      v, "5.2", "a failed day line changed out or *amber (room %zu)", room);
        wp_buf_free(&b);
    }
}

static void check_offer(const vec_file *v, bool every_room)
{
    int64_t fd = vec_int(v, 1), fn = vec_int(v, 2);
    int len = (int)vec_int(v, 3), wd = (int)vec_int(v, 4);
    const char *first = vec_str(v, 5);
    bool first_amber = vec_int(v, 6) != 0;
    const char *second = strcmp(vec_str(v, 7), "-") == 0 ? "" : vec_str(v, 7);
    bool blue = vec_int(v, 8) != 0;
    size_t total = strlen(first) + strlen(second);
    for (size_t room = every_room ? 0 : total; room <= total + 1; room++) {
        wp_buf b;
        vec_buf_room(&b, room);
        wp_fit_offer o, before;
        memset(&o, 0xa5, sizeof o);
        before = o;
        /* The last room has no failing allocation: the call must succeed. */
        bool hooked = room <= total;
        wp_buf_fail_after(hooked ? 0 : -1);
        wp_err e = wp_fit_offer_lines(&b, fd, fn, len, wd, &o);
        wp_buf_fail_after(-1);
        if (e != WP_ERR_OK) {
            vec_check(hooked && e == WP_ERR_NO_MEMORY && vec_buf_is(&b, "") &&
                          memcmp(&o, &before, sizeof o) == 0,
                      v, "5.4", "a failed offer changed out or *offer (room %zu)", room);
            wp_buf_free(&b);
            continue;
        }
        vec_check(span_is(&b, o.first, first), v, "5.4",
                  "offer(%" PRId64 ", %" PRId64 ", %d, %d): first line is not \"%s\"", fd, fn, len,
                  wd, first);
        vec_check(o.first_amber == first_amber, v, "5.4",
                  "offer(%" PRId64 ", %" PRId64 ", %d, %d): first_amber %d, want %d", fd, fn, len,
                  wd, o.first_amber, first_amber);
        vec_check(span_is(&b, o.second, second), v, "5.4",
                  "offer(%" PRId64 ", %" PRId64 ", %d, %d): second line is not \"%s\"", fd, fn, len,
                  wd, second);
        vec_check(o.blue == blue, v, "5.4, M1c",
                  "offer(%" PRId64 ", %" PRId64 ", %d, %d): blue %d, want %d", fd, fn, len, wd,
                  o.blue, blue);
        vec_check(b.len == VEC_BUF_PREFIX + total && o.first.off == VEC_BUF_PREFIX &&
                      (o.second.len == 0 || o.second.off == o.first.off + o.first.len),
                  v, "5.4", "the lines are not appended in order, first then second");
        wp_buf_free(&b);
    }
}

static int sign(int x)
{
    return (x > 0) - (x < 0);
}

int main(int argc, char **argv)
{
    long offers = 0;
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "fit.tsv"));
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        if (strcmp(kind, "day") == 0) {
            check_day(&v);
        } else if (strcmp(kind, "offer") == 0) {
            check_offer(&v, offers++ % 29 == 0);
        } else if (strcmp(kind, "order") == 0) {
            const wp_fit_order a = {vec_int(&v, 1) != 0, (int)vec_int(&v, 2), vec_str(&v, 3)};
            const wp_fit_order b = {vec_int(&v, 4) != 0, (int)vec_int(&v, 5), vec_str(&v, 6)};
            int got = sign(wp_fit_offer_cmp(&a, &b));
            vec_check(got == vec_int(&v, 7), &v, "5.5",
                      "cmp((%d, %d, %s), (%d, %d, %s)) has sign %d, want %lld", a.blue, a.len, a.id,
                      b.blue, b.len, b.id, got, vec_int(&v, 7));
        } else {
            vec_die("%s:%ld: unknown vector kind %s", v.path, v.number, kind);
        }
    }
    return vec_done("fit");
}
