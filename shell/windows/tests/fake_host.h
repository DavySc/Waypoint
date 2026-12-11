/* A host for tests of the shell's core thread: fixed clock and date, no
   folder, everything else succeeds. */
#ifndef WPW_FAKE_HOST_H
#define WPW_FAKE_HOST_H

#include "waypoint.h"

#include <string.h>

static int64_t fake_now(void *ctx)
{
    (void)ctx;
    return 1796601600000; /* 2026-12-07 00:00 UTC */
}

static void fake_date(void *ctx, int *y, int *m, int *d)
{
    (void)ctx;
    *y = 2026;
    *m = 12;
    *d = 7;
}

static int64_t fake_today_start(void *ctx)
{
    (void)ctx;
    return 1796601600000; /* 2026-12-07 00:00 UTC */
}

static bool fake_lock(void *ctx)
{
    (void)ctx;
    return true;
}

static wp_host fake_host(void)
{
    wp_host h;
    memset(&h, 0, sizeof h);
    h.clock.now_ms = fake_now;
    h.clock.local_date = fake_date;
    h.clock.today_start_ms = fake_today_start;
    h.private_storage.take_lock = fake_lock;
    h.private_storage.default_folder = "/tmp/waypoint";
    h.private_storage.cache_path = ":memory:";
    return h;
}

#endif
