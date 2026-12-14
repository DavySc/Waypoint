#ifndef WP_CORE_H
#define WP_CORE_H

/* core/src/core.h: the wp_core of waypoint.h. */
#include "store.h"
#include "items.h"
#include "views.h"
#include "fields.h"
#include "undo.h"
#include "folds.h"
#include "suggest.h"
#include "timer.h"
#include "addsheet.h"

struct wp_core {
    wp_arena *self; /* the arena this struct was allocated from */
    wp_store store;
    wp_items items;           /* the snapshot (items.c), with its own arenas */
    wp_ui ui;                 /* views.c */
    wp_folds folds;           /* folds.c: the unfolded cards (10.7); memory only */
    wp_fields fields;         /* fields.c; each dirty content owns its buffer */
    wp_arena *act;            /* one user action's writes (wp_act.arena); reset at
                        the start of each user action, the commit of 0.7
                        being one of its own */
    wp_arena *pass;           /* the last step of a read pass (6.3, wp_ui_last_step):
                        its own, since the action that caused the pass may
                        still hold `act` */
    wp_arena *shown;          /* the last screen's memory; reset only by wp_screen_now */
    wp_screen screen;         /* the last screen; points into `shown` */
    wp_undo_slots undo;       /* 7.1 slots (undo.c); memory only */
    wp_suggest_state suggest; /* 4.5: the page and the added tasks; memory only */
    wp_snooze snooze;         /* 6.5: read from app-private storage by wp_open */
    wp_addsheet add;          /* 3.12: the add sheet's draft while ui.add_open; memory only */
    wp_date today;            /* the local date read by the last wp_ui_refresh (0.1) */
    int64_t today_start;      /* the start of today read with it (0.1, wp_hlc_now) */
    int today_replaced;       /* 0.1: -1 by 1970-01-01, 1 by 9999-12-31, 0 not replaced */
    wp_buf exported;          /* the last wp_export_text (12.2) */
};

/* Cache faults for the next wp_open (waypoint_test.h, wp_test_fail_cache
   with a NULL core); after a wp_open that made no core, what it left. */
extern wp_cache_faults wp_open_faults;
/* wp_open_faults is for tests only (wp_test_fail_cache with a NULL core)
   and is not thread-safe: it is non-zero only when a test has set it. */

#endif /* WP_CORE_H */
