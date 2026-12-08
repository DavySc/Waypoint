#ifndef WP_TIMERTEXT_H
#define WP_TIMERTEXT_H

#include <stdbool.h>
#include <stdint.h>

#include "buf.h"

/* 6.5: elapsed minutes of a timer started at `start`, at `now`:
   max(0, floor((now - start) / 60000)).  Both are times of 0.1. */
int64_t wp_timertext_elapsed(int64_t now, int64_t start);

/* 10.4: append text 2 of the running card for a task of length `len`
   (0..1440) and `elapsed` minutes (>= 0); *amber is true for "N over". */
wp_err wp_timertext_now(wp_buf *out, int len, int64_t elapsed, bool *amber);

/* 10.4: append the large timer display ("M:SS") at `now` for a timer
   started at `start` on a task of length `len` (0..1440). */
wp_err wp_timertext_display(wp_buf *out, int len, int64_t now, int64_t start);

/* 10.5: append text 2 of a done task's card with `measured` minutes
   (>= 1, 6.4) and length `len` (0..1440). */
wp_err wp_timertext_took(wp_buf *out, int len, int64_t measured);

#endif /* WP_TIMERTEXT_H */
