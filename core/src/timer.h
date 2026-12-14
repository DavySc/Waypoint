#ifndef WP_TIMER_H
#define WP_TIMER_H

/* core/src/timer.h: the arithmetic and values of section 6 (the timer),
   below the rules of actions.c (docs/PLAN.md "M5 decomposition"). */
#include "store.h"

/* 6.2: the end `e` of a timer started at `run_start` and ended with wanted
   end `x` at `now`: max(run_start, min(x, now)).  A segment is written
   only when e > run_start. */
int64_t wp_timer_end(int64_t run_start, int64_t x, int64_t now);

/* 6.5: the threshold T of a task of length `len` (0..1440), in minutes. */
int64_t wp_timer_threshold(int len);

/* 6.5: the snooze.  `loaded` false: app-private storage has not been
   asked yet.  `set` false: there is none. */
typedef struct wp_snooze {
    bool loaded;
    bool set;
    int64_t start;   /* the `run.start` it was made for */
    int64_t minutes; /* the elapsed minutes at which the question comes back */
} wp_snooze;

/* 6.5: the elapsed minutes at which the question shows for a timer started
   at `run_start` on a task of length `len`: the snooze's while it counts
   (its start equals `run_start`), else T. */
int64_t wp_timer_limit(int64_t run_start, int len, const wp_snooze *snooze);
/* 6.5: the question shows at `now` (elapsed minutes >= wp_timer_limit). */
bool wp_timer_question(int64_t run_start, int len, const wp_snooze *snooze, int64_t now);

/* The stored form of a snooze (WP_KEY_SNOOZE): the JSON array
   `[start, minutes]`.  Parse: any other bytes are no snooze (set false).
   WP_ERR_NO_MEMORY. */
wp_err wp_timer_snooze_parse(const uint8_t *data, size_t len, wp_arena *arena, wp_snooze *out);
wp_err wp_timer_snooze_format(wp_buf *out, int64_t start, int64_t minutes);
/* Make *snooze loaded: read WP_KEY_SNOOZE once.  A storage that cannot
   be read gives no snooze.  Does nothing when it is loaded. */
wp_err wp_timer_snooze_load(wp_snooze *snooze, const wp_private *storage, wp_arena *arena);
/* "Still working": *snooze = (start, minutes), and stored.  A put that
   fails keeps the snooze in memory (docs/PLAN.md D-M5-5).  On
   WP_ERR_NO_MEMORY nothing changed. */
wp_err wp_timer_snooze_store(wp_snooze *snooze, const wp_private *storage, int64_t start,
                             int64_t minutes);

/* 2.3, 2.4: the values of a segment and of a run in the form of 1.12
   step 4, appended.  `task` is any string (valid UTF-8, `task_len`
   bytes); `by` the install id (16 characters); `typed`: with the fifth
   member `"typed": true` (6.6). */
wp_err wp_timer_seg_json(wp_buf *out, const uint8_t *task, size_t task_len, const char *by,
                         int64_t start, int64_t end, bool typed);
wp_err wp_timer_run_json(wp_buf *out, const uint8_t *task, size_t task_len, int64_t start);

/* 6.3 rule 3: among the `run` entries of other installs whose effective
   value is not null and whose stamp is greater than the stamp of this
   install's own `run` entry, the greatest in the order of 1.5; *found
   false when there is none (also when this install has no `run` entry).
   *start is that run's `start`.  Reads store->cache; allocates in
   `arena`.  WP_ERR_CACHE: reading failed (the caller applies 1.9);
   WP_ERR_NO_MEMORY. */
wp_err wp_timer_newer_run(wp_store *store, wp_arena *arena, bool *found, int64_t *start);

#endif /* WP_TIMER_H */
