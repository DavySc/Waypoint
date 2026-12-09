#ifndef WP_OFFERS_H
#define WP_OFFERS_H

/* core/src/offers.h: "does the day fit" (5.1, 5.3-5.5) over decoded
   records.  Pure: no cache, no clock, no host.  The caller gives the
   records (wp_items), today and this install's run (ownrun.h). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "buf.h"
#include "day.h"
#include "fit.h"
#include "record.h"

/* 5.1: budget[weekday of `day`] minus the sum of `len` of the tasks with
   visible true whose place is on `day` (place.on_day and the same day),
   done or not.  Can be far below -1440: int64_t. */
int64_t wp_offers_free(const wp_task_rec *tasks, size_t n, const int budget[7], wp_date day);

/* One offer of the panel (5.3, 5.4). */
typedef struct wp_offers_offer {
    size_t task;        /* index into `tasks` */
    const char *first;  /* 5.4 first line, NUL-terminated, in `arena` */
    bool first_amber;   /* "is still N over" */
    const char *second; /* 5.4 "<weekday> would be N over", or NULL */
    bool blue;          /* the Move button is primary */
} wp_offers_offer;

/* 5.3-5.5: the offers of `day`, in the order of 5.5, allocated in
   `arena`.  `today` is the local date (0.1).  `run_task` and `run_len`:
   the `task` of this install's run (2.4) as bytes, any string; NULL when
   the run is null.  *list NULL when *count is 0.  WP_ERR_NO_MEMORY: *list
   and *count untouched. */
wp_err wp_offers_list(const wp_task_rec *tasks, size_t n, const int budget[7], wp_date day,
                      wp_date today, const uint8_t *run_task, size_t run_len, wp_arena *arena,
                      const wp_offers_offer **list, size_t *count);

/* True when the task with id `task` (17 characters) is in `list`. */
bool wp_offers_has(const wp_offers_offer *list, size_t count, const wp_task_rec *tasks,
                   const wp_id *task);

#endif /* WP_OFFERS_H */
