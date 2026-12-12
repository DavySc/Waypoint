#ifndef WP_SCREEN_H
#define WP_SCREEN_H

/* core/src/screen.h: the wp_screen of waypoint.h built from the state.
   Later milestones add their parts here (M4: day line, panel, undo lines;
   M5: timer controls, timer display, the question, next_change of 6.5;
   M6: notes). */
#include "fields.h"
#include "undo.h"
#include "folds.h"
#include "suggest.h"
#include "addsheet.h"

/* What a screen is built from; every pointer is the caller's and is only
   read during the call (store: its cache is read). */
typedef struct wp_screen_in {
    wp_store *store;
    const wp_ui *ui;
    const wp_folds *folds; /* the unfolded cards (10.7) */
    const wp_fields *fields;
    const wp_items *items; /* loaded by the caller (wp_items_get) */
    int64_t now;           /* wp_hlc_now of the clock reading of this screen */
    bool clock_in_range;   /* that reading was 0 <= t < 2^53 (0.1) */
    const wp_undo_slots *undo;
    wp_date today;
    int64_t today_start;             /* the start of today (0.1), for the To-do list (4.1) */
    const wp_suggest_state *suggest; /* 4.5: the page and the added tasks */
    const wp_addsheet *add;          /* 3.12: the draft, read while ui->add_open */
} wp_screen_in;

/* Fill *out with what is shown.  Every text and array is allocated in
   `arena` (the caller's, reset by the caller before; wp_screen_now uses
   core->shown): the screen points into no other memory, so it stays valid
   when the snapshot is reloaded or store->arena reset.  WP_ERR_CACHE:
   reading N (1.9) or (L, C) (1.11) failed; WP_ERR_NO_MEMORY.  On error
   *out is unspecified. */
wp_err wp_screen_build(const wp_screen_in *in, wp_arena *arena, wp_screen *out);

#endif /* WP_SCREEN_H */
