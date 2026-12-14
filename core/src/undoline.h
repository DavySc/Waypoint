#ifndef WP_UNDOLINE_H
#define WP_UNDOLINE_H

/* core/src/undoline.h: the undo lines of 7.5. */
#include "items.h"
#include "undo.h"

typedef struct wp_undoline {
    bool shown;
    wp_id task;
    wp_undo_field field;
    wp_stamp stamp;   /* the slot's stamp, which a tap on Undo names */
    const char *text; /* the whole line, NUL-terminated, in `arena`; NULL when not shown */
} wp_undoline;

/* 7.5 `len`: the line on the card of items->tasks[t] (visible). */
wp_err wp_undoline_length(const wp_undo_slots *undo, wp_cache *cache, const wp_items *items,
                          size_t t, wp_arena *arena, wp_undoline *out);
/* 7.5 `place`: the line at the top of `day` (on_day true) or of the To-do
   list (on_day false). */
wp_err wp_undoline_moved(const wp_undo_slots *undo, wp_cache *cache, const wp_items *items,
                         bool on_day, wp_date day, wp_arena *arena, wp_undoline *out);
/* 7.5 `deleted`: the line at the bottom of the screen. */
wp_err wp_undoline_deleted(const wp_undo_slots *undo, wp_cache *cache, const wp_items *items,
                           wp_arena *arena, wp_undoline *out);
/* 7.5 `seg`: "Saved N · Undo" on the card of items->tasks[t] (visible) for the typed
   segment (6.6) of that task on offer with the greatest slot stamp; `task` of the line is
   the segment's id. */
wp_err wp_undoline_typed(const wp_undo_slots *undo, wp_cache *cache, const wp_items *items,
                         size_t t, wp_arena *arena, wp_undoline *out);
/* *t = the index in items->tasks of the task of the typed segment `segment` whose slot
   (WP_UNDO_SEGMENT) is filled, or SIZE_MAX (no slot, or the snapshot has no such task).
   WP_ERR_NO_MEMORY. */
wp_err wp_undoline_typed_task(const wp_undo_slots *undo, const wp_id *segment,
                              const wp_items *items, wp_arena *arena, size_t *t);
/* Every function: WP_ERR_CACHE or WP_ERR_NO_MEMORY leave *out untouched. */

#endif /* WP_UNDOLINE_H */
