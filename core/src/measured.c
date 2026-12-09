#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "measured.h"

#define WP_MEASURED_MINUTE_MS 60000

/* Orders by start, then by end; no subtraction, so no overflow. */
static int compare_interval(const void *a, const void *b)
{
    const wp_interval *x = a;
    const wp_interval *y = b;
    if (x->start != y->start)
        return x->start < y->start ? -1 : 1;
    if (x->end != y->end)
        return x->end < y->end ? -1 : 1;
    return 0;
}

int64_t wp_measured_union_ms(wp_interval *iv, size_t n)
{
    int64_t total = 0;
    int64_t reached = INT64_MIN; /* the end of what is already counted */
    if (n == 0)
        return 0;
    qsort(iv, n, sizeof iv[0], compare_interval);
    for (size_t i = 0; i < n; i++) {
        if (iv[i].end <= iv[i].start)
            continue;
        if (iv[i].start > reached)
            reached = iv[i].start;
        if (iv[i].end > reached) {
            total += iv[i].end - reached;
            reached = iv[i].end;
        }
    }
    return total;
}

int64_t wp_measured_minutes(wp_interval *iv, size_t n)
{
    return wp_measured_union_ms(iv, n) / WP_MEASURED_MINUTE_MS;
}
