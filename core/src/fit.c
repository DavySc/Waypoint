#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "buf.h"
#include "day.h"
#include "err.h"
#include "fit.h"
#include "fmt.h"

/* Appends `before`, then N as text (0.4) for n >= 0, then `after`. */
static wp_err append_n(wp_buf *out, const char *before, int64_t n, const char *after)
{
    wp_err e = wp_buf_append_str(out, before);
    if (e == WP_ERR_OK)
        e = wp_fmt_minutes(out, n);
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(out, after);
    return e;
}

wp_err wp_fit_day_line(wp_buf *out, int64_t free_min, bool *amber)
{
    size_t start = out->len;
    wp_err e;
    if (free_min > 0)
        e = append_n(out, "", free_min, " free");
    else if (free_min == 0)
        e = wp_buf_append_str(out, "Fits exactly");
    else
        e = append_n(out, "", -free_min, " over");
    if (e != WP_ERR_OK) {
        out->len = start;
        return e;
    }
    *amber = free_min < 0;
    return WP_ERR_OK;
}

wp_err wp_fit_offer_lines(wp_buf *out, int64_t free_day, int64_t free_next, int len, int weekday,
                          wp_fit_offer *offer)
{
    size_t start = out->len;
    int64_t src = free_day + len;
    int64_t dst = free_next - len;
    const char *day = wp_day_weekday_name(weekday);
    const char *next = wp_day_weekday_name((weekday + 1) % 7);
    wp_fit_offer o;
    wp_err e = wp_buf_append_str(out, day);

    if (e == WP_ERR_OK) {
        if (src > 0)
            e = append_n(out, " then has ", src, " free");
        else if (src == 0)
            e = wp_buf_append_str(out, " then fits exactly");
        else
            e = append_n(out, " is still ", -src, " over");
    }
    if (e == WP_ERR_OK) {
        o.first = (wp_span){start, out->len - start};
        o.second = (wp_span){out->len, 0};
        if (dst < 0) {
            e = wp_buf_append_str(out, next);
            if (e == WP_ERR_OK)
                e = append_n(out, " would be ", -dst, " over");
            o.second.len = out->len - o.second.off;
        }
    }
    if (e != WP_ERR_OK) {
        out->len = start;
        return e;
    }
    o.first_amber = src < 0;
    o.blue = src >= 0 && dst >= 0;
    *offer = o;
    return WP_ERR_OK;
}

int wp_fit_offer_cmp(const wp_fit_order *a, const wp_fit_order *b)
{
    if (a->blue != b->blue)
        return a->blue ? -1 : 1;
    if (a->len != b->len)
        return a->len > b->len ? -1 : 1;
    return strcmp(a->id, b->id);
}
