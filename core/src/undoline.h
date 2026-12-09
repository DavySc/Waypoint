#ifndef WP_UNDOLINE_H
#define WP_UNDOLINE_H

/* core/src/undoline.h: the three undo lines of 7.5. */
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
/* Every function: WP_ERR_CACHE or WP_ERR_NO_MEMORY leave *out untouched. */

#endif /* WP_UNDOLINE_H */
