/* Checks of WO-1.12 (core/src/day.h) against harness/vectors day.tsv, and
   a walk over every day from 1970-01-01 to 9999-12-31. */
// covers: 0.1, 2.1, 10.2
#include <limits.h>

#include "buf.h"
#include "day.h"
#include "vec.h"

static bool same(wp_date a, wp_date b)
{
    return a.year == b.year && a.month == b.month && a.day == b.day;
}

static const char *const NAMES[7] = {"Monday", "Tuesday",  "Wednesday", "Thursday",
                                     "Friday", "Saturday", "Sunday"};

static wp_date must_parse(const vec_file *v, const char *s)
{
    wp_date d = {0, 0, 0};
    if (!wp_day_parse((const uint8_t *)s, strlen(s), &d))
        vec_die("%s:%ld: wp_day_parse refused %s", v->path, v->number, s);
    return d;
}

static void check_day_row(const vec_file *v, wp_buf *buf)
{
    const char *day = vec_str(v, 1);
    wp_date d = {0, 0, 0};
    bool ok = wp_day_parse((const uint8_t *)day, strlen(day), &d);
    vec_check(ok, v, "2", "%s not parsed as a day", day);
    if (!ok)
        return;
    char text[11];
    wp_day_format(d, text);
    vec_check(strcmp(text, day) == 0, v, "2", "format gave %s, want %s", text, day);
    int wd = wp_day_weekday(d);
    vec_check(wd == (int)vec_int(v, 2), v, "0.1", "%s: weekday %d, want %lld", day, wd,
              vec_int(v, 2));
    vec_check(wd >= 0 && wd < 7 && strcmp(wp_day_weekday_name(wd), NAMES[wd]) == 0, v, "0.1",
              "weekday name");
    wp_buf_clear(buf);
    if (wp_day_long_text(buf, d) != WP_ERR_OK || wp_buf_terminate(buf) != WP_ERR_OK)
        vec_die("out of memory");
    vec_check(strcmp((const char *)buf->data, vec_str(v, 3)) == 0, v, "10.2",
              "%s: long text \"%s\", want \"%s\"", day, (const char *)buf->data, vec_str(v, 3));
    wp_date n = {0, 0, 0};
    bool has_next = wp_day_next(d, &n);
    if (strcmp(vec_str(v, 4), "-") == 0) {
        vec_check(!has_next, v, "0.1", "%s has a next day", day);
    } else {
        vec_check(has_next && same(n, must_parse(v, vec_str(v, 4))), v, "0.1", "%s: wrong next day",
                  day);
    }
    wp_date p = {0, 0, 0};
    bool has_prev = wp_day_prev(d, &p);
    if (strcmp(vec_str(v, 5), "-") == 0) {
        vec_check(!has_prev, v, "0.1", "%s has a previous day", day);
    } else {
        vec_check(has_prev && same(p, must_parse(v, vec_str(v, 5))), v, "0.1",
                  "%s: wrong previous day", day);
    }
}

int main(int argc, char **argv)
{
    wp_buf buf;
    wp_buf_init(&buf);
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "day.tsv"));
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        if (strcmp(kind, "day") == 0) {
            check_day_row(&v, &buf);
        } else if (strcmp(kind, "parse") == 0) {
            size_t len;
            uint8_t *s = vec_bytes(&v, 1, &len);
            wp_date d = {-1, -1, -1};
            bool ok = wp_day_parse(s, len, &d);
            bool want = vec_int(&v, 2) == 1;
            vec_check(ok == want, &v, "2", "parse gave %d, want %d", ok, want);
            if (ok && want)
                vec_check(d.year == vec_int(&v, 3) && d.month == vec_int(&v, 4) &&
                              d.day == vec_int(&v, 5),
                          &v, "2", "parse gave %d-%d-%d", d.year, d.month, d.day);
            free(s);
        } else if (strcmp(kind, "today") == 0) {
            wp_date t = wp_day_today((int)vec_int(&v, 1), (int)vec_int(&v, 2), (int)vec_int(&v, 3));
            char text[11];
            wp_day_format(t, text);
            vec_check(strcmp(text, vec_str(&v, 4)) == 0, &v, "0.1", "today gave %s, want %s", text,
                      vec_str(&v, 4));
        } else {
            vec_die("%s:%ld: unknown vector kind %s", v.path, v.number, kind);
        }
    }

    /* Every day of the range, walked with next: weekdays advance by one,
       format and parse agree, prev undoes next, compare orders them. */
    wp_date d = {1970, 1, 1};
    int wd = 3; /* 1970-01-01 was a Thursday */
    long days = 1;
    for (;;) {
        vec_check(wp_day_weekday(d) == wd, NULL, "0.1", "%d-%d-%d: weekday", d.year, d.month,
                  d.day);
        vec_check(strcmp(wp_day_weekday_name(wd), NAMES[wd]) == 0, NULL, "0.1", "weekday name");
        char text[11];
        wp_day_format(d, text);
        wp_date back = {0, 0, 0};
        vec_check(wp_day_parse((const uint8_t *)text, 10, &back) && same(back, d), NULL, "2",
                  "%s does not parse back", text);
        wp_date n = {0, 0, 0};
        if (!wp_day_next(d, &n))
            break;
        wp_date p = {0, 0, 0};
        vec_check(wp_day_prev(n, &p) && same(p, d), NULL, "0.1", "%s: prev(next) differs", text);
        vec_check(wp_day_compare(d, n) < 0 && wp_day_compare(n, d) > 0 && wp_day_compare(d, d) == 0,
                  NULL, "0.1", "%s: compare", text);
        d = n;
        wd = (wd + 1) % 7;
        days++;
    }
    vec_check(d.year == 9999 && d.month == 12 && d.day == 31, NULL, "0.1", "walk ended early");
    vec_check(days == 2932897, NULL, "2", "%ld days in the range, want 2932897", days);
    /* Malformed day texts (spec 2: YYYY-MM-DD, digits and two dashes only). */
    {
        static const char *const BAD[] = {"2024-01x01", "2024-ab-01", "2024-01-ab", "2024x01-01",
                                          "abcd-01-01"};
        for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++) {
            wp_date junk = {0, 0, 0};
            vec_check(!wp_day_parse((const uint8_t *)BAD[i], 10, &junk), NULL, "2",
                      "%s parsed as a day", BAD[i]);
        }
    }
    wp_buf_free(&buf);
    return vec_done("day");
}
