#ifndef WP_HLC_H
#define WP_HLC_H

#include <stdbool.h>
#include <stdint.h>

#include "stamp.h" /* wp_stamp, WP_INT_LIMIT */

/* 0.1: "A clock reading below 0 or not below 2^53 is replaced by 0." */
int64_t wp_hlc_now(int64_t reading);

/* 1.12 step 3.  (big_l, big_c) is (L, C) of 1.11, `now` the action's now
   (from wp_hlc_now), `install_id` 16 lowercase hex + NUL.  True with
   *stamp filled; false when step 3 stops (l or c would be 2^53 or more),
   *stamp untouched. */
bool wp_hlc_next(int64_t big_l, int64_t big_c, int64_t now, const char install_id[17],
                 wp_stamp *stamp);

/* 1.14: L is more than 600000 ahead of `now` (from wp_hlc_now). */
bool wp_hlc_clock_wrong(int64_t big_l, int64_t now);

#endif /* WP_HLC_H */
