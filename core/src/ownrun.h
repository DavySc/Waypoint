#ifndef WP_OWNRUN_H
#define WP_OWNRUN_H

/* core/src/ownrun.h: this install's run (2.4). */
#include "store.h"

/* The effective `run` (1.6) of the item "r" + store->install_id.
   *running false when it is null.  Otherwise *task and *task_len are its
   `task` string decoded (any string, also one holding U+0000), copied into
   `arena`, and *start is its `start`.  WP_ERR_CACHE: reading the cache
   failed (the caller applies 1.9).  WP_ERR_NO_MEMORY.  On error the
   out-parameters are untouched. */
wp_err wp_ownrun_get(wp_store *store, wp_arena *arena, bool *running, const uint8_t **task,
                     size_t *task_len, int64_t *start);

#endif /* WP_OWNRUN_H */
