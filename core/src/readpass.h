#ifndef WP_READPASS_H
#define WP_READPASS_H

#include "store.h"

/* The logs of one read pass (1.7) and N of 1.9, without the pass's last
   step.  *complete false when the pass stopped: the folder cannot be
   listed, or an own-id log in it cannot be read (1.10).  WP_ERR_CACHE
   when a cache transaction or read failed: the pass ends there and the
   caller applies 1.9.  When it reads a log while store->fresh is true it
   sets fresh false and rebuilding true (1.9). */
wp_err wp_readpass_logs(wp_store *store, bool *complete);

/* Test one line (1.3) and, if valid, apply it (1.5) in one transaction,
   with no log position (waypoint_test.h wp_test_apply_line). */
wp_err wp_readpass_apply_line(wp_store *store, const uint8_t *line, size_t len, bool *valid);

#endif /* WP_READPASS_H */
