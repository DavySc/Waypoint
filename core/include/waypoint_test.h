/*
 * Entry points for the harness only (HARNESS.md layers 2 to 6).  Compiled
 * into every build until the shells exist; leaving them out of app builds
 * is an M8 work item (docs/PLAN.md D-M2-8).  Not frozen: each milestone
 * adds what its checks need.  Ownership is as in waypoint.h: text and
 * value bytes returned stay valid until the next call on the same core;
 * after an exit status every entry point returns that status.
 */
#ifndef WAYPOINT_TEST_H
#define WAYPOINT_TEST_H

#include "waypoint.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Test one line (1.3) and apply it if valid (1.5).  `line` includes its
   final newline.  `*valid` says which. */
wp_status wp_test_apply_line(wp_core *core, const uint8_t *line, size_t len, bool *valid);

/* The cache entry of a field (1.5): its stamp and the bytes of its value.
   `*found` is false when the cache has none. */
wp_status wp_test_entry(wp_core *core, const char *item, const char *field, bool *found, int64_t *l,
                        int64_t *c, char d[17], const uint8_t **value, size_t *value_len);

/* The stamp a new edit would get now (1.12 step 3).  `*refused` is true
   when step 3 stops. */
wp_status wp_test_next_stamp(wp_core *core, bool *refused, int64_t *l, int64_t *c);

/* Faults of the cache (1.9), as FakePrivateStorage has them: after
   `good` more cache transactions have succeeded, the next `failing` ones
   fail and change nothing.  (0, 0) ends it.

   So that the counts mean the same on the core as on the reference
   (reference/storage.py), each of these is one transaction, and nothing
   else is:
     - making the new, empty cache after the old one was deleted (1.9);
     - in a read pass into an empty cache whose damaged-line count N is
       not 0, setting N to 0, before any log is read;
     - for a log whose resume test fails (1.7), setting its pos and head
       to 0;
     - for each line a read pass reads, valid or damaged: applying it
       (or counting it in N) together with the log's new pos and head;
     - step 6 of each edit (1.12): the line and the own log's pos and
       head;
     - step 3 of a folder change (3.10): forgetting every pos and head. */
void wp_test_fail_cache(wp_core *core, size_t good, size_t failing);
/* With `core` NULL, wp_test_fail_cache sets the faults for the next
   wp_open in the process, which takes them into the core it makes. */

/* What is left of the faults: `good` transactions still to succeed, then
   `failing` still to fail.  With `core` NULL: what the last wp_open that
   made no core left unused, or what is pending for the next wp_open. */
void wp_test_cache_faults_left(const wp_core *core, size_t *good, size_t *failing);

/* ---- What layers 2 and 4 ask (HARNESS.md) ---------------------------------
   The replay adapters (harness/replay) and the simulator's Install
   (harness/sim/adapter.py) ask an implementation for more than the
   screen shows.  These are those calls; harness/tests/test_compare_core.py
   holds the list of which call each method uses.  Strings are UTF-8 and
   stay valid until the next call on the core.

   A read that finds the cache unreadable (1.9) makes the cache again from
   the logs and returns WP_OK without an answer, as wp_test_entry does:
   *found is false, *refused is false, *l and *c are 0 and *json, the damaged
   text and the clock warning are NULL.  wp_test_each_entry may have called
   `each` for entries before the error.  This holds for wp_test_entry,
   wp_test_next_stamp, wp_test_newest_lc, wp_test_value, wp_test_each_entry,
   wp_test_store_shown and wp_test_apply_line. */

/* An independent copy of the core: its cache is copied to the
   `cache_path` of `host` and it uses `host` from then on (the replays
   branch at every model state).  The copy's own log is its own: the
   folder in `host` must hold a copy of the original's files. */
wp_status wp_test_clone(const wp_core *core, const wp_host *host, wp_core **copy);

/* Every entry of the cache (1.5), in no particular order. */
wp_status wp_test_each_entry(wp_core *core,
                             void (*each)(void *arg, const char *item, const char *field, int64_t l,
                                          int64_t c, const char d[17], const uint8_t *value,
                                          size_t value_len),
                             void *arg);

/* (L, C) of 1.11: the newest `l` and `c` in the cache. */
wp_status wp_test_newest_lc(wp_core *core, int64_t *l, int64_t *c);

/* The effective value of a field (1.6) as JSON text: the default when
   the cache has no entry or its value is not allowed. */
wp_status wp_test_value(wp_core *core, const char *item, const char *field, const char **json);

/* The last step of a read pass alone (6.3), at `now`: the timer driver
   applies lines one at a time with wp_test_apply_line and then this. */
wp_status wp_test_after_read_pass(wp_core *core, int64_t now);

/* This install's run (2.4): `*running` false when it is null. */
wp_status wp_test_own_run(wp_core *core, bool *running, wp_id *task, int64_t *start);

/* The minutes of 6.4 for a task. */
wp_status wp_test_measured_minutes(wp_core *core, wp_id task, int64_t *minutes);

/* "Does the day fit" (5.1, 5.2) for any day, not only the one shown:
   free minutes (negative when over), the text of the day line and
   whether it is amber. */
wp_status wp_test_day(wp_core *core, wp_day day, int64_t *free_minutes, const char **line,
                      bool *amber);

/* The tasks offered for a move from any day (5.3-5.5), in the order
   shown, with the blue mark. */
wp_status wp_test_offers(wp_core *core, wp_day day, void (*each)(void *arg, wp_id task, bool blue),
                         void *arg);

/* Undo on offer (7.2) for any task and field, also one not shown. */
wp_status wp_test_undo_offered(wp_core *core, wp_id task, wp_undo_field field, bool *offered);

/* A user action of sections 3, 5.6, 6, 7.3 and 8.5 carried out as if its
   control had been used, without the navigation and fields the screen
   needs for it (the simulator acts on tasks it does not show).  `name`
   and `args_json` (a JSON array) are those of the methods of
   harness/sim/adapter.py Install, e.g. "set_length", "[\"t...\", 30]".
   *result_json is the method's return value as JSON text: the new id for
   create_task and create_step when one was made, else "null".  A name
   whose milestone has not come yet returns WP_INVALID_ARGUMENT. */
wp_status wp_test_user_action(wp_core *core, const char *name, const char *args_json,
                              const char **result_json);

/* The cache read from outside, also when no process runs: opens the
   cache file at `cache_path` read-only.  `*exists` is false when there
   is none.  `*generation` is a number stored when the cache was made
   (1.9), different for every cache made.  `each_log` is called with the
   `pos` and `head` (1.7) of every log the cache records. */
wp_status wp_test_read_cache_file(const char *cache_path, bool *exists, uint64_t *generation,
                                  void (*each_log)(void *arg, const char *name, uint64_t pos,
                                                   uint32_t head),
                                  void *arg);

/* Make one edit (1.12) as a user action whose "now" is read now:
   `writes_json` is a JSON array of [item, field, value] arrays in the
   order of the line.  *outcome is the outcome as reference/storage.py
   App.edit names it: "written", "dropped", "refused", "disabled",
   "behind", "failed" or "rebuilt".  Runs what the edit left to run after
   it (1.9, 1.12 step 2), as every user action does. */
wp_status wp_test_edit(wp_core *core, const char *writes_json, const char **outcome);

/* What section 1 shows, before the screen exists: the banner of 1.10, the
   lines of 1.9, 1.14 and 3.10 (each NULL when not shown). */
wp_status wp_test_store_shown(wp_core *core, bool *unavailable, const char **damaged_lines,
                              const char **clock_warning, const char **folder_error);

/* "The app dies" (1.8, 1.12) cannot cross a C call: a callback cannot
   unwind the core.  The harness makes every callback fail and touch
   nothing from the point of death on, and drops the core without
   calling it again (harness/compare/core_adapter.py, `Trouble`). */

#ifdef __cplusplus
}
#endif

#endif
