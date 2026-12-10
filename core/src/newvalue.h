#ifndef WP_NEWVALUE_H
#define WP_NEWVALUE_H

/* core/src/newvalue.h: what the actions of section 3 write.  Pure. */
#include "record.h"

/* 3.3, 3.9: below 0 gives 0, above 1440 gives 1440. */
int wp_newvalue_minutes(int64_t minutes);

/* 3.6, onto part `part` (0..3) of `day`, at `now`.  *same true: the task
   is already on `day` in `part` and the action does nothing (*out not
   written).  Otherwise *same false and *out = {on_day, day, part, start,
   at = now}, where start is the current start when it is not -1 and
   partOf(start) == part, else -1. */
void wp_newvalue_put_on_day(const wp_place *place, wp_date day, int part, int64_t now, bool *same,
                            wp_place *out);

/* 3.7, for a place with on_day true: `start` 0..1439 sets start and part =
   partOf(start); `start` -1 clears start and keeps part.  day and at
   unchanged. */
wp_place wp_newvalue_start(const wp_place *place, int start);

/* Append the JSON of a place in the form of 1.12 step 4: null, or
   {"day":"YYYY-MM-DD","part":p,"start":s,"at":t} with s an integer or
   null. */
wp_err wp_newvalue_place_json(wp_buf *out, const wp_place *place);
/* Append [b0,b1,b2,b3,b4,b5,b6]. */
wp_err wp_newvalue_budget_json(wp_buf *out, const int budget[7]);

/* 3.8, create: 1 + the largest of pos[0..n), at most 2^53 - 1; 1 when n
   is 0.  pos may be NULL when n is 0. */
int64_t wp_newvalue_step_pos(const int64_t *pos, size_t n);
/* 3.8, move: n steps in the order of 4.3 (indices 0..n-1); step `from`
   (< n) goes before step `before` (< n), or to the end when `before` ==
   n.  Writes the new order to order[0..n) (a permutation of 0..n-1) and
   returns true, or returns false when the new order is the old one (also
   when before == from, or before == from + 1); then order[] is
   unspecified. */
bool wp_newvalue_step_order(size_t n, size_t from, size_t before, size_t *order);

/* 3.6, a drop at a position: the n cards a target shows (indices 0..n-1,
   in the order of 4.1 or 4.2); hand[i] true when card i is in the task's
   hand list (hand[self] is not looked at); `self` the index of the task's
   own card, or n when the target does not show it; `before` the index of
   the card it was dropped before, or n for the end.  Writes the new hand
   list to order[0..*count): card indices, with n standing for the task,
   and returns true; returns false when the task's card is shown and the
   new list is the old one (then order[] is unspecified).  order has room
   for n + 1. */
bool wp_newvalue_hand_order(size_t n, const bool *hand, size_t self, size_t before, size_t *order,
                            size_t *count);

#endif /* WP_NEWVALUE_H */
