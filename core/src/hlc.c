#include "hlc.h"

#include <string.h>

#include "err.h"

/* 1.14: the device clock is behind L by more than this many ms. */
#define WP_HLC_WRONG_AHEAD INT64_C(600000)

int64_t wp_hlc_now(int64_t reading)
{
    if (reading < 0 || reading >= WP_INT_LIMIT)
        return 0;
    return reading;
}

bool wp_hlc_next(int64_t big_l, int64_t big_c, int64_t now, const char install_id[17],
                 wp_stamp *stamp)
{
    WP_ASSERT(big_l >= 0 && big_l < WP_INT_LIMIT);
    WP_ASSERT(big_c >= 0 && big_c < WP_INT_LIMIT);
    WP_ASSERT(now >= 0 && now < WP_INT_LIMIT);

    int64_t l, c;
    if (now > big_l) {
        l = now;
        c = 0;
    } else {
        l = big_l;
        c = big_c + 1;
    }
    if (l >= WP_INT_LIMIT || c >= WP_INT_LIMIT)
        return false;
    stamp->l = l;
    stamp->c = c;
    memcpy(stamp->d, install_id, 17);
    return true;
}

bool wp_hlc_clock_wrong(int64_t big_l, int64_t now)
{
    WP_ASSERT(big_l >= 0 && big_l < WP_INT_LIMIT);
    WP_ASSERT(now >= 0 && now < WP_INT_LIMIT);
    return big_l - now > WP_HLC_WRONG_AHEAD;
}
