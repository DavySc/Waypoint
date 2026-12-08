#ifndef WP_CORE_H
#define WP_CORE_H

/* core/src/core.h: the wp_core of waypoint.h. */
#include "store.h"

struct wp_core {
    wp_arena *self; /* the arena this struct was allocated from */
    wp_store store;
    /* M3 adds the screen state. */
};

#endif /* WP_CORE_H */
