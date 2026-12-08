/* Checks of WO-5.01 (core/src/measured.h) against harness/vectors measured.tsv. */
// covers: 6.4
#include <inttypes.h>

#include "measured.h"
#include "vec.h"

#define MAX_IV 64

/* "s:e;s:e" or "-" into iv; returns the count. */
static size_t parse_set(const vec_file *v, const char *s, wp_interval *iv)
{
    size_t n = 0;
    if (strcmp(s, "-") == 0)
        return 0;
    while (*s) {
        if (n == MAX_IV || sscanf(s, "%" SCNd64 ":%" SCNd64, &iv[n].start, &iv[n].end) != 2)
            vec_die("%s:%ld: bad interval list", v->path, v->number);
        n++;
        s = strchr(s, ';');
        if (!s)
            break;
        s++;
    }
    return n;
}

int main(int argc, char **argv)
{
    static wp_interval iv[MAX_IV];
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "measured.tsv"));
    while (vec_next(&v)) {
        if (strcmp(vec_str(&v, 0), "set") != 0)
            vec_die("%s:%ld: unknown vector kind %s", v.path, v.number, vec_str(&v, 0));
        long long total = vec_int(&v, 2), minutes = vec_int(&v, 3);
        size_t n = parse_set(&v, vec_str(&v, 1), iv);
        int64_t got = wp_measured_union_ms(n ? iv : NULL, n);
        vec_check(got == total, &v, "6.4", "union of %s gave %" PRId64 ", want %lld",
                  vec_str(&v, 1), got, total);
        /* The intervals were reordered: the union is the same, and so are
           the minutes of the reordered set. */
        int64_t m = wp_measured_minutes(n ? iv : NULL, n);
        vec_check(m == minutes, &v, "6.4", "minutes of %s gave %" PRId64 ", want %lld",
                  vec_str(&v, 1), m, minutes);
        for (size_t i = 1; i < n; i++)
            vec_check(iv[i - 1].start < iv[i].start ||
                          (iv[i - 1].start == iv[i].start && iv[i - 1].end <= iv[i].end),
                      &v, "6.4", "after the call iv is not sorted by start, then end at %zu", i);
    }
    return vec_done("measured");
}
