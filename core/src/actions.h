#ifndef WP_ACTIONS_H
#define WP_ACTIONS_H

/* core/src/actions.h: the rules of 3.2-3.9.  Each makes at most one edit
   (1.12), whatever is on the screen. */
#include "edits.h"
#include "items.h"
#include "undo.h"
#include "addsheet.h"

/* What an action works with.  Owned by the caller (core.h); the action
   reads and writes through the pointers during the call only. */
typedef struct wp_act {
    wp_store *store;
    wp_items *items;     /* the actions call wp_items_get themselves */
    wp_arena *arena;     /* this action's writes and values: NOT store->arena,
                         which wp_edits_make resets.  The caller resets it
                         before each user action. */
    int64_t now;         /* the action's "now" (0.1): wp_hlc_now of one reading */
    wp_undo_slots *undo; /* the slots the helper fills (7.1) */
    wp_date today;       /* core->today, for 5.3 "today or later" */
    int64_t today_start; /* core->today_start, for the To-do list (4.1) */
} wp_act;

/* How an action ended.  edited false: it made no edit (the rule says it
   does nothing, or a cleaned title is empty, or 1.9 ran on a cache read
   error); `outcome` is then WP_EDITS_DROPPED and means nothing.  edited
   true: `outcome` is its edit's. */
typedef struct wp_act_result {
    bool edited;
    wp_edits_outcome outcome;
} wp_act_result;

/* Every function: WP_ERR_OK with *result set, or WP_ERR_NO_MEMORY.
   WP_ERR_NO_MEMORY before the edit: nothing was done (an id may have been
   drawn).  When memory runs out after the edit was made (in
   wp_store_after_action), *result IS set and WP_ERR_NO_MEMORY returned:
   the edit stands (waypoint.h, WP_NO_MEMORY).  Texts are a field's
   content: valid UTF-8 with 0.3 applied, `len` bytes, owned by the caller
   and only read. */

/* 3.2.  `part` -1: created in the input of the To-do group with priority
   `prio` (0..3), no place; else on `day` in `part` (0..3), `prio` 0.  When
   the key of the title has a U (8.2, 8.3, read before the edit), `len` = U
   in the same edit, a write that fills and empties no undo slot (7.1). */
wp_err wp_actions_create_task(const wp_act *a, const uint8_t *text, size_t len, wp_date day,
                              int part, int prio, wp_act_result *result);
/* 3.3. */
wp_err wp_actions_set_title(const wp_act *a, const wp_id *task, const uint8_t *text, size_t len,
                            wp_act_result *result);
wp_err wp_actions_set_icon(const wp_act *a, const wp_id *task, int icon, wp_act_result *result);
wp_err wp_actions_set_priority(const wp_act *a, const wp_id *task, int prio, wp_act_result *result);
wp_err wp_actions_set_length(const wp_act *a, const wp_id *task, int64_t minutes,
                             wp_act_result *result);
/* 8.5: "Use N" writes `len` = N; "Keep" writes `kept` = N (5..1440). */
wp_err wp_actions_use_usual(const wp_act *a, const wp_id *task, int minutes, wp_act_result *result);
wp_err wp_actions_keep_length(const wp_act *a, const wp_id *task, int minutes,
                              wp_act_result *result);
/* 3.4, 3.5.  Tick and delete carry the timer rule: when this install's
   timer is on the task, the same edit ends it (6.2, x = now): after the
   task's write, the segment when it has a length, then `run = null`. */
wp_err wp_actions_tick(const wp_act *a, const wp_id *task, wp_act_result *result);
wp_err wp_actions_untick(const wp_act *a, const wp_id *task, wp_act_result *result);
wp_err wp_actions_delete_task(const wp_act *a, const wp_id *task, wp_act_result *result);
/* 6.1: start this install's timer on `task`: only when it is visible and
   not done and the timer is not on it already.  A timer on another task
   is ended in the same edit (the segment of 6.2, no `run = null`); the
   new run starts at max(now, E). */
wp_err wp_actions_start_timer(const wp_act *a, const wp_id *task, wp_act_result *result);
/* 6.2, "the user stops it" and "Stop now" (x = now).  No timer: nothing. */
wp_err wp_actions_stop_timer(const wp_act *a, wp_act_result *result);
/* 6.5 "Save" with the value `minutes`: only when 0 <= minutes <= the
   elapsed minutes at a->now; then x = run.start + minutes * 60000.  The
   caller has tested that the question is shown. */
wp_err wp_actions_save_minutes(const wp_act *a, int64_t minutes, wp_act_result *result);
/* 6.6 "Save" with the value `minutes` of "How long did it take?": only when 1 <= minutes <=
   1440 and the task is untimed today (notes.h, a->today_start); then one edit writes a new
   segment (its id drawn first) {task, by: install id, start: max(0, done - minutes * 60000),
   end: done, typed: true}, `done` the task's effective `done`, which fills the slot of its
   `seg` (7.1, before null); when that start equals done, nothing. */
wp_err wp_actions_save_typed(const wp_act *a, const wp_id *task, int64_t minutes,
                             wp_act_result *result);
/* 6.3, the last step of a read pass whose "now" is a->now: the three
   tests in order; the timer ends at the first that holds, in an edit
   that fills no undo slot.  Reloads the snapshot.  Unlike the user
   actions, WP_ERR_CACHE is returned when reading the cache failed (the
   caller applies 1.9 as the pass it is in asks). */
wp_err wp_actions_after_read_pass(const wp_act *a, wp_act_result *result);
/* 3.6.  A target: the To-do list (on_day false) or part `part` of `day`. */
typedef struct wp_actions_target {
    bool on_day;
    wp_date day;
    int part; /* 0..3 */
} wp_actions_target;
/* 3.6: put `task` on `to`.  positioned false: with no position (the
   task view's controls): `place` and then `pos = 0` unless the task is
   already there.  positioned true: a drop before the card of `before`
   (a task the target shows; otherwise nothing is done, 0.1) or at the
   end when `before` is NULL: when the new place has no start, `place`
   (unless already there) and `pos` 1, 2, ... for the new hand list; with
   a start as with no position. */
wp_err wp_actions_put(const wp_act *a, const wp_id *task, const wp_actions_target *to,
                      bool positioned, const wp_id *before, wp_act_result *result);
wp_err wp_actions_put_on_todo(const wp_act *a, const wp_id *task, wp_act_result *result);
wp_err wp_actions_put_on_day(const wp_act *a, const wp_id *task, wp_date day, int part,
                             wp_act_result *result);
/* 3.7.  `start` 0..1439, or -1 to clear. */
wp_err wp_actions_set_start(const wp_act *a, const wp_id *task, int start, wp_act_result *result);
/* 3.8.  `before` NULL: at the end. */
wp_err wp_actions_create_step(const wp_act *a, const wp_id *task, const uint8_t *text, size_t len,
                              wp_act_result *result);
wp_err wp_actions_rename_step(const wp_act *a, const wp_id *step, const uint8_t *text, size_t len,
                              wp_act_result *result);
/* 3.8 (D-I-1): `icon` an index of wp_values_icon_name. */
wp_err wp_actions_set_step_icon(const wp_act *a, const wp_id *step, int icon,
                                wp_act_result *result);
wp_err wp_actions_tick_step(const wp_act *a, const wp_id *step, wp_act_result *result);
wp_err wp_actions_untick_step(const wp_act *a, const wp_id *step, wp_act_result *result);
/* 3.8 on `task` (2.7): on an occurrence its tick of the step, else the
   step's `done`. */
wp_err wp_actions_tick_step_of(const wp_act *a, const wp_id *task, const wp_id *step, bool done,
                               wp_act_result *result);
/* 3.13: WP_REPEAT_NEVER stops the repeat of an occurrence's series after it. */
wp_err wp_actions_set_repeat(const wp_act *a, const wp_id *task, wp_repeat every,
                             wp_act_result *result);
wp_err wp_actions_delete_step(const wp_act *a, const wp_id *step, wp_act_result *result);
wp_err wp_actions_move_step(const wp_act *a, const wp_id *step, const wp_id *before,
                            wp_act_result *result);
/* 3.9.  `weekday` 0 Monday .. 6. */
wp_err wp_actions_change_budget(const wp_act *a, int weekday, int64_t minutes,
                                wp_act_result *result);

/* 3.11: add a suggested task: created, title, icon and len (1.12 step 1 drops the defaults), no
   place; fills and empties no undo slot.  `title` is a cleaned title (3.1), `icon` a name of
   10.6, `len` 0..1440 the suggestion's, written when the key of `title` has no U (8.2, 8.3,
   over a->items, which the caller has read); else U is.  *id is the new task's id. */
wp_err wp_actions_add_suggestion(const wp_act *a, const uint8_t *title, size_t title_len,
                                 const char *icon, int len, wp_id *id, wp_act_result *result);
/* 3.12 "Save": one edit that makes a task from the draft `d` with the cleaned, not empty
   title `title` and length `len` (0..1440): created, title, icon, prio, len and, on a day,
   place (1.12 step 1 drops the defaults); then for each draft step task, title and pos 1, 2,
   ...  The ids are drawn in that order, the task's first.  Fills and empties no undo slot. */
wp_err wp_actions_add_save(const wp_act *a, const wp_addsheet *d, const uint8_t *title,
                           size_t title_len, int len, wp_act_result *result);
/* 3.11 "Take it back": one edit that deletes (3.5) each of tasks[0..n), in that order.  n 0:
   nothing. */
wp_err wp_actions_delete_tasks(const wp_act *a, const wp_id *tasks, size_t n,
                               wp_act_result *result);

/* 1.15: the device's name `text` (a field's content, 0.3 applied) cleaned (3.1); when not
   empty, one edit writes it to `name` of the item "d" + install id (1.12 step 1 drops an equal
   value); it fills and empties no undo slot.  Not a user action: the caller commits nothing. */
wp_err wp_actions_device_name(const wp_act *a, const uint8_t *text, size_t len,
                              wp_act_result *result);

/* 5.6: a tap on Move for `task` in the panel of `day`.  Acts only if the
   task is offered on `day` at this moment (offers.h with the snapshot,
   a->today and the own run); then place = {day + 1, its part, start null,
   at now}, then pos = 0. */
wp_err wp_actions_move_to_next_day(const wp_act *a, const wp_id *task, wp_date day,
                                   wp_act_result *result);
/* 7.3: Undo of (task, field): only when on offer (7.2); one edit writing
   the slot's `before`; the slot is emptied when the outcome is WRITTEN or
   DROPPED, and kept otherwise (section 3, first paragraph).  Fills no
   slot. */
wp_err wp_actions_undo(const wp_act *a, const wp_id *task, wp_undo_field field,
                       wp_act_result *result);

#endif /* WP_ACTIONS_H */
