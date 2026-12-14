#include <string.h>

#include "api_values.h"
#include "hlc.h"
#include "id.h"
#include "input.h"
#include "key.h"
#include "offers.h"
#include "ownrun.h"
#include "repeat.h"
#include "screen.h"
#include "timer.h"
#include "ui.h"
#include "undoline.h"
#include "values.h"
#include "views.h"

typedef bool (*ui_shown_fn)(const wp_core *core, const wp_id *id);
typedef wp_err (*ui_rule_fn)(const wp_act *a, const wp_id *id, wp_act_result *result);

/* The start of every control: exit; `valid` (the argument checks); wp_ui_begin; wp_ui_action.
   *go false: return the status at once. */
static wp_status ui_start(wp_core *core, bool valid, bool *go)
{
    *go = false;
    if (core->store.exit != WP_OK)
        return core->store.exit;
    if (!valid)
        return WP_INVALID_ARGUMENT;
    wp_status status = wp_ui_begin(core, go);
    if (!*go)
        return status;
    wp_err e = wp_ui_action(core, NULL, go);
    if (e != WP_ERR_OK || !*go) {
        *go = false;
        return wp_ui_status(core, e);
    }
    return WP_OK;
}

/* The end of every control: the refresh, then the status of the rule's `e`. */
static wp_status ui_leave(wp_core *core, wp_err e)
{
    bool ok; /* nothing follows the refresh */
    wp_err r = wp_ui_refresh(core, &ok);
    return wp_ui_status(core, e != WP_ERR_OK ? e : r);
}

/* A control that did a change of 10.2: the fields of a task view it closed go (0.7). */
static wp_status ui_leave_views(wp_core *core, bool closed_task_view)
{
    if (closed_task_view)
        wp_fields_discard_task_view(&core->fields);
    return ui_leave(core, WP_ERR_OK);
}

static bool ui_same_id(const wp_id *a, const wp_id *b)
{
    return strcmp(a->text, b->text) == 0;
}

static bool ui_open_task_is(const wp_core *core, const wp_id *task)
{
    return core->ui.task_open && ui_same_id(&core->ui.task, task);
}

static const wp_task_rec *ui_task(const wp_core *core, const wp_id *task)
{
    size_t t = wp_items_task(&core->items, (const uint8_t *)task->text, strlen(task->text));
    return t == SIZE_MAX ? NULL : &core->items.tasks[t];
}

/* 4.1: the To-do list shows a task with no day unless it was ticked before the start of
   today. */
static bool ui_on_todo_list(const wp_core *core, const wp_task_rec *t)
{
    return !t->place.on_day && (!t->done || t->done_at >= core->today_start);
}

/* The task has a card in the view: the days shown and the To-do list, not
   the task view (the reference views.py view_tasks). */
static bool ui_rec_in_view(const wp_core *core, const wp_task_rec *t)
{
    if (t == NULL || !t->visible)
        return false;
    switch (core->ui.view) {
    case WP_VIEW_DAY: /* the days shown and the To-do list beside them (10.2) */
        return t->place.on_day ? wp_views_day_place(&core->ui, t->place.day) >= 0
                               : ui_on_todo_list(core, t);
    case WP_VIEW_TODO:
    case WP_VIEW_MONTH: /* the To-do list beside the month (10.9) */
        return ui_on_todo_list(core, t);
    default:
        return false;
    }
}

/* 10.9: the task has a chip on a day the Month view shows. */
static bool ui_chip_shown(const wp_core *core, const wp_id *task)
{
    const wp_task_rec *t = ui_task(core, task);
    if (core->ui.view != WP_VIEW_MONTH || t == NULL || !t->visible || !t->place.on_day)
        return false;
    wp_date grid[42];
    const size_t n = wp_views_month_grid(core->ui.month, grid);
    return wp_day_compare(t->place.day, grid[0]) >= 0 &&
           wp_day_compare(t->place.day, grid[n - 1]) <= 0;
}

/* The view shows the card of `task`. */
static bool ui_in_view(const wp_core *core, const wp_id *task)
{
    return ui_rec_in_view(core, ui_task(core, task));
}

/* 'Card shown' (the reference views.py card_shown). */
static bool ui_card_shown(const wp_core *core, const wp_id *task)
{
    return ui_open_task_is(core, task) || ui_in_view(core, task);
}

/* 10.9: a card shown, or a chip, which counts as one for opening a task
   view and for 3.6 with no position, and for nothing else. */
static bool ui_card_or_chip(const wp_core *core, const wp_id *task)
{
    return ui_card_shown(core, task) || ui_chip_shown(core, task);
}

/* 10.8: the glance shows the card of `task`: a visible task on today or the day after (the
   reference views.py glance_shown), or the running card (10.3) wherever its task is.  The run
   is read only when the first does not hold; 1.9 on a cache read error (then *on is false). */
static wp_err ui_on_glance(wp_core *core, const wp_id *task, bool *on)
{
    *on = false;
    const size_t x = wp_items_task(&core->items, (const uint8_t *)task->text, strlen(task->text));
    if (x == SIZE_MAX || !core->items.tasks[x].visible)
        return WP_ERR_OK;
    const wp_task_rec *t = &core->items.tasks[x];
    if (t->place.on_day && wp_views_on_glance(core->today, t->place.day)) {
        *on = true;
        return WP_ERR_OK;
    }
    size_t running = SIZE_MAX;
    wp_err e = wp_ui_running_card(core, &running);
    *on = running == x;
    return e;
}

/* The card of `task` with its controls of a card (tick, timer, its task view): shown (card_shown)
   or on the glance (10.8). */
static wp_err ui_card_or_glance(wp_core *core, const wp_id *task, bool *shown)
{
    *shown = ui_card_shown(core, task);
    return *shown ? WP_ERR_OK : ui_on_glance(core, task, shown);
}

/* The tick (`done` false) or un-tick control of a card shown or on the glance.  (ui_task is NULL
   for an open task view whose task the snapshot lacks.) */
static wp_err ui_tick_shown(wp_core *core, const wp_id *task, bool done, bool *shown)
{
    wp_err e = ui_card_or_glance(core, task, shown);
    const wp_task_rec *t = *shown ? ui_task(core, task) : NULL;
    *shown = t != NULL && t->done == done;
    return e;
}

static wp_err ui_card_undone(wp_core *core, const wp_id *task, bool *shown)
{
    return ui_tick_shown(core, task, false, shown);
}

static wp_err ui_card_done(wp_core *core, const wp_id *task, bool *shown)
{
    return ui_tick_shown(core, task, true, shown);
}

static bool ui_open_task_on_day(const wp_core *core, const wp_id *task)
{
    const wp_task_rec *t = ui_open_task_is(core, task) ? ui_task(core, task) : NULL;
    return t != NULL && t->place.on_day;
}

/* The step is a visible step of the open task view's task. */
static const wp_step_rec *ui_open_step(const wp_core *core, const wp_id *step)
{
    const wp_ui *ui = &core->ui;
    if (!ui->task_open)
        return NULL;
    size_t t = wp_items_task(&core->items, (const uint8_t *)ui->task.text, strlen(ui->task.text));
    size_t s = wp_items_step(&core->items, (const uint8_t *)step->text, strlen(step->text));
    if (t == SIZE_MAX || s == SIZE_MAX)
        return NULL;
    const wp_step_rec *rec = &core->items.steps[s];
    return rec->visible && rec->task_index == wp_items_step_owner(&core->items, t) ? rec : NULL;
}

static bool ui_step_shown(const wp_core *core, const wp_id *step)
{
    return ui_open_step(core, step) != NULL;
}

/* The step's tick control on the task at index `t` (10.7; the reference
   views.py step_shown, step_on_glance): *on is 1 shown and ticked, 0 shown
   and not ticked, -1 not shown.  Shown in the open task view, on its
   unfolded card in the view, or on its card of the glance (10.8: every
   visible step). */
static wp_err ui_step_on(wp_core *core, size_t t, const wp_id *step, int *on)
{
    *on = -1;
    const wp_items *items = &core->items;
    size_t s = wp_items_step(items, (const uint8_t *)step->text, strlen(step->text));
    if (t == SIZE_MAX || s == SIZE_MAX || !items->steps[s].visible ||
        items->steps[s].task_index != wp_items_step_owner(items, t))
        return WP_ERR_OK;
    const wp_task_rec *rec = &items->tasks[t];
    bool shown = ui_open_task_is(core, &rec->id) ||
                 (ui_rec_in_view(core, rec) && wp_folds_unfolded(&core->folds, &rec->id));
    wp_err e = WP_ERR_OK;
    if (!shown) {
        const wp_id task = rec->id;
        e = ui_on_glance(core, &task, &shown);
    }
    if (e == WP_ERR_OK && shown)
        *on = wp_items_step_ticked(&core->items, t, s) ? 1 : 0;
    return e;
}

/* The task whose tick control wp_tick_step(step) is: the open task view's
   when it shows the step, else the step's own task; SIZE_MAX for none. */
static size_t ui_step_task(const wp_core *core, const wp_id *step)
{
    const wp_items *items = &core->items;
    if (ui_open_step(core, step) != NULL)
        return wp_items_task(items, (const uint8_t *)core->ui.task.text,
                             strlen(core->ui.task.text));
    size_t s = wp_items_step(items, (const uint8_t *)step->text, strlen(step->text));
    return s == SIZE_MAX ? SIZE_MAX : items->steps[s].task_index;
}

/* 3.8, tick or un-tick: the control of `step` on the card or task view of
   `task` (NULL: wp_tick_step's task). */
static wp_status ui_tick_step(wp_core *core, const wp_id *task, const wp_id *step, bool valid,
                              bool done)
{
    bool go;
    wp_status status = ui_start(core, valid, &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    size_t t = task == NULL
                   ? ui_step_task(core, step)
                   : wp_items_task(&core->items, (const uint8_t *)task->text, strlen(task->text));
    int on = -1;
    if (!core->store.unavailable)
        e = ui_step_on(core, t, step, &on);
    if (e == WP_ERR_OK && on == (done ? 0 : 1)) {
        const wp_id of = core->items.tasks[t].id;
        const wp_act act = wp_ui_act(core);
        wp_act_result result;
        e = wp_actions_tick_step_of(&act, &of, step, done, &result);
    }
    return ui_leave(core, e);
}

/* A control of section 3 that names one id: `shown` is its control test, `rule` its rule. */
static wp_status ui_run(wp_core *core, const wp_id *id, bool valid, ui_shown_fn shown,
                        ui_rule_fn rule)
{
    bool go;
    wp_status status = ui_start(core, valid, &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    if (!core->store.unavailable && shown(core, id)) {
        const wp_act act = wp_ui_act(core);
        wp_act_result result;
        e = rule(&act, id, &result);
    }
    return ui_leave(core, e);
}

/* ui_run for a control of a card that may be on the glance (10.8): its test may read the run. */
typedef wp_err (*ui_glance_fn)(wp_core *core, const wp_id *id, bool *shown);

static wp_status ui_run_glance(wp_core *core, const wp_id *id, bool valid, ui_glance_fn shown,
                               ui_rule_fn rule)
{
    bool go;
    wp_status status = ui_start(core, valid, &go);
    if (!go)
        return status;
    bool on = false;
    wp_err e = core->store.unavailable ? WP_ERR_OK : shown(core, id, &on);
    if (e == WP_ERR_OK && on) {
        const wp_act act = wp_ui_act(core);
        wp_act_result result;
        e = rule(&act, id, &result);
    }
    return ui_leave(core, e);
}

/* 5.3: the offers of `day` in store->arena; 1.9 on a cache error (as wp_ui_items). */
static wp_err ui_offers(wp_core *core, wp_date day, const wp_offers_offer **list, size_t *count)
{
    wp_store *store = &core->store;
    bool running;
    const uint8_t *run_task = NULL;
    size_t run_len = 0;
    int64_t start;
    wp_err e = wp_ownrun_get(store, store->arena, &running, &run_task, &run_len, &start);
    if (e == WP_ERR_OK)
        e = wp_offers_list(core->items.tasks, core->items.task_count, core->items.budget, day,
                           core->today, running ? run_task : NULL, run_len, store->arena, list,
                           count);
    if (e == WP_ERR_CACHE) {
        store->due = WP_DUE_REBUILD;
        e = wp_store_after_action(store);
    }
    return e;
}

/* ---- 10.2 --------------------------------------------------------------- */

wp_status wp_show_view(wp_core *core, wp_view view)
{
    bool go;
    wp_status status = ui_start(core, (unsigned)view <= (unsigned)WP_VIEW_MONTH, &go);
    if (!go)
        return status;
    /* 10.2: the view already shown: nothing (the Month view keeps its month). */
    return ui_leave_views(core,
                          view != core->ui.view && wp_views_go(&core->ui, view, core->ui.day));
}

/* 10.9: the month of today, as wp_show_today reads it. */
static wp_date ui_today(const wp_core *core)
{
    const wp_clock *clock = &core->store.host.clock;
    int year, month, day;
    clock->local_date(clock->ctx, &year, &month, &day);
    return wp_day_today(year, month, day);
}

/* 10.9: "previous month" (forward false) and "next month". */
static wp_status ui_step_month(wp_core *core, bool forward)
{
    bool go;
    wp_status status = ui_start(core, true, &go);
    if (!go)
        return status;
    bool closed = false;
    wp_date month;
    if (core->ui.view == WP_VIEW_MONTH && (forward ? wp_views_month_after(core->ui.month, &month)
                                                   : wp_views_month_before(core->ui.month, &month)))
        closed = wp_views_go_month(&core->ui, month);
    return ui_leave_views(core, closed);
}

wp_status wp_show_previous_month(wp_core *core)
{
    return ui_step_month(core, false);
}

wp_status wp_show_next_month(wp_core *core)
{
    return ui_step_month(core, true);
}

wp_status wp_show_this_month(wp_core *core)
{
    bool go;
    wp_status status = ui_start(core, true, &go);
    if (!go)
        return status;
    bool closed = core->ui.view == WP_VIEW_MONTH &&
                  wp_views_go_month(&core->ui, wp_views_month_of(ui_today(core)));
    return ui_leave_views(core, closed);
}

wp_status wp_show_day(wp_core *core, wp_day day)
{
    wp_date date = {0};
    bool go;
    wp_status status = ui_start(core, wp_api_values_day(&day, &date), &go);
    if (!go)
        return status;
    bool closed = false;
    if (core->ui.view == WP_VIEW_MONTH) { /* 0.1: a day the Month view shows */
        wp_date grid[42];
        const size_t n = wp_views_month_grid(core->ui.month, grid);
        if (wp_day_compare(date, grid[0]) >= 0 && wp_day_compare(date, grid[n - 1]) <= 0)
            closed = wp_views_go(&core->ui, WP_VIEW_DAY, date);
    }
    return ui_leave_views(core, closed);
}

wp_status wp_show_previous_day(wp_core *core)
{
    bool go;
    wp_status status = ui_start(core, true, &go);
    if (!go)
        return status;
    return ui_leave_views(core, core->ui.view == WP_VIEW_DAY && wp_views_previous_day(&core->ui));
}

wp_status wp_show_next_day(wp_core *core)
{
    bool go;
    wp_status status = ui_start(core, true, &go);
    if (!go)
        return status;
    return ui_leave_views(core, core->ui.view == WP_VIEW_DAY && wp_views_next_day(&core->ui));
}

wp_status wp_show_today(wp_core *core)
{
    bool go;
    wp_status status = ui_start(core, true, &go);
    if (!go)
        return status;
    bool closed = false;
    if (core->ui.view == WP_VIEW_DAY) {
        const wp_clock *clock = &core->store.host.clock;
        int year, month, day;
        clock->local_date(clock->ctx, &year, &month, &day);
        closed = wp_views_go(&core->ui, WP_VIEW_DAY, wp_day_today(year, month, day));
    }
    return ui_leave_views(core, closed);
}

wp_status wp_set_day_count(wp_core *core, int count)
{
    bool go;
    wp_status status = ui_start(core, count == 1 || count == 3 || count == 14, &go);
    if (!go)
        return status;
    return ui_leave_views(core,
                          core->ui.view == WP_VIEW_DAY && wp_views_set_day_count(&core->ui, count));
}

wp_status wp_open_task(wp_core *core, wp_id task)
{
    bool go;
    wp_status status = ui_start(core, wp_api_values_task_id(&task), &go);
    if (!go)
        return status;
    bool shown = ui_card_or_chip(core, &task);
    wp_err e = shown ? WP_ERR_OK : ui_on_glance(core, &task, &shown);
    if (e != WP_ERR_OK)
        return ui_leave(core, e);
    return ui_leave_views(core, shown && wp_views_open_task(&core->ui, &task));
}

/* A close or stop control's task: a task id, or an empty id (text[0] ==
   '\0') when the control was pressed while none was shown (waypoint.h
   wp_close_task). */
static bool ui_task_or_zero(const wp_id *task)
{
    return task->text[0] == '\0' || wp_api_values_task_id(task);
}

wp_status wp_close_task(wp_core *core, wp_id task)
{
    bool go;
    wp_status status = ui_start(core, ui_task_or_zero(&task), &go);
    if (!go)
        return status;
    return ui_leave_views(core, ui_open_task_is(core, &task) && wp_views_close_task(&core->ui));
}

wp_status wp_open_panel(wp_core *core, wp_day day)
{
    wp_date date = {0};
    bool go;
    wp_status status = ui_start(core, wp_api_values_day(&day, &date), &go);
    if (!go)
        return status;
    const wp_offers_offer *list = NULL;
    size_t count = 0;
    wp_err e = WP_ERR_OK;
    bool closed = false;
    /* 0.1: the day total of that day, while it is a day shown. */
    if (core->ui.view == WP_VIEW_DAY && wp_views_day_place(&core->ui, date) >= 0) {
        e = ui_offers(core, date, &list, &count);
        closed = e == WP_ERR_OK && count > 0 && wp_views_open_panel(&core->ui, date);
    }
    if (closed)
        wp_fields_discard_task_view(&core->fields);
    return ui_leave(core, e);
}

wp_status wp_close_panel(wp_core *core)
{
    bool go;
    wp_status status = ui_start(core, true, &go);
    if (!go)
        return status;
    if (core->ui.panel)
        wp_views_close_panel(&core->ui);
    return ui_leave(core, WP_ERR_OK);
}

wp_status wp_open_note(wp_core *core, wp_id task, bool in_task_view)
{
    bool go;
    wp_status status = ui_start(core, wp_api_values_task_id(&task), &go);
    if (!go)
        return status;
    /* 0.1: the text of a tappable note (8.4) on a card shown where it was tapped. */
    bool where = in_task_view ? ui_open_task_is(core, &task) : ui_in_view(core, &task);
    wp_usually_note_kind kind = WP_USUALLY_NOTE_NONE;
    int usual = 0;
    wp_err e = where ? wp_ui_note(core, &task, &kind, &usual) : WP_ERR_OK;
    bool closed = false;
    if (e == WP_ERR_OK && core->store.exit == WP_OK &&
        (kind == WP_USUALLY_NOTE_AMBER || kind == WP_USUALLY_NOTE_GREY))
        closed = wp_views_open_note(&core->ui, &task, in_task_view, usual);
    if (closed)
        wp_fields_discard_task_view(&core->fields);
    return ui_leave(core, e);
}

wp_status wp_close_note(wp_core *core, wp_id task)
{
    bool go;
    wp_status status = ui_start(core, ui_task_or_zero(&task), &go);
    if (!go)
        return status;
    if (core->ui.note_open && ui_same_id(&core->ui.note_task, &task))
        wp_views_close_note(&core->ui);
    return ui_leave(core, WP_ERR_OK);
}

/* 10.7: the fold controls.  0.1: only while the card is in the view with
   that control (a task with a visible step); no edit, so also in "Folder
   unavailable" mode (1.10). */
static wp_status ui_fold(wp_core *core, const wp_id *task, bool unfold)
{
    bool go;
    wp_status status = ui_start(core, wp_api_values_task_id(task), &go);
    if (!go)
        return status;
    const wp_task_rec *t = ui_task(core, task);
    wp_err e = WP_ERR_OK;
    if (ui_rec_in_view(core, t) && t->steps_visible > 0 &&
        wp_folds_unfolded(&core->folds, task) != unfold)
        e = wp_folds_set(&core->folds, task, unfold);
    return ui_leave(core, e);
}

wp_status wp_fold_steps(wp_core *core, wp_id task)
{
    return ui_fold(core, &task, false);
}

wp_status wp_unfold_steps(wp_core *core, wp_id task)
{
    return ui_fold(core, &task, true);
}

/* ---- 3 ------------------------------------------------------------------ */

wp_status wp_set_icon(wp_core *core, wp_id task, const char *icon)
{
    int index = icon ? wp_values_icon_index((const uint8_t *)icon, strlen(icon)) : -1;
    bool go;
    wp_status status = ui_start(core, wp_api_values_task_id(&task) && index >= 0, &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    if (!core->store.unavailable && ui_open_task_is(core, &task)) {
        const wp_act act = wp_ui_act(core);
        wp_act_result result;
        e = wp_actions_set_icon(&act, &task, index, &result);
    }
    return ui_leave(core, e);
}

wp_status wp_set_priority(wp_core *core, wp_id task, int prio)
{
    bool go;
    wp_status status = ui_start(core, wp_api_values_task_id(&task) && prio >= 0 && prio <= 3, &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    if (!core->store.unavailable && ui_open_task_is(core, &task)) {
        const wp_act act = wp_ui_act(core);
        wp_act_result result;
        e = wp_actions_set_priority(&act, &task, prio, &result);
    }
    return ui_leave(core, e);
}

wp_status wp_tick(wp_core *core, wp_id task)
{
    return ui_run_glance(core, &task, wp_api_values_task_id(&task), ui_card_undone,
                         wp_actions_tick);
}

wp_status wp_untick(wp_core *core, wp_id task)
{
    return ui_run_glance(core, &task, wp_api_values_task_id(&task), ui_card_done,
                         wp_actions_untick);
}

/* 10.7: the delete control of the task view, and of a card on the To-do list. */
static bool ui_deletable(const wp_core *core, const wp_id *task)
{
    if (ui_open_task_is(core, task))
        return true;
    const wp_task_rec *t = ui_task(core, task);
    return t != NULL && t->visible && !t->place.on_day && core->ui.view != WP_VIEW_SETTINGS &&
           ui_on_todo_list(core, t);
}

wp_status wp_delete_task(wp_core *core, wp_id task)
{
    return ui_run(core, &task, wp_api_values_task_id(&task), ui_deletable, wp_actions_delete_task);
}

/* 3.6: an occurrence's task view has no "To-do" control (2.7). */
static bool ui_todo_control(const wp_core *core, const wp_id *task)
{
    const wp_task_rec *t = ui_task(core, task);
    return ui_card_or_chip(core, task) && !(t != NULL && t->occurrence);
}

wp_status wp_put_on_todo(wp_core *core, wp_id task)
{
    return ui_run(core, &task, wp_api_values_task_id(&task), ui_todo_control,
                  wp_actions_put_on_todo);
}

wp_status wp_put_on_day(wp_core *core, wp_id task, wp_day day, int part)
{
    wp_date date = {0};
    bool go;
    wp_status status = ui_start(core,
                                wp_api_values_task_id(&task) && wp_api_values_day(&day, &date) &&
                                    part >= 0 && part <= 3,
                                &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    if (!core->store.unavailable && ui_card_or_chip(core, &task)) {
        const wp_act act = wp_ui_act(core);
        wp_act_result result;
        e = wp_actions_put_on_day(&act, &task, date, part, &result);
    }
    return ui_leave(core, e);
}

/* 0.1: the task of a drop's `before` is a visible task on the target. */
static bool ui_on_target(const wp_core *core, const wp_id *before, const wp_actions_target *to)
{
    const wp_task_rec *t = ui_task(core, before);
    if (t == NULL || !t->visible || t->place.on_day != to->on_day)
        return false;
    return !to->on_day || (wp_day_compare(t->place.day, to->day) == 0 && t->place.part == to->part);
}

/* 3.6, a drag dropped on `to` before the card of `before`, or at its end. */
static wp_status ui_drop(wp_core *core, const wp_id *task, const wp_actions_target *to,
                         const wp_id *before, bool valid)
{
    bool go;
    wp_status status = ui_start(core,
                                valid && wp_api_values_task_id(task) &&
                                    (before == NULL || wp_api_values_task_id(before)),
                                &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    if (!core->store.unavailable && ui_card_shown(core, task) &&
        (before == NULL || ui_on_target(core, before, to))) {
        const wp_act act = wp_ui_act(core);
        wp_act_result result;
        e = wp_actions_put(&act, task, to, true, before, &result);
    }
    return ui_leave(core, e);
}

wp_status wp_drop_on_todo(wp_core *core, wp_id task, const wp_id *before)
{
    const wp_actions_target to = {false, {0, 0, 0}, 0};
    return ui_drop(core, &task, &to, before, true);
}

wp_status wp_drop_on_day(wp_core *core, wp_id task, wp_day day, int part, const wp_id *before)
{
    wp_actions_target to = {true, {0, 0, 0}, part};
    bool valid = wp_api_values_day(&day, &to.day) && part >= 0 && part <= 3;
    return ui_drop(core, &task, &to, before, valid);
}

/* 3.7: `start` 0..1439, or -1 to clear. */
static wp_status ui_set_start(wp_core *core, const wp_id *task, int start, bool valid)
{
    bool go;
    wp_status status = ui_start(core, valid, &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    if (!core->store.unavailable && ui_open_task_on_day(core, task)) {
        const wp_act act = wp_ui_act(core);
        wp_act_result result;
        e = wp_actions_set_start(&act, task, start, &result);
    }
    return ui_leave(core, e);
}

wp_status wp_set_start(wp_core *core, wp_id task, int start)
{
    return ui_set_start(core, &task, start,
                        wp_api_values_task_id(&task) && start >= 0 && start <= 1439);
}

wp_status wp_clear_start(wp_core *core, wp_id task)
{
    return ui_set_start(core, &task, -1, wp_api_values_task_id(&task));
}

wp_status wp_tick_step(wp_core *core, wp_id step)
{
    return ui_tick_step(core, NULL, &step, wp_api_values_step_id(&step), true);
}

wp_status wp_untick_step(wp_core *core, wp_id step)
{
    return ui_tick_step(core, NULL, &step, wp_api_values_step_id(&step), false);
}

wp_status wp_tick_step_of(wp_core *core, wp_id task, wp_id step)
{
    return ui_tick_step(core, &task, &step,
                        wp_api_values_task_id(&task) && wp_api_values_step_id(&step), true);
}

wp_status wp_untick_step_of(wp_core *core, wp_id task, wp_id step)
{
    return ui_tick_step(core, &task, &step,
                        wp_api_values_task_id(&task) && wp_api_values_step_id(&step), false);
}

/* 3.13: the repeat control of the open task view (a task on a day, an
   occurrence).  A task that became a series hands its task view and fold
   state to its first occurrence. */
wp_status wp_set_repeat(wp_core *core, wp_id task, wp_repeat repeat)
{
    bool go;
    wp_status status = ui_start(
        core, wp_api_values_task_id(&task) && (unsigned)repeat <= (unsigned)WP_REPEAT_MONTH, &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    const wp_task_rec *t = ui_open_task_is(core, &task) ? ui_task(core, &task) : NULL;
    if (!core->store.unavailable && t != NULL && (t->place.on_day || t->occurrence)) {
        const bool plain = !t->occurrence;
        const wp_date day = t->place.day;
        const wp_act act = wp_ui_act(core);
        wp_act_result result;
        e = wp_actions_set_repeat(&act, &task, repeat, &result);
        bool ok = false;
        if (e == WP_ERR_OK && plain && core->store.exit == WP_OK)
            e = wp_ui_items(core, &ok);
        t = ok ? ui_task(core, &task) : NULL;
        if (t != NULL && t->series) {
            wp_id first;
            wp_repeat_occ_id(&task, day, &first);
            if (wp_folds_unfolded(&core->folds, &task))
                e = wp_folds_set(&core->folds, &first, true);
            if (ui_open_task_is(core, &task))
                core->ui.task = first;
        }
    }
    return ui_leave(core, e);
}

wp_status wp_delete_step(wp_core *core, wp_id step)
{
    return ui_run(core, &step, wp_api_values_step_id(&step), ui_step_shown, wp_actions_delete_step);
}

/* 3.8 (D-I-2, D-I-3): the icon control of a step of the open task view. */
wp_status wp_set_step_icon(wp_core *core, wp_id step, const char *icon)
{
    int index = icon ? wp_values_icon_index((const uint8_t *)icon, strlen(icon)) : -1;
    bool go;
    wp_status status = ui_start(core, wp_api_values_step_id(&step) && index >= 0, &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    if (!core->store.unavailable && ui_step_shown(core, &step)) {
        const wp_act act = wp_ui_act(core);
        wp_act_result result;
        e = wp_actions_set_step_icon(&act, &step, index, &result);
    }
    return ui_leave(core, e);
}

wp_status wp_move_step(wp_core *core, wp_id step, const wp_id *before)
{
    bool go;
    wp_status status = ui_start(
        core, wp_api_values_step_id(&step) && (before == NULL || wp_api_values_step_id(before)),
        &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    if (!core->store.unavailable && ui_step_shown(core, &step) &&
        (before == NULL || ui_step_shown(core, before))) {
        const wp_act act = wp_ui_act(core);
        wp_act_result result;
        e = wp_actions_move_step(&act, &step, before, &result);
    }
    return ui_leave(core, e);
}

/* ---- 5.6 ------------------------------------------------------------------ */

wp_status wp_move_to_next_day(wp_core *core, wp_id task)
{
    bool go;
    wp_status status = ui_start(core, wp_api_values_task_id(&task), &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    if (!core->store.unavailable && core->ui.panel) {
        const wp_offers_offer *list = NULL;
        size_t count = 0;
        e = ui_offers(core, core->ui.panel_day, &list, &count);
        if (e == WP_ERR_OK && wp_offers_has(list, count, core->items.tasks, &task)) {
            const wp_act act = wp_ui_act(core);
            wp_act_result result;
            e = wp_actions_move_to_next_day(&act, &task, core->ui.panel_day, &result);
        }
    }
    return ui_leave(core, e);
}

/* ---- 6: the timer ---------------------------------------------------------- */

/* 10.3: the timer control of the card of `task`, a card that is shown or on the glance (10.8):
   Start (`stop` false) or Stop (`stop` true).  A done task has neither. */
static wp_err ui_timer_control(wp_core *core, const wp_id *task, bool stop, bool *shown)
{
    *shown = false;
    bool undone = false;
    wp_err e = core->store.unavailable ? WP_ERR_OK : ui_card_undone(core, task, &undone);
    if (e != WP_ERR_OK || !undone)
        return e;
    wp_ui_timer timer;
    e = wp_ui_timer_now(core, &timer);
    if (e != WP_ERR_OK || core->store.exit != WP_OK)
        return e;
    const bool on = timer.running && timer.task_len == strlen(task->text) &&
                    memcmp(timer.task, task->text, timer.task_len) == 0;
    *shown = on == stop;
    return WP_ERR_OK;
}

wp_status wp_start_timer(wp_core *core, wp_id task)
{
    bool go;
    wp_status status = ui_start(core, wp_api_values_task_id(&task), &go);
    if (!go)
        return status;
    bool shown = false;
    wp_err e = ui_timer_control(core, &task, false, &shown);
    if (e == WP_ERR_OK && shown) {
        const wp_act act = wp_ui_act(core);
        wp_act_result result;
        e = wp_actions_start_timer(&act, &task, &result);
    }
    return ui_leave(core, e);
}

wp_status wp_stop_timer(wp_core *core, wp_id task)
{
    bool go;
    wp_status status = ui_start(core, ui_task_or_zero(&task), &go);
    if (!go)
        return status;
    bool shown = false;
    wp_err e = ui_timer_control(core, &task, true, &shown);
    if (e == WP_ERR_OK && shown) {
        const wp_act act = wp_ui_act(core);
        wp_act_result result;
        e = wp_actions_stop_timer(&act, &result);
    }
    return ui_leave(core, e);
}

/* The three controls of the question of 6.5: shown exactly while it is. */
typedef enum ui_answer { UI_STILL_WORKING, UI_STOP_NOW, UI_SAVE } ui_answer;

static wp_status ui_question_control(wp_core *core, ui_answer answer)
{
    bool go;
    wp_status status = ui_start(core, true, &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    if (answer == UI_STILL_WORKING) {
        e = wp_ui_still_working(core);
    } else if (answer == UI_STOP_NOW) {
        wp_act_result result;
        e = wp_ui_stop_now(core, &result);
    } else {
        bool shown = false;
        e = wp_ui_question(core, &shown);
        if (e == WP_ERR_OK && shown) {
            const wp_field field = {WP_FIELD_MINUTES_SPENT, {{0}}, 0};
            bool stopped;
            e = wp_ui_commit(core, field, &stopped);
        }
    }
    return ui_leave(core, e);
}

wp_status wp_still_working(wp_core *core)
{
    return ui_question_control(core, UI_STILL_WORKING);
}

wp_status wp_stop_now(wp_core *core)
{
    return ui_question_control(core, UI_STOP_NOW);
}

wp_status wp_save_minutes_spent(wp_core *core)
{
    return ui_question_control(core, UI_SAVE);
}

wp_status wp_save_typed_minutes(wp_core *core, wp_id task, int64_t done)
{
    bool go;
    wp_status status = ui_start(core, wp_api_values_task_id(&task), &go);
    if (!go)
        return status;
    /* 6.6; 0.1: only while that task's task view is open, its task is untimed today (the
       control is shown) and its `done` is still the one shown.  The refresh of ui_start discards
       the field when its task is not untimed today, and every field in Folder unavailable mode
       (wp_ui_refresh): the field dirty, it is shown. */
    const wp_task_rec *t = core->fields.typed_minutes.dirty && ui_open_task_is(core, &task)
                               ? ui_task(core, &task)
                               : NULL;
    wp_err e = WP_ERR_OK;
    if (t != NULL && t->done_at == done) {
        const wp_field field = {WP_FIELD_TYPED_MINUTES, {{0}}, 0};
        bool stopped;
        e = wp_ui_commit(core, field, &stopped);
    }
    return ui_leave(core, e);
}

/* 7.5: the line `field` of `task` would show now, in store->arena; for
   `place` the line in place `where` of ui_moved_places. */
static wp_err ui_undo_line(wp_core *core, const wp_id *task, wp_undo_field field, size_t where,
                           wp_undoline *line)
{
    wp_store *store = &core->store;
    const wp_ui *ui = &core->ui;
    wp_err e = WP_ERR_OK;
    switch (field) {
    case WP_UNDO_LENGTH: {
        const size_t t =
            wp_items_task(&core->items, (const uint8_t *)task->text, strlen(task->text));
        if (ui_card_shown(core, task) && t != SIZE_MAX)
            e = wp_undoline_length(&core->undo, store->cache, &core->items, t, store->arena, line);
        break;
    }
    case WP_UNDO_PLACE: {
        /* The top of each day shown, then of the To-do list (10.2). */
        wp_date days[WP_DAYS_MAX] = {{0}};
        const size_t n = ui->view == WP_VIEW_DAY ? wp_views_days(ui, days) : 0;
        if (where < n)
            e = wp_undoline_moved(&core->undo, store->cache, &core->items, true, days[where],
                                  store->arena, line);
        else if (ui->view != WP_VIEW_SETTINGS)
            e = wp_undoline_moved(&core->undo, store->cache, &core->items, false, days[0],
                                  store->arena, line);
        break;
    }
    case WP_UNDO_DELETED:
        e = wp_undoline_deleted(&core->undo, store->cache, &core->items, store->arena, line);
        break;
    case WP_UNDO_SEGMENT: {
        /* On the card of the segment's task (`task` is the segment's id). */
        size_t t = SIZE_MAX;
        e = wp_undoline_typed_task(&core->undo, task, &core->items, store->arena, &t);
        if (e == WP_ERR_OK && t != SIZE_MAX && ui_card_shown(core, &core->items.tasks[t].id))
            e = wp_undoline_typed(&core->undo, store->cache, &core->items, t, store->arena, line);
        break;
    }
    }
    if (e == WP_ERR_CACHE) {
        store->due = WP_DUE_REBUILD;
        e = wp_store_after_action(store);
    }
    return e;
}

wp_status wp_undo(wp_core *core, wp_id task, wp_undo_field field, wp_stamp stamp)
{
    const bool valid = (unsigned)field <= (unsigned)WP_UNDO_SEGMENT &&
                       (field == WP_UNDO_SEGMENT ? wp_api_values_segment_id(&task)
                                                 : wp_api_values_task_id(&task)) &&
                       (stamp.d[0] == '\0' ||
                        (wp_id_is_hex16((const uint8_t *)stamp.d, 16) && stamp.d[16] == '\0'));
    bool go;
    wp_status status = ui_start(core, valid, &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    /* An empty stamp (d[0] == '\0') is an Undo pressed while none was
       shown (waypoint.h wp_undo): only the commit of 0.7. */
    if (!core->store.unavailable && stamp.d[0] != '\0') {
        bool shown = false;
        /* `place`: the line of any day shown or of the To-do list. */
        const size_t places = field == WP_UNDO_PLACE ? WP_DAYS_MAX + 1 : 1;
        for (size_t where = 0;
             e == WP_ERR_OK && core->store.exit == WP_OK && !shown && where < places; where++) {
            wp_undoline line = {0};
            e = ui_undo_line(core, &task, field, where, &line);
            shown = e == WP_ERR_OK && line.shown && ui_same_id(&line.task, &task) &&
                    line.field == field && strcmp(line.stamp.d, stamp.d) == 0 &&
                    line.stamp.l == stamp.l && line.stamp.c == stamp.c;
        }
        if (shown) {
            /* 7.5: the length offer of an occurrence is its series' slot (2.7). */
            const wp_task_rec *t = field == WP_UNDO_LENGTH ? ui_task(core, &task) : NULL;
            wp_id slot = task;
            if (t != NULL && t->occurrence && t->series_index != SIZE_MAX)
                slot = core->items.tasks[t->series_index].id;
            const wp_act act = wp_ui_act(core);
            wp_act_result result;
            e = wp_actions_undo(&act, &slot, field, &result);
        }
    }
    return ui_leave(core, e);
}

/* 8.5: "Use N" (use) or "Keep" of the open note of `task`; with `same_n`, only while its N is
   `minutes` (0.1).  The note closes when the write was made or dropped (1.12 step 1). */
static wp_status ui_note_tap(wp_core *core, const wp_id *task, bool valid, bool same_n, int minutes,
                             bool use)
{
    bool go;
    wp_status status = ui_start(core, valid, &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    const wp_ui *ui = &core->ui;
    if (!core->store.unavailable && ui->note_open && ui_same_id(&ui->note_task, task) &&
        (!same_n || ui->note_minutes == minutes)) {
        const wp_act act = wp_ui_act(core);
        wp_act_result result = {false, WP_EDITS_DISABLED}; /* untouched when nothing was done */
        e = use ? wp_actions_use_usual(&act, task, ui->note_minutes, &result)
                : wp_actions_keep_length(&act, task, ui->note_minutes, &result);
        if (result.outcome == WP_EDITS_WRITTEN || result.outcome == WP_EDITS_DROPPED)
            wp_views_close_note(&core->ui);
    }
    return ui_leave(core, e);
}

wp_status wp_use_usual(wp_core *core, wp_id task, int minutes)
{
    return ui_note_tap(core, &task, wp_api_values_task_id(&task), true, minutes, true);
}

wp_status wp_keep_length(wp_core *core, wp_id task)
{
    return ui_note_tap(core, &task, wp_api_values_task_id(&task), false, 0, false);
}

/* ---- 4.5, 3.11: the suggested tasks ----------------------------------------- */

/* The suggestions now, in a->arena; *first the first one of the page shown. */
static wp_err ui_suggestions(wp_core *core, wp_arena *arena, const wp_suggest_item **list,
                             size_t *count, size_t *first)
{
    const wp_items *items = &core->items;
    wp_err e = wp_suggest_list(items->tasks, items->task_count, items->steps, items->step_count,
                               core->today, core->today_start, core->suggest.added,
                               core->suggest.added_count, arena, list, count);
    *first = WP_SUGGESTED_PAGE * core->suggest.page < *count
                 ? WP_SUGGESTED_PAGE * core->suggest.page
                 : 0;
    return e;
}

/* 0.1: the suggestion on the page shown with the key of `title` and `reason`, added or not as
   `added`, or NULL.  `title` is cleaned as a field's text (0.3) before its key is taken. */
static wp_err ui_suggestion_shown(wp_core *core, wp_arena *arena, const char *title,
                                  const char *reason, bool added, const wp_suggest_item **found)
{
    *found = NULL;
    if (core->ui.view == WP_VIEW_SETTINGS)
        return WP_ERR_OK;
    const wp_suggest_item *list = NULL;
    size_t count = 0, first = 0;
    wp_buf clean, key;
    wp_buf_init(&clean);
    wp_buf_init(&key);
    wp_err e = ui_suggestions(core, arena, &list, &count, &first);
    if (e == WP_ERR_OK)
        e = wp_input_clean(&clean, (const uint8_t *)title, strlen(title));
    if (e == WP_ERR_OK)
        e = wp_key(&key, clean.data, clean.len);
    for (size_t i = first; e == WP_ERR_OK && i < count && i < first + WP_SUGGESTED_PAGE; i++) {
        const wp_suggest_item *it = &list[i];
        if (it->added == added && it->key_len == key.len &&
            (key.len == 0 || memcmp(it->key, key.data, key.len) == 0) &&
            strcmp(it->reason, reason) == 0)
            *found = it;
    }
    wp_buf_free(&clean);
    wp_buf_free(&key);
    return e;
}

wp_status wp_add_suggestion(wp_core *core, const char *title, const char *reason)
{
    bool go;
    wp_status status = ui_start(core, title != NULL && reason != NULL, &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    if (!core->store.unavailable) {
        const wp_act act = wp_ui_act(core);
        const wp_suggest_item *it;
        e = ui_suggestion_shown(core, act.arena, title, reason, false, &it);
        if (e == WP_ERR_OK && it != NULL)
            e = wp_suggest_state_reserve(&core->suggest, it->key, it->key_len);
        if (e == WP_ERR_OK && it != NULL) {
            wp_id id;
            wp_act_result result = {0};
            e = wp_actions_add_suggestion(&act, it->title, it->title_len, it->icon, it->len, &id,
                                          &result);
            /* 3.11: an added task when steps 5 and 6 of 1.12 succeeded. */
            wp_suggest_state_commit(&core->suggest, &id,
                                    e == WP_ERR_OK && result.edited &&
                                        result.outcome == WP_EDITS_WRITTEN);
        }
    }
    return ui_leave(core, e);
}

static int ui_id_cmp(const void *a, const void *b)
{
    return strcmp(((const wp_id *)a)->text, ((const wp_id *)b)->text);
}

wp_status wp_take_back_suggestion(wp_core *core, const char *title, const char *reason)
{
    bool go;
    wp_status status = ui_start(core, title != NULL && reason != NULL, &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    if (!core->store.unavailable) {
        const wp_act act = wp_ui_act(core);
        const wp_suggest_item *it;
        const wp_suggest_state *st = &core->suggest;
        e = ui_suggestion_shown(core, act.arena, title, reason, true, &it);
        bool *counts = NULL;
        wp_id *ids = NULL;
        if (e == WP_ERR_OK && it != NULL) {
            counts = wp_arena_alloc(act.arena, st->added_count * sizeof *counts);
            ids = wp_arena_alloc(act.arena, st->added_count * sizeof *ids);
            if (counts == NULL || ids == NULL)
                e = WP_ERR_NO_MEMORY;
            else
                e = wp_suggest_counting(core->items.tasks, core->items.task_count, st->added,
                                        st->added_count, act.arena, counts);
        }
        if (e == WP_ERR_OK && it != NULL) {
            /* Every added task that counts with the suggestion's key, in order of id. */
            size_t n = 0;
            for (size_t i = 0; i < st->added_count; i++)
                if (counts[i] && st->added[i].key_len == it->key_len &&
                    (it->key_len == 0 || memcmp(st->added[i].key, it->key, it->key_len) == 0))
                    ids[n++] = st->added[i].task;
            qsort(ids, n, sizeof *ids, ui_id_cmp);
            wp_act_result result = {0};
            e = wp_actions_delete_tasks(&act, ids, n, &result);
        }
    }
    return ui_leave(core, e);
}

wp_status wp_show_other_suggestions(wp_core *core)
{
    bool go;
    wp_status status = ui_start(core, true, &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    if (core->ui.view != WP_VIEW_SETTINGS) {
        const wp_suggest_item *list = NULL;
        size_t count = 0, first = 0;
        wp_arena_reset(core->act);
        e = ui_suggestions(core, core->act, &list, &count, &first);
        if (e == WP_ERR_OK && count > 0) {
            /* 4.5: s the page shown; the next one, or 0 after the last; the added tasks go. */
            const size_t s = first / WP_SUGGESTED_PAGE;
            core->suggest.page = WP_SUGGESTED_PAGE * (s + 1) < count ? s + 1 : 0;
            wp_suggest_state_clear(&core->suggest);
        }
    }
    return ui_leave(core, e);
}

/* ---- 10 ------------------------------------------------------------------ */

/* ---- 3.12, the add sheet ---------------------------------------------------- */

wp_status wp_open_add(wp_core *core, const wp_day *day, int part)
{
    wp_date date = {0};
    bool go;
    wp_status status = ui_start(
        core, day == NULL || (wp_api_values_day(day, &date) && part >= 0 && part <= 3), &go);
    if (!go)
        return status;
    bool closed = false;
    if (core->ui.view != WP_VIEW_SETTINGS && !core->ui.add_open) {
        closed = wp_views_open_add(&core->ui);
        wp_addsheet_reset(&core->add, day != NULL, date, part);
    }
    return ui_leave_views(core, closed);
}

/* What a control of the add sheet acts on: the draft while the sheet is open, else NULL. */
static wp_addsheet *ui_draft(wp_core *core)
{
    return core->ui.add_open ? &core->add : NULL;
}

/* The frame of a control of the add sheet that makes no edit.  False: return *status at
   once.  True: *d is the draft, or NULL when no add sheet is open (nothing more). */
static bool ui_add_begin(wp_core *core, bool valid, wp_status *status, wp_addsheet **d)
{
    bool go;
    *status = ui_start(core, valid, &go);
    *d = go ? ui_draft(core) : NULL;
    return go;
}

wp_status wp_add_set_icon(wp_core *core, const char *icon)
{
    const int index = icon == NULL ? -1 : wp_values_icon_index((const uint8_t *)icon, strlen(icon));
    wp_addsheet *d;
    wp_status status;
    if (!ui_add_begin(core, index >= 0, &status, &d))
        return status;
    if (d != NULL)
        d->icon = wp_values_icon_name(index);
    return ui_leave(core, WP_ERR_OK);
}

wp_status wp_add_set_priority(wp_core *core, int prio)
{
    wp_addsheet *d;
    wp_status status;
    if (!ui_add_begin(core, prio >= 0 && prio <= 3, &status, &d))
        return status;
    if (d != NULL)
        d->prio = prio;
    return ui_leave(core, WP_ERR_OK);
}

wp_status wp_add_put_on_todo(wp_core *core)
{
    wp_addsheet *d;
    wp_status status;
    if (!ui_add_begin(core, true, &status, &d))
        return status;
    if (d != NULL)
        wp_addsheet_put_on_todo(d);
    return ui_leave(core, WP_ERR_OK);
}

wp_status wp_add_put_on_day(wp_core *core, wp_day day, int part)
{
    wp_date date = {0};
    wp_addsheet *d;
    wp_status status;
    if (!ui_add_begin(core, wp_api_values_day(&day, &date) && part >= 0 && part <= 3, &status, &d))
        return status;
    if (d != NULL)
        wp_addsheet_put_on_day(d, date, part);
    return ui_leave(core, WP_ERR_OK);
}

wp_status wp_add_set_start(wp_core *core, int start)
{
    wp_addsheet *d;
    wp_status status;
    if (!ui_add_begin(core, start >= 0 && start <= 1439, &status, &d))
        return status;
    if (d != NULL && d->on_day)
        wp_addsheet_set_start(d, start);
    return ui_leave(core, WP_ERR_OK);
}

wp_status wp_add_clear_start(wp_core *core)
{
    wp_addsheet *d;
    wp_status status;
    if (!ui_add_begin(core, true, &status, &d))
        return status;
    if (d != NULL && d->on_day)
        d->start = -1;
    return ui_leave(core, WP_ERR_OK);
}

wp_status wp_add_delete_step(wp_core *core, int key)
{
    wp_addsheet *d;
    wp_status status;
    if (!ui_add_begin(core, key >= 1, &status, &d))
        return status;
    if (d != NULL)
        wp_addsheet_delete_step(d, key); /* 0.1: only a step with that key */
    return ui_leave(core, WP_ERR_OK);
}

wp_status wp_add_cancel(wp_core *core)
{
    wp_addsheet *d;
    wp_status status;
    if (!ui_add_begin(core, true, &status, &d))
        return status;
    if (d != NULL)
        wp_views_close_add(&core->ui); /* the refresh discards its inputs */
    return ui_leave(core, WP_ERR_OK);
}

wp_status wp_add_save(wp_core *core)
{
    bool go;
    wp_status status = ui_start(core, true, &go);
    if (!go)
        return status;
    wp_err e = WP_ERR_OK;
    if (!core->store.unavailable && core->ui.add_open) {
        bool stopped;
        e = wp_ui_add_save(core, &stopped);
    }
    return ui_leave(core, e);
}

wp_status wp_time_passed(wp_core *core)
{
    bool go;
    return wp_ui_begin(core, &go); /* the refresh: 7.4, 9.1; the question of 6.5 is computed */
}

/* True when the screen could not be built: exit or an error. */
static bool ui_screen_failed(const wp_core *core, wp_err e)
{
    return e != WP_ERR_OK || core->store.exit != WP_OK;
}

/* 10.10: the current time of day, the minutes from the start of today to `now`, 0..1439; 0
   when today was replaced by 1970-01-01, 1439 when by 9999-12-31 (0.1). */
static int ui_time_of_day(const wp_core *core, int64_t now)
{
    if (core->today_replaced != 0)
        return core->today_replaced < 0 ? 0 : 1439;
    const int64_t minutes = (now - core->today_start) / 60000;
    return minutes < 0 ? 0 : minutes > 1439 ? 1439 : (int)minutes;
}

const wp_screen *wp_screen_now(wp_core *core)
{
    wp_store *store = &core->store;
    bool go = false;
    if (store->exit != WP_OK || wp_ui_begin(core, &go) != WP_OK || !go)
        return NULL;
    bool ok;
    wp_err e = wp_ui_items(core, &ok);
    if (e != WP_ERR_OK || !ok)
        return NULL;
    if (wp_timer_snooze_load(&core->snooze, &store->host.private_storage, store->arena) !=
        WP_ERR_OK)
        return NULL;
    const int64_t reading = store->host.clock.now_ms(store->host.clock.ctx);
    const int64_t now = wp_hlc_now(reading);
    const wp_screen_in in = {.store = store,
                             .ui = &core->ui,
                             .folds = &core->folds,
                             .fields = &core->fields,
                             .items = &core->items,
                             .now = now,
                             .clock_in_range = reading == now,
                             .undo = &core->undo,
                             .today = core->today,
                             .today_start = core->today_start,
                             .today_replaced = core->today_replaced != 0,
                             .time_of_day = ui_time_of_day(core, now),
                             .suggest = &core->suggest,
                             .snooze = &core->snooze,
                             .add = &core->add};
    wp_arena_reset(core->shown);
    e = wp_screen_build(&in, core->shown, &core->screen);
    if (e == WP_ERR_CACHE) {
        store->due = WP_DUE_REBUILD; /* 1.9 */
        e = wp_store_after_action(store);
        ok = false;
        if (!ui_screen_failed(core, e))
            e = wp_ui_refresh(core, &ok);
        if (ui_screen_failed(core, e) || !ok)
            return NULL;
        wp_arena_reset(core->shown);
        e = wp_screen_build(&in, core->shown, &core->screen);
    }
    return ui_screen_failed(core, e) ? NULL : &core->screen;
}
