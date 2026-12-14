#ifndef WP_UNDO_H
#define WP_UNDO_H

/* core/src/undo.h: the undo slots (7.1, 7.2, 7.4).  Memory only: never on
   disk, never in a log.  Owned by wp_core (core->undo). */
#include "waypoint.h" /* wp_id, wp_stamp, wp_undo_field */
#include "buf.h"
#include "cache.h"
#include "day.h"

typedef struct wp_undo_slot {
    wp_id task;
    wp_undo_field field;
    wp_stamp stamp;    /* the stamp of the edit that filled it */
    wp_buf value;      /* `before` JSON, then `after` JSON, owned */
    size_t before_len; /* value.data[0 .. before_len) is `before` */
} wp_undo_slot;

typedef struct wp_undo_slots {
    wp_buf slots; /* an array of wp_undo_slot, sorted by (task text, field) */
    size_t count;
    wp_date day; /* the local date the slots belong to (7.4) */
} wp_undo_slots;

void wp_undo_init(wp_undo_slots *undo, wp_date today); /* no slots, allocates nothing */
void wp_undo_free(wp_undo_slots *undo);                /* frees every slot's value */
/* An independent copy (wp_test_clone).  WP_ERR_NO_MEMORY: *to is empty
   (initialised) and owns nothing. */
wp_err wp_undo_copy(const wp_undo_slots *from, wp_undo_slots *to);

/* 7.4, 9.1: when `today` is not undo->day, empty every slot; then
   undo->day = today.  Cannot fail. */
void wp_undo_expire(wp_undo_slots *undo, wp_date today);

/* 7.4: an undo slot is emptied once the clock (0.1, as wp_hlc_now reads
   it) is at least WP_UNDO_MS past the `l` of the slot's stamp. */
#define WP_UNDO_MS 10000

/* 7.4: empty every slot whose stamp's `l` + WP_UNDO_MS <= `now`.  Cannot
   fail. */
void wp_undo_expire_old(wp_undo_slots *undo, int64_t now);

/* The clock time at which the next slot is emptied by
   wp_undo_expire_old: the least `l` + WP_UNDO_MS; INT64_MAX when there is
   no slot. */
int64_t wp_undo_next_expiry(const wp_undo_slots *undo);

/* "place", "len", "deleted", "seg": the field's name in the log. */
const char *wp_undo_field_name(wp_undo_field field);

/* 7.1 for one write that step 1 of 1.12 kept in an edit that was written
   (outcome WRITTEN): `before` is the field's effective value just before
   the edit, `after` the value written, both JSON text.  For PLACE the slot
   is emptied instead when `creating` (a write of 3.2) or when both are
   null or both are places on the same `day`.  Otherwise the slot is set
   (replacing any earlier one).  `scratch` holds the parse of the two
   places.  WP_ERR_NO_MEMORY: the slot is emptied (emptying cannot fail)
   and the error returned (docs/PLAN.md D-M4-5). */
wp_err wp_undo_note(wp_undo_slots *undo, const wp_id *task, wp_undo_field field,
                    const uint8_t *before, size_t before_len, const uint8_t *after,
                    size_t after_len, const wp_stamp *stamp, bool creating, wp_arena *scratch);

/* The slot of (task, field), or NULL when it is empty.  Valid until the
   next call that changes `undo`.  Binary search. */
const wp_undo_slot *wp_undo_find(const wp_undo_slots *undo, const wp_id *task, wp_undo_field field);

/* 7.3: empty the slot; nothing when it is empty. */
void wp_undo_remove(wp_undo_slots *undo, const wp_id *task, wp_undo_field field);

/* 7.2: the slot is not empty, the stamp of the cache entry of (task,
   field) equals the slot's stamp (l, c and d), and the raw cache value
   equals (0.6) the slot's `after`.  `arena` holds the entry and the two
   parses.  WP_ERR_CACHE, WP_ERR_NO_MEMORY: *offered untouched. */
wp_err wp_undo_offered(const wp_undo_slots *undo, wp_cache *cache, const wp_id *task,
                       wp_undo_field field, wp_arena *arena, bool *offered);

#endif /* WP_UNDO_H */
