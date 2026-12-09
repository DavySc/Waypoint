#ifndef WP_CORE_H
#define WP_CORE_H

/* core/src/core.h: the wp_core of waypoint.h. */
#include "store.h"

struct wp_core {
    wp_arena *self; /* the arena this struct was allocated from */
    wp_store store;
    /* M3 adds the screen state. */
};

/* Cache faults for the next wp_open (waypoint_test.h, wp_test_fail_cache
   with a NULL core); after a wp_open that made no core, what it left. */
extern wp_cache_faults wp_open_faults;
/* wp_open_faults is for tests only (wp_test_fail_cache with a NULL core)
   and is not thread-safe: it is non-zero only when a test has set it. */

#endif /* WP_CORE_H */
