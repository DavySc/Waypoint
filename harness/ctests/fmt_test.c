/* Checks of WO-1.13 (core/src/fmt.h) against harness/vectors fmt.tsv. */
// covers: 0.4, 1.9, 1.15, 10.4, 10.7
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
        } else if (strcmp(kind, "conflicts") == 0) {
            rules = "1.15";
            e = wp_fmt_conflicts(&b, (uint64_t)n);
        } else if (strcmp(kind, "last_change") == 0) {
            /* l, then the start of today; the text in the column after them. */
            rules = "1.15";
            e = wp_fmt_last_change(&b, (int64_t)n, (int64_t)vec_int(&v, 2));
        } else {
            vec_die("%s:%ld: unknown vector kind %s", v.path, v.number, kind);
        }
        if (e != WP_ERR_OK || wp_buf_terminate(&b) != WP_ERR_OK)
            vec_die("out of memory");
        const char *got = (const char *)b.data;
        const char *want = vec_str(&v, strcmp(kind, "last_change") == 0 ? 3 : 2);
        vec_check(got[0] == '>' && strcmp(got + 1, want) == 0, &v, rules,
                  "%s(%lld) gave \"%s\", want \"%s\"", kind, n, got + 1, want);
    }
    wp_buf_free(&b);
    return vec_done("fmt");
}
