#ifndef WP_REPEAT_H
#define WP_REPEAT_H

/* core/src/repeat.h: the rule days and the occurrence ids of a series
   (SPEC 2.7; docs/PLAN.md "Repeating tasks", D-R-2, D-R-3). */
#include <stdbool.h>

#include "day.h"
#include "waypoint.h" /* wp_id, wp_repeat */

/* `repeat` of a task (2.1), decoded: every WP_REPEAT_NEVER for null. */
typedef struct wp_repeat_rule {
    wp_repeat every;
    bool has_until;
    wp_date until; /* when has_until */
} wp_repeat_rule;

/* occ(S, R) of 2.7: "t" + the 16 lowercase hex digits of the 64-bit FNV-1a
   hash of the 17 bytes of `series` followed by the 10 bytes of `day`. */
void wp_repeat_occ_id(const wp_id *series, wp_date day, wp_id *out);

/* 2.7: `day` is a rule day of a series with `rule` (every not NEVER) and
   first day `first`. */
bool wp_repeat_rule_day(const wp_repeat_rule *rule, wp_date first, wp_date day);

/* The value of `every` (2.1) for a rule, "day" ... "month"; NULL for NEVER. */
const char *wp_repeat_every_name(wp_repeat every);
/* The rule of an `every` name of `len` bytes; WP_REPEAT_NEVER when it is none. */
wp_repeat wp_repeat_every_of(const uint8_t *name, size_t len);

#endif /* WP_REPEAT_H */
