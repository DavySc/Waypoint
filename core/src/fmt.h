#ifndef WP_FMT_H
#define WP_FMT_H

#include <stdint.h>

#include "buf.h"

wp_err wp_fmt_minutes(wp_buf *out, int64_t minutes); /* 0.4, minutes >= 0 */
wp_err wp_fmt_time_of_day(wp_buf *out, int t);       /* 10.7: "09:30", 0 <= t <= 1439 */
/* 10.4: "M:SS" from milliseconds >= 0: whole minutes, colon, two-digit
   seconds, seconds rounded down. */
wp_err wp_fmt_timer(wp_buf *out, int64_t ms);
wp_err wp_fmt_damaged(wp_buf *out, int64_t n); /* 1.9, n >= 1 */
/* 1.15: "1 conflict copy in the folder" or "N conflict copies in the folder", n >= 1. */
wp_err wp_fmt_conflicts(wp_buf *out, uint64_t n);
/* 1.15: "last change today", "last change yesterday" or "last change N days ago" for a
   last change at `l` and the start of today `start` (both 0 <= t < 2^53): today when
   l >= start, else N the least integer >= 1 with l >= start - N * 86400000. */
wp_err wp_fmt_last_change(wp_buf *out, int64_t l, int64_t start);

#endif /* WP_FMT_H */
