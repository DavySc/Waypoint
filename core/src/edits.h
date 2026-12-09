#ifndef WP_EDITS_H
#define WP_EDITS_H

#include "store.h"
#include "line_build.h" /* wp_out_write */

typedef enum wp_edits_outcome {
    WP_EDITS_WRITTEN = 0, /* steps 1-6 done */
    WP_EDITS_DROPPED,     /* step 1 left no write */
    WP_EDITS_REFUSED,     /* step 3: stamp limit */
    WP_EDITS_DISABLED,    /* "Folder unavailable" mode or the app has ended (1.10) */
    WP_EDITS_BEHIND,      /* step 2: not caught up; store->due = WP_DUE_CATCH_UP */
    WP_EDITS_FAILED,      /* step 5 failed; store->unavailable = true */
    WP_EDITS_REBUILT      /* step 6 failed; 1.9 (store->due or store->exit) */
} wp_edits_outcome;

/* Make one edit (1.12) of `count` >= 1 writes, values in the form of 1.12
   step 4 (wp_json_write_*), at the action's `now` (wp_hlc_now).  On
   WP_ERR_OK *outcome says how it ended; for WRITTEN *stamp is its stamp
   and kept[i] (the caller gives `count` of them) says whether step 1 kept
   write i.  Nothing here runs what store->due asks: the caller does,
   after the action (wp_store_after_action).
   Memory: wp_edits_make resets store->arena (and may run a due cache
   rebuild, which does too), so `writes` and `kept` must not live in it.
   WP_ERR_NO_MEMORY before step 5 changed nothing.  After step 5 the line
   is in the own log: store->due is WP_DUE_CATCH_UP, so the next read
   applies it, though the call gave WP_ERR_NO_MEMORY. */
wp_err wp_edits_make(wp_store *store, int64_t now, const wp_out_write *writes, size_t count,
                     bool *kept, wp_edits_outcome *outcome, wp_stamp *stamp);

#endif /* WP_EDITS_H */
