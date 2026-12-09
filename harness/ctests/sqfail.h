/* harness/ctests/sqfail.h: SQLite's allocator failing on demand.  wp_buf_fail_after fails the core's own
   allocations only.  The cache maps SQLITE_NOMEM to WP_ERR_NO_MEMORY, and that is the only way for step 6
   of 1.12 to run out of memory with the line already in the log (nothing of step 6 allocates through
   wp_buf), so the sweeps "every allocation failing in turn" of the checks of the edit helper are also made
   with SQLite's allocator failing in turn.  sq_install() goes first thing in main, before SQLite is
   used (sqlite3_config); sq_fail_after(k) makes the k-th SQLite allocation from now fail (0: the next
   one), sq_fail_after(-1) makes none fail.  Include after the C library headers and sqlite3.h. */
#ifndef WP_TEST_SQFAIL_H
#define WP_TEST_SQFAIL_H

#include <sqlite3.h>

#include "vec.h"

static sqlite3_mem_methods sq_real;
static long sq_countdown = -1;

static inline bool sq_fire(void)
{
    if (sq_countdown < 0)
        return false;
    if (sq_countdown == 0) {
        sq_countdown = -1;
        return true;
    }
    sq_countdown--;
    return false;
}

static void *sq_malloc(int n)
{
    return sq_fire() ? NULL : sq_real.xMalloc(n);
}

static void *sq_realloc(void *p, int n)
{
    return sq_fire() ? NULL : sq_real.xRealloc(p, n);
}

static void sq_free(void *p)
{
    sq_real.xFree(p);
}

static int sq_size(void *p)
{
    return sq_real.xSize(p);
}

static int sq_roundup(int n)
{
    return sq_real.xRoundup(n);
}

static int sq_init(void *app)
{
    (void)app;
    return sq_real.xInit(sq_real.pAppData);
}

static void sq_shutdown(void *app)
{
    (void)app;
    sq_real.xShutdown(sq_real.pAppData);
}

static inline void sq_fail_after(long k)
{
    sq_countdown = k;
}

static inline void sq_install(void)
{
    if (sqlite3_config(SQLITE_CONFIG_GETMALLOC, &sq_real) != SQLITE_OK)
        vec_die("cannot read SQLite's allocator");
    sqlite3_mem_methods hook = {sq_malloc, sq_free, sq_realloc, sq_size, sq_roundup, sq_init,
                                sq_shutdown, NULL};
    if (sqlite3_config(SQLITE_CONFIG_MALLOC, &hook) != SQLITE_OK)
        vec_die("cannot hook SQLite's allocator");
}

#endif
