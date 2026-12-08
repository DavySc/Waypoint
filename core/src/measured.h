#ifndef WP_MEASURED_H
#define WP_MEASURED_H

#include <stddef.h>
#include <stdint.h>

/* A segment's [start, end) in milliseconds (2.3). */
typedef struct wp_interval {
    int64_t start, end;
} wp_interval;

/* 6.4: the total length in milliseconds of the union of the half-open
   intervals iv[0..n).  Reorders iv (sorts it by start, then end).  An
   interval with end <= start is empty and adds nothing.  iv may be NULL
   when n is 0.  Starts and ends are times of 0.1 (0 <= t < 2^53). */
int64_t wp_measured_union_ms(wp_interval *iv, size_t n);

/* 6.4: wp_measured_union_ms / 60000, rounded down. */
int64_t wp_measured_minutes(wp_interval *iv, size_t n);

#endif
