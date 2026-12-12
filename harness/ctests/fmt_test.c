/* Checks of WO-1.13 (core/src/fmt.h) against harness/vectors fmt.tsv. */
// covers: 0.4, 1.9, 10.4, 10.7
#include "buf.h"
#include "fmt.h"
#include "vec.h"

int main(int argc, char **argv)
{
    wp_buf b;
    wp_buf_init(&b);
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "fmt.tsv"));
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        long long n = vec_int(&v, 1);
        const char *rules = "0.4";
        wp_buf_clear(&b);
        /* Text is appended: keep a prefix to see that it is kept. */
        if (wp_buf_append_str(&b, ">") != WP_ERR_OK)
            vec_die("out of memory");
        wp_err e = WP_ERR_OK;
        if (strcmp(kind, "minutes") == 0) {
            e = wp_fmt_minutes(&b, (int64_t)n);
        } else if (strcmp(kind, "time_of_day") == 0) {
            rules = "10.7";
            e = wp_fmt_time_of_day(&b, (int)n);
        } else if (strcmp(kind, "timer") == 0) {
            rules = "10.4";
            e = wp_fmt_timer(&b, (int64_t)n);
        } else if (strcmp(kind, "damaged") == 0) {
            rules = "1.9";
            e = wp_fmt_damaged(&b, (int64_t)n);
        } else {
            vec_die("%s:%ld: unknown vector kind %s", v.path, v.number, kind);
        }
        if (e != WP_ERR_OK || wp_buf_terminate(&b) != WP_ERR_OK)
            vec_die("out of memory");
        const char *got = (const char *)b.data;
        vec_check(got[0] == '>' && strcmp(got + 1, vec_str(&v, 2)) == 0, &v, rules,
                  "%s(%lld) gave \"%s\", want \"%s\"", kind, n, got + 1, vec_str(&v, 2));
    }
    /* MEM-4: a value outside the documented range is clamped to the nearest valid one. */
    struct {
        const char *what;
        wp_err (*fn)(wp_buf *, int64_t);
        int64_t n;
        const char *want;
    } clamp[] = {
        {"minutes", wp_fmt_minutes, -1, "0 min"},
        {"timer", wp_fmt_timer, -1, "0:00"},
        {"damaged", wp_fmt_damaged, -3, "0 damaged lines skipped"},
    };
    for (size_t i = 0; i < sizeof clamp / sizeof *clamp; i++) {
        wp_buf_clear(&b);
        if (clamp[i].fn(&b, clamp[i].n) != WP_ERR_OK || wp_buf_terminate(&b) != WP_ERR_OK)
            vec_die("out of memory");
        vec_check(strcmp((const char *)b.data, clamp[i].want) == 0, NULL, "0.4",
                  "%s(%lld) gave \"%s\", want \"%s\"", clamp[i].what, (long long)clamp[i].n, b.data,
                  clamp[i].want);
    }
    static const struct {
        int t;
        const char *want;
    } tod[] = {{-1, "00:00"}, {-2000, "00:00"}, {1440, "23:59"}, {100000, "23:59"}};
    for (size_t i = 0; i < sizeof tod / sizeof *tod; i++) {
        wp_buf_clear(&b);
        if (wp_fmt_time_of_day(&b, tod[i].t) != WP_ERR_OK || wp_buf_terminate(&b) != WP_ERR_OK)
            vec_die("out of memory");
        vec_check(strcmp((const char *)b.data, tod[i].want) == 0, NULL, "10.7",
                  "time_of_day(%d) gave \"%s\", want \"%s\"", tod[i].t, b.data, tod[i].want);
    }
    wp_buf_free(&b);
    return vec_done("fmt");
}
