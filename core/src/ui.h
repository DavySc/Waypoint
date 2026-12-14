#ifndef WP_UI_H
#define WP_UI_H

/* core/src/ui.h: the frame of every user action (0.1, 0.7).  Every
   function: WP_ERR_OK or WP_ERR_NO_MEMORY (cache errors are handled
   inside by 1.9); after any of them look at store.exit. */
#include "core.h"
#include "actions.h"
#include "usually.h"

/* The start of every entry point: store.exit when the app has ended;
   wp_store_ensure_cache; reset store->arena; then wp_ui_refresh.  *go
   true to go on; otherwise return the status at once (WP_OK when the
   snapshot could not be read: D-M3-8, the call does nothing more). */
wp_status wp_ui_begin(wp_core *core, bool *go);
/* The status an entry point returns after `e`: store.exit if the app has
   ended, WP_NO_MEMORY for WP_ERR_NO_MEMORY, else WP_OK. */
wp_status wp_ui_status(const wp_core *core, wp_err e);
/* The snapshot, now: wp_items_get; on WP_ERR_CACHE 1.9 (store->due =
   WP_DUE_REBUILD, wp_store_after_action) and one more wp_items_get.
   *ok false when the caller must stop: the second load failed too (a
   rebuild is then due again, D-M3-8), or the app ended. */
wp_err wp_ui_items(wp_core *core, bool *ok);
/* A wp_act for a new user action: resets core->act, reads the clock once
   (wp_hlc_now). */
wp_act wp_ui_act(wp_core *core);
/* What happens by itself, M3's part (reference views.py refresh): see the
   requirements.  Later milestones add theirs here.  *ok false when the
   snapshot could not be read (wp_ui_items) or the app ended: nothing
   was refreshed (an open task view may name a task the empty snapshot
   lacks), and a caller must not go on to an action or a screen. */
wp_err wp_ui_refresh(wp_core *core, bool *ok);
/* 8.4 as the card of `task` shows it now (10.4: none on the running
   card), from the loaded snapshot and this install's run (read into
   store->arena).  NONE for a task the snapshot lacks.  WP_ERR_CACHE:
   1.9 is applied here; then look at store.exit. */
wp_err wp_ui_note(wp_core *core, const wp_id *task, wp_usually_note_kind *kind, int *usual);
/* This install's timer at one clock reading (`now`, wp_hlc_now), from the
   loaded snapshot, this install's run (read into store->arena) and the
   snooze (loaded at first need). */
typedef struct wp_ui_timer {
    bool running;        /* the run is not null (2.4) */
    const uint8_t *task; /* its task: any string, in store->arena */
    size_t task_len;
    int64_t start;
    int len;       /* the task's `len`; 0 when it is no task of the snapshot */
    int64_t now;   /* the clock reading */
    bool question; /* 6.5, 1.10: "Did you forget this timer?" is shown: the
                      elapsed minutes have reached the snooze or T, and the
                      app is not in "Folder unavailable" mode */
} wp_ui_timer;
/* On a cache read error 1.9 is applied here and *timer says no timer;
   then look at store.exit. */
wp_err wp_ui_timer_now(wp_core *core, wp_ui_timer *timer);
/* 10.3: *task is the index in core->items of the running card's task, or
   SIZE_MAX when there is none.  Reads this install's run only (no clock);
   on a cache read error 1.9 is applied here and *task is SIZE_MAX. */
wp_err wp_ui_running_card(wp_core *core, size_t *task);
/* wp_ui_timer_now's `question` alone. */
wp_err wp_ui_question(wp_core *core, bool *shown);
/* 6.5 "Still working": while the question is shown, the snooze becomes
   (run.start, elapsed minutes + T), in memory and in app-private storage.
   Otherwise nothing. */
wp_err wp_ui_still_working(wp_core *core);
/* 6.5 "Stop now": while the question is shown, the timer ends (6.2,
   x = now) as a user action.  Otherwise nothing (*result says no edit). */
wp_err wp_ui_stop_now(wp_core *core, wp_act_result *result);
/* 6.6: *typed is true when a task view is open and its task is untimed
   today (notes.h, core->today_start, this install's run).  On a cache read
   error 1.9 is applied here and *typed is false. */
wp_err wp_ui_typed(wp_core *core, bool *typed);
/* wp_fields_shown for the (plain) field with the question of 6.5 and
   whether the task view's task is untimed today (6.6) as they are now
   (asked only for those two fields). */
wp_err wp_ui_field_shown(wp_core *core, wp_field field, bool *shown);
/* 6.3: the last step of a read pass, as wp_store.last_step (ctx is the
   wp_core).  wp_open sets it. */
void wp_ui_last_step(void *ctx, int64_t now);
/* 0.7: commit the (plain) field: its action once, with its content, as a
   user action of its own.  Not dirty: nothing.  *stopped true when 1.12
   stopped at step 2 or 3 (the field stays dirty); else the field is
   clean afterwards. */
wp_err wp_ui_commit(wp_core *core, wp_field field, bool *stopped);
/* The start of a user action, after wp_ui_begin and the argument checks:
   store->folder_error = false (3.10: "until the user's next action");
   commit the dirty field that edits an existing value unless it is
   `field` (NULL: none), then refresh.  *go_on false when the action must
   not be carried out: that commit stopped at step 2 or 3, or the app
   ended. */
wp_err wp_ui_action(wp_core *core, const wp_field *field, bool *go_on);
/* 3.12 "Save" of the open add sheet (also Enter in its title input): the
   title input's content cleaned (3.1); empty: nothing.  Otherwise the edit
   of wp_actions_add_save; when its outcome is WRITTEN the sheet closes and
   its inputs are discarded.  *stopped true when 1.12 stopped at step 2 or
   3. */
wp_err wp_ui_add_save(wp_core *core, bool *stopped);
/* 3.12: the add sheet closed (ui.add_open false): its inputs are
   discarded (0.7).  Called by wp_ui_refresh; idempotent. */
void wp_ui_add_sync(wp_core *core);
/* Checks of a wp_field (waypoint.h WP_INVALID_ARGUMENT): true when valid. */
bool wp_ui_field_valid(const wp_field *field);

/* api_fields.c implements, from waypoint.h exactly as declared there:
   wp_field_changed, wp_field_enter.
   api_store.c: wp_open and wp_close make and free the new state;
   wp_change_folder_tapped and wp_change_folder go through the frame.
   test_entries.c: wp_test_clone copies the new state. */

#endif /* WP_UI_H */
