/*
 * Entry points for the harness only (HARNESS.md layers 2 to 4).  DRAFT.
 * Not compiled into the apps.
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
wp_status wp_test_entry(wp_core *core, const char *item, const char *field,
                        bool *found, int64_t *l, int64_t *c, char d[17],
                        const uint8_t **value, size_t *value_len);

/* The stamp a new edit would get now (1.12 step 3).  `*refused` is true
   when step 3 stops. */
wp_status wp_test_next_stamp(wp_core *core, bool *refused, int64_t *l, int64_t *c);

/* Faults of the cache (1.9), as FakePrivateStorage has them: after
   `good` more cache transactions have succeeded, the next `failing` ones
   fail and change nothing.  (0, 0) ends it. */
void wp_test_fail_cache(wp_core *core, size_t good, size_t failing);

#ifdef __cplusplus
}
#endif

#endif
