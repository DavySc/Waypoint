#ifndef WP_FIT_H
#define WP_FIT_H

#include <stdbool.h>
#include <stdint.h>

#include "buf.h"

/* 5.2: append the day line for `free_min` = budget - load ("N free",
   "Fits exactly" or "N over"); *amber is true for "N over". */
wp_err wp_fit_day_line(wp_buf *out, int64_t free_min, bool *amber);

/* One offer of the panel (5.4).  The two lines are in the wp_buf passed
   to wp_fit_offer_lines, at these offsets (MEM-1: offsets, not pointers). */
typedef struct wp_fit_offer {
    wp_span first;    /* "<weekday> then has N free" and the other two forms */
    bool first_amber; /* true for "<weekday> is still N over" */
    wp_span second;   /* "<next weekday> would be N over"; len 0 when absent */
    bool blue;        /* the Move button is primary: src >= 0 and dst >= 0 */
} wp_fit_offer;

/* 5.4 for a task of length `len` (1..1440) on day D, with
   `free_day` = free(D), `free_next` = free(D + 1) and `weekday` the
   weekday of D (0 Monday .. 6 Sunday, as wp_day_weekday).  Appends the
   first line and then the second line, if there is one, to `out` and
   fills *offer.  On failure `out` and *offer are as they were. */
wp_err wp_fit_offer_lines(wp_buf *out, int64_t free_day, int64_t free_next, int len, int weekday,
                          wp_fit_offer *offer);

/* What 5.5 orders offers by. `id` is the task's NUL-terminated id. */
typedef struct wp_fit_order {
    bool blue;
    int len;
    const char *id;
} wp_fit_order;

/* 5.5: negative when `a` is listed before `b`, positive when after, 0 for
   the same id.  Blue first, then len descending, then id in byte order. */
int wp_fit_offer_cmp(const wp_fit_order *a, const wp_fit_order *b);

#endif /* WP_FIT_H */
