#ifndef WP_FOLDS_H
#define WP_FOLDS_H

/* core/src/folds.h: which cards are unfolded (10.7; docs/PLAN.md D-S-1).
   Task ids in memory only, kept while the app runs and changed only by the
   two fold controls; every start begins with none (10.1). */
#include <stdbool.h>

#include "buf.h"
#include "waypoint.h"

typedef struct wp_folds {
    wp_buf ids; /* the unfolded tasks, WP_FOLDS_ID bytes each, in no order */
} wp_folds;

void wp_folds_init(wp_folds *f); /* none unfolded, no allocation */
void wp_folds_free(wp_folds *f);
/* True when the card of `task` is unfolded. */
bool wp_folds_unfolded(const wp_folds *f, const wp_id *task);
/* Unfold (`unfolded` true) or fold the card of `task`.  WP_ERR_NO_MEMORY:
   nothing changed. */
wp_err wp_folds_set(wp_folds *f, const wp_id *task, bool unfolded);

#endif /* WP_FOLDS_H */
