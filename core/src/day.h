#ifndef WP_DAY_H
#define WP_DAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "buf.h"

typedef struct wp_date {
    int year, month, day;
} wp_date;

/* A day by section 2: 10 bytes YYYY-MM-DD naming a real Gregorian date,
   year 1970..9999. */
bool wp_day_parse(const uint8_t *s, size_t len, wp_date *out);
void wp_day_format(wp_date d, char out[11]); /* "YYYY-MM-DD" + NUL */
/* Today from the device's local date (0.1): before 1970-01-01 gives
   1970-01-01, after 9999-12-31 gives 9999-12-31.  The input may be any
   ints, also an impossible date (MEM-4): month and day out of range clamp
   to the nearest real date of that month. */
wp_date wp_day_today(int year, int month, int day);
/* 0.1: -1 when the local year is before 1970 (today replaced by 1970-01-01), 1 when after
   9999 (by 9999-12-31), else 0. */
int wp_day_replaced(int year);
int wp_day_weekday(wp_date d);             /* 0 Monday .. 6 Sunday */
int wp_day_month_length(wp_date d);        /* the days of d's month, 28..31 */
bool wp_day_next(wp_date d, wp_date *out); /* false on 9999-12-31 */
bool wp_day_prev(wp_date d, wp_date *out); /* false on 1970-01-01 */
int wp_day_compare(wp_date a, wp_date b);
const char *wp_day_weekday_name(int weekday); /* "Monday".."Sunday" */
/* "7 December 2026" (10.2). */
wp_err wp_day_long_text(wp_buf *out, wp_date d);

#endif
