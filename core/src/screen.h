#ifndef WP_SCREEN_H
#define WP_SCREEN_H

/* core/src/screen.h: the wp_screen of waypoint.h built from the state:
   the views of M3, the day line, panel and undo lines of M4, the timer
   controls and display, the question and its time in next_change of M5,
   the notes of M6. */
#include "fields.h"
#include "undo.h"
#include "folds.h"
#include "suggest.h"
#include "timer.h"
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
    bool today_replaced;             /* today was replaced by 1970-01-01 or 9999-12-31 (0.1) */
    int time_of_day;                 /* 10.10: the current time of day, 0..1439 */
    const wp_suggest_state *suggest; /* 4.5: the page and the added tasks */
    const wp_snooze *snooze;         /* 6.5; loaded by the caller */
    const wp_addsheet *add;          /* 3.12: the draft, read while ui->add_open */
} wp_screen_in;

/* Fill *out with what is shown.  Every text and array is allocated in
   `arena` (the caller's, reset by the caller before; wp_screen_now uses
   core->shown): the screen points into no other memory, so it stays valid
   when the snapshot is reloaded or store->arena reset.  WP_ERR_CACHE:
   reading N (1.9), (L, C) (1.11) or the devices (1.15) failed; WP_ERR_NO_MEMORY.  On error
   *out is unspecified. */
wp_err wp_screen_build(const wp_screen_in *in, wp_arena *arena, wp_screen *out);

#endif /* WP_SCREEN_H */
