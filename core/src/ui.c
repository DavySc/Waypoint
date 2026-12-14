#include <string.h>

#include "ui.h"

#include "api_values.h"
#include "hlc.h"
#include "notes.h"
#include "numfield.h"
#include "offers.h"
#include "ownrun.h"
#include "timer.h"
#include "timertext.h"
#include "title.h"

wp_status wp_ui_status(const wp_core *core, wp_err e)
{
    if (core->store.exit != WP_OK)
        return core->store.exit;
    return e == WP_ERR_NO_MEMORY ? WP_NO_MEMORY : WP_OK;
}

wp_status wp_ui_begin(wp_core *core, bool *go)
{
    wp_store *store = &core->store;
    *go = false;
    if (store->exit != WP_OK)
        return store->exit;
    wp_err e = wp_store_ensure_cache(store);
    if (e == WP_ERR_OK && store->exit == WP_OK) {
        wp_arena_reset(store->arena);
        e = wp_ui_refresh(core, go);
    }
    if (e != WP_ERR_OK || store->exit != WP_OK)
        *go = false;
    return wp_ui_status(core, e);
}

/* 2.7: the days whose occurrences the screen and the controls look at:
   the days shown and the day after them (5.3: an offer reads the next
   day), the days of the glance (10.8, in every view), and in the Month
   view the days of its grid (10.9). */
static void wp_ui_window(wp_core *core)
{
    wp_items_range ranges[WP_ITEMS_RANGES];
    wp_date days[WP_DAYS_MAX];
    size_t n = 0;
    ranges[n++] = (wp_items_range){core->ui.day, wp_views_days(&core->ui, days) + 1};
    if (wp_views_in_range(core->today)) /* not before the first refresh */
        ranges[n++] = (wp_items_range){core->today, 2};
    if (core->ui.view == WP_VIEW_MONTH) {
        wp_date grid[42];
        const size_t places = wp_views_month_grid(core->ui.month, grid);
        size_t from = 0;
        while (from < places && !wp_views_in_range(grid[from]))
            from++;
        if (from < places)
            ranges[n++] = (wp_items_range){grid[from], places - from};
    }
    wp_items_window(&core->items, ranges, n);
}

wp_err wp_ui_items(wp_core *core, bool *ok)
{
    wp_store *store = &core->store;
    *ok = false;
    wp_err e = wp_store_ensure_cache(store);
    if (e != WP_ERR_OK || store->exit != WP_OK)
        return e;
    /* 2.7: the occurrences of the days shown and of the day after them. */
    wp_ui_window(core);
    e = wp_items_get(&core->items, store);
    if (e == WP_ERR_CACHE) {
        store->due = WP_DUE_REBUILD; /* 1.9 */
        e = wp_store_after_action(store);
        if (e != WP_ERR_OK || store->exit != WP_OK)
            return e;
        e = wp_items_get(&core->items, store);
        if (e == WP_ERR_CACHE) {
            store->due = WP_DUE_REBUILD; /* D-M3-8: the next one is due */
            return WP_ERR_OK;
        }
    }
    *ok = e == WP_ERR_OK;
    return e;
}

wp_act wp_ui_act(wp_core *core)
{
    wp_store *store = &core->store;
    wp_arena_reset(core->act);
    return (wp_act){.store = store,
                    .items = &core->items,
                    .arena = core->act,
                    .now = wp_hlc_now(store->host.clock.now_ms(store->host.clock.ctx)),
                    .undo = &core->undo,
                    .today = core->today,
                    .today_start = core->today_start};
}

static wp_err ui_cache_error(wp_core *core, wp_err e)
{
    if (e != WP_ERR_CACHE)
        return e;
    core->store.due = WP_DUE_REBUILD; /* 1.9 */
    return wp_store_after_action(&core->store);
}

/* 5.3: the offers of the open panel's day in store->arena.  WP_ERR_CACHE: 1.9 is applied here. */
static wp_err ui_offers(wp_core *core, const wp_offers_offer **list, size_t *count)
{
    wp_store *store = &core->store;
    bool running;
    const uint8_t *run_task = NULL;
    size_t run_len = 0;
    int64_t start;
    wp_err e = wp_ownrun_get(store, store->arena, &running, &run_task, &run_len, &start);
    if (e == WP_ERR_OK)
        e = wp_offers_list(core->items.tasks, core->items.task_count, core->items.budget,
                           core->ui.panel_day, core->today, running ? run_task : NULL, run_len,
                           store->arena, list, count);
    return ui_cache_error(core, e);
}

wp_err wp_ui_note(wp_core *core, const wp_id *task, wp_usually_note_kind *kind, int *usual)
{
    *kind = WP_USUALLY_NOTE_NONE;
    *usual = 0;
    const wp_items *items = &core->items;
    size_t x = wp_items_task(items, (const uint8_t *)task->text, strlen(task->text));
    if (x == SIZE_MAX)
        return WP_ERR_OK;
    wp_store *store = &core->store;
    bool running;
    const uint8_t *run_task = NULL;
    size_t run_len = 0;
    int64_t start;
    wp_err e = wp_ownrun_get(store, store->arena, &running, &run_task, &run_len, &start);
    if (e != WP_ERR_OK)
        return ui_cache_error(core, e);
    running = running && wp_notes_running(&items->tasks[x], run_task, run_len);
    *kind = wp_notes_card(items->tasks, items->task_count, x, running, usual);
    return WP_ERR_OK;
}

wp_err wp_ui_timer_now(wp_core *core, wp_ui_timer *timer)
{
    wp_store *store = &core->store;
    memset(timer, 0, sizeof *timer);
    if (store->exit != WP_OK)
        return WP_ERR_OK;
    wp_ui_timer t;
    memset(&t, 0, sizeof t);
    wp_err e = wp_ownrun_get(store, store->arena, &t.running, &t.task, &t.task_len, &t.start);
    if (e != WP_ERR_OK)
        return ui_cache_error(core, e);
    if (!t.running)
        return WP_ERR_OK;
    e = wp_timer_snooze_load(&core->snooze, &store->host.private_storage, store->arena);
    if (e != WP_ERR_OK)
        return e;
    const size_t x = wp_items_task(&core->items, t.task, t.task_len);
    t.len = x == SIZE_MAX ? 0 : core->items.tasks[x].len;
    t.now = wp_hlc_now(store->host.clock.now_ms(store->host.clock.ctx));
    t.question = !store->unavailable && wp_timer_question(t.start, t.len, &core->snooze, t.now);
    *timer = t;
    return WP_ERR_OK;
}

wp_err wp_ui_running_card(wp_core *core, size_t *task)
{
    *task = SIZE_MAX;
    wp_store *store = &core->store;
    bool running = false;
    const uint8_t *run_task = NULL;
    size_t run_len = 0;
    int64_t start = 0;
    wp_err e = wp_ownrun_get(store, store->arena, &running, &run_task, &run_len, &start);
    if (e != WP_ERR_OK)
        return ui_cache_error(core, e);
    const size_t x = running ? wp_items_task(&core->items, run_task, run_len) : SIZE_MAX;
    if (x != SIZE_MAX && wp_notes_running(&core->items.tasks[x], run_task, run_len))
        *task = x;
    return WP_ERR_OK;
}

wp_err wp_ui_question(wp_core *core, bool *shown)
{
    wp_ui_timer timer;
    wp_err e = wp_ui_timer_now(core, &timer);
    *shown = e == WP_ERR_OK && timer.question;
    return e;
}

wp_err wp_ui_still_working(wp_core *core)
{
    wp_ui_timer timer;
    wp_err e = wp_ui_timer_now(core, &timer);
    if (e != WP_ERR_OK || !timer.question)
        return e;
    return wp_timer_snooze_store(&core->snooze, &core->store.host.private_storage, timer.start,
                                 wp_timertext_elapsed(timer.now, timer.start) +
                                     wp_timer_threshold(timer.len));
}

wp_err wp_ui_stop_now(wp_core *core, wp_act_result *result)
{
    bool shown = false;
    result->edited = false;
    result->outcome = WP_EDITS_DROPPED;
    wp_err e = wp_ui_question(core, &shown);
    if (e != WP_ERR_OK || !shown)
        return e;
    const wp_act act = wp_ui_act(core);
    return wp_actions_stop_timer(&act, result);
}

wp_err wp_ui_typed(wp_core *core, bool *typed)
{
    *typed = false;
    wp_store *store = &core->store;
    const wp_ui *ui = &core->ui;
    /* Every caller comes after a refresh (wp_ui_refresh), which closes a task view of a task
       that is gone, with the store not exited. */
    WP_ASSERT(store->exit == WP_OK);
    if (!ui->task_open)
        return WP_ERR_OK;
    const size_t x =
        wp_items_task(&core->items, (const uint8_t *)ui->task.text, strlen(ui->task.text));
    WP_ASSERT(x != SIZE_MAX);
    /* The run is read only for a task that is untimed today but for it. */
    if (!wp_notes_untimed(&core->items.tasks[x], core->today_start, NULL, 0))
        return WP_ERR_OK;
    bool running = false;
    const uint8_t *run_task = NULL;
    size_t run_len = 0;
    int64_t start = 0;
    wp_err e = wp_ownrun_get(store, store->arena, &running, &run_task, &run_len, &start);
    if (e != WP_ERR_OK)
        return ui_cache_error(core, e);
    *typed = wp_notes_untimed(&core->items.tasks[x], core->today_start, running ? run_task : NULL,
                              run_len);
    return WP_ERR_OK;
}

wp_err wp_ui_field_shown(wp_core *core, wp_field field, bool *shown)
{
    bool question = false, typed = false;
    wp_err e = field.kind == WP_FIELD_MINUTES_SPENT ? wp_ui_question(core, &question) : WP_ERR_OK;
    if (e == WP_ERR_OK && field.kind == WP_FIELD_TYPED_MINUTES)
        e = wp_ui_typed(core, &typed);
    *shown = e == WP_ERR_OK && core->store.exit == WP_OK &&
             wp_fields_shown(field, &core->ui, &core->items, question, typed);
    return e;
}

void wp_ui_last_step(void *ctx, int64_t now)
{
    wp_core *core = ctx;
    wp_store *store = &core->store;
    wp_arena_reset(core->pass);
    const wp_act act = {.store = store,
                        .items = &core->items,
                        .arena = core->pass,
                        .now = now,
                        .undo = &core->undo,
                        .today = core->today,
                        .today_start = core->today_start};
    wp_act_result result = {0};
    const wp_err e = wp_actions_after_read_pass(&act, &result);
    if (e == WP_ERR_NO_MEMORY) {
        store->last_step_no_memory = true;
    } else if (e == WP_ERR_CACHE) {
        /* 1.9, as for an edit made in the last step of a pass. */
        if (store->rebuilding)
            store->exit = WP_EXIT_NO_LOCAL_DATA;
        else
            store->due = WP_DUE_REBUILD;
    }
}

/* 8.5: the opened note closes when 8.4 no longer gives its task a "usually" note or the
   task's card is the running card. */
static wp_err ui_refresh_note(wp_core *core, bool *ok)
{
    wp_usually_note_kind kind;
    int usual;
    wp_err e = wp_ui_note(core, &core->ui.note_task, &kind, &usual);
    if (e != WP_ERR_OK || core->store.exit != WP_OK) {
        *ok = false;
        return e;
    }
    if (kind != WP_USUALLY_NOTE_AMBER && kind != WP_USUALLY_NOTE_GREY)
        wp_views_close_note(&core->ui);
    return WP_ERR_OK;
}

wp_err wp_ui_refresh(wp_core *core, bool *ok)
{
    wp_store *store = &core->store;
    *ok = false;
    if (store->exit != WP_OK)
        return WP_ERR_OK;
    int year, month, day;
    store->host.clock.local_date(store->host.clock.ctx, &year, &month, &day);
    core->today = wp_day_today(year, month, day); /* 9.1 */
    core->today_replaced = wp_day_replaced(year);
    core->today_start = wp_hlc_now(store->host.clock.today_start_ms(store->host.clock.ctx));
    wp_undo_expire(&core->undo, core->today); /* 7.4 */
    wp_undo_expire_old(&core->undo, wp_hlc_now(store->host.clock.now_ms(store->host.clock.ctx)));
    wp_err e = wp_ui_items(core, ok);
    if (e != WP_ERR_OK || !*ok) {
        *ok = false;
        return e;
    }
    if (store->unavailable)
        wp_fields_discard_all(&core->fields);
    /* 4.5, 9.1: the page and the added tasks of another date go; a page past the last is 0. */
    wp_suggest_state_today(&core->suggest, core->today);
    if (core->suggest.page > 0) {
        const wp_suggest_item *list = NULL;
        size_t count = 0;
        e = wp_suggest_list(core->items.tasks, core->items.task_count, core->items.steps,
                            core->items.step_count, core->today, core->today_start,
                            core->suggest.added, core->suggest.added_count, store->arena, &list,
                            &count);
        if (e != WP_ERR_OK) {
            *ok = false;
            return e;
        }
        if (WP_SUGGESTED_PAGE * core->suggest.page >= count)
            core->suggest.page = 0;
    }
    wp_ui *ui = &core->ui;
    if (ui->task_open) {
        size_t t =
            wp_items_task(&core->items, (const uint8_t *)ui->task.text, strlen(ui->task.text));
        if (t == SIZE_MAX || !core->items.tasks[t].visible) {
            wp_views_close_task(ui);
            wp_fields_discard_task_view(&core->fields);
        }
    }
    if (ui->panel) {
        const wp_offers_offer *list = NULL;
        size_t count = 0;
        if (ui->view == WP_VIEW_DAY && wp_views_day_place(ui, ui->panel_day) >= 0) {
            e = ui_offers(core, &list, &count);
            if (e != WP_ERR_OK || store->exit != WP_OK) {
                *ok = false;
                return e;
            }
        }
        if (count == 0) {
            wp_views_close_panel(ui);
        }
    }
    if (ui->note_open) {
        e = ui_refresh_note(core, ok);
        if (!*ok)
            return e;
    }
    /* 0.7: the field of 6.5 goes when the question is not shown.  Only a
       dirty one can go, so only then is the question asked. */
    bool question = false;
    if (core->fields.minutes_spent.dirty) {
        e = wp_ui_question(core, &question);
        if (e != WP_ERR_OK || store->exit != WP_OK) {
            *ok = false;
            return e;
        }
    }
    /* 6.6: and the field of the task view when its task is not untimed today. */
    bool typed = false;
    if (core->fields.typed_minutes.dirty) {
        e = wp_ui_typed(core, &typed);
        if (e != WP_ERR_OK || store->exit != WP_OK) {
            *ok = false;
            return e;
        }
    }
    wp_fields_discard_gone(&core->fields, ui, &core->items, question, typed);
    wp_ui_add_sync(core);
    return WP_ERR_OK;
}

void wp_ui_add_sync(wp_core *core)
{
    if (!core->ui.add_open)
        wp_fields_discard_add(&core->fields);
}

/* The number in a number field's slot, or -1 when it has no value (0.7). */
static int ui_number(const wp_fields_slot *slot)
{
    char digits[5] = {0};
    int value = -1;
    if (slot == NULL)
        return -1;
    WP_ASSERT(slot->content.len <= 4);
    if (slot->content.len > 0)
        memcpy(digits, slot->content.data, slot->content.len);
    return wp_numfield_value(digits, &value) ? value : -1;
}

/* What "Save" does, with the action's result in *r. */
static wp_err ui_add_save(wp_core *core, wp_act_result *r)
{
    const wp_field title_field = {WP_FIELD_ADD_TITLE, {{0}}, 0};
    const wp_field length_field = {WP_FIELD_ADD_LENGTH, {{0}}, 0};
    const wp_fields_slot *slot = wp_fields_dirty(&core->fields, title_field);
    *r = (wp_act_result){0};
    if (slot == NULL)
        return WP_ERR_OK; /* an input that is not dirty is empty (0.7) */
    wp_buf clean;
    wp_buf_init(&clean);
    wp_err e = wp_title_clean(&clean, slot->content.data, slot->content.len);
    if (e == WP_ERR_OK && clean.len > 0) {
        int len = ui_number(wp_fields_dirty(&core->fields, length_field));
        const wp_act act = wp_ui_act(core);
        e = wp_actions_add_save(&act, &core->add, clean.data, clean.len,
                                len < 0      ? 0
                                : len > 1440 ? 1440
                                             : len,
                                r);
        if (r->edited && r->outcome == WP_EDITS_WRITTEN) {
            wp_views_close_add(&core->ui);
            wp_fields_discard_add(&core->fields);
        }
    }
    wp_buf_free(&clean);
    return e;
}

wp_err wp_ui_add_save(wp_core *core, bool *stopped)
{
    wp_act_result r;
    wp_err e = ui_add_save(core, &r);
    *stopped = r.edited && (r.outcome == WP_EDITS_BEHIND || r.outcome == WP_EDITS_REFUSED);
    return e;
}

wp_err wp_ui_commit(wp_core *core, wp_field field, bool *stopped)
{
    const wp_fields_slot *slot = wp_fields_dirty(&core->fields, field);
    *stopped = false;
    if (slot == NULL)
        return WP_ERR_OK;
    const uint8_t *text = slot->content.data;
    const size_t len = slot->content.len;
    const wp_ui *ui = &core->ui;
    int value = 0;
    if (wp_fields_number(field.kind)) {
        WP_ASSERT(field.kind != WP_FIELD_ADD_LENGTH);
        char digits[5] = {0};
        WP_ASSERT(len <= 4);
        if (len > 0)
            memcpy(digits, text, len);
        if (!wp_numfield_value(digits, &value)) {
            wp_fields_clean(&core->fields, field);
            return WP_ERR_OK;
        }
    }
    const wp_act act = wp_ui_act(core);
    wp_act_result r = {0};
    /* The task view's fields act on ui->task, not on field.item: closing a
       task view discards its fields, so a dirty one is always the open one's. */
    wp_err e = WP_ERR_OK;
    switch (field.kind) {
    case WP_FIELD_TITLE:
        e = wp_actions_set_title(&act, &ui->task, text, len, &r);
        break;
    case WP_FIELD_STEP_TITLE:
        e = wp_actions_rename_step(&act, &field.item, text, len, &r);
        break;
    case WP_FIELD_CREATE_TODO:
        e = wp_actions_create_task(&act, text, len, ui->day, -1, field.index, &r);
        break;
    case WP_FIELD_CREATE_TASK: {
        /* 0.7: the day shown in its place now (the caller showed it). */
        wp_date days[WP_DAYS_MAX] = {{0}};
        const size_t shown = wp_views_days(ui, days);
        const size_t place = (size_t)(field.index / WP_PART_COUNT);
        WP_ASSERT(place < shown);
        e = wp_actions_create_task(&act, text, len, days[place], field.index % WP_PART_COUNT, 0,
                                   &r);
        break;
    }
    case WP_FIELD_CREATE_STEP:
        e = wp_actions_create_step(&act, &ui->task, text, len, &r);
        break;
    case WP_FIELD_LENGTH:
        e = wp_actions_set_length(&act, &ui->task, value, &r);
        break;
    case WP_FIELD_BUDGET:
        e = wp_actions_change_budget(&act, field.index, value, &r);
        break;
    case WP_FIELD_MINUTES_SPENT: /* 6.5 "Save"; the caller tested the question */
        e = wp_actions_save_minutes(&act, value, &r);
        break;
    case WP_FIELD_TYPED_MINUTES: /* 6.6 "Save"; the caller tested its control */
        e = wp_actions_save_typed(&act, &ui->task, value, &r);
        break;
    case WP_FIELD_ADD_TITLE: /* Enter in it is "Save" (3.12) */
        e = ui_add_save(core, &r);
        break;
    case WP_FIELD_ADD_STEP: {
        /* 3.12: a draft step, no edit; the input is then empty again. */
        wp_buf clean;
        wp_buf_init(&clean);
        e = wp_title_clean(&clean, text, len);
        if (e == WP_ERR_OK && clean.len > 0)
            e = wp_addsheet_add_step(&core->add, clean.data, clean.len);
        wp_buf_free(&clean);
        break;
    }
    case WP_FIELD_ADD_LENGTH:
        WP_ASSERT(false);
    }
    *stopped = r.edited && (r.outcome == WP_EDITS_BEHIND || r.outcome == WP_EDITS_REFUSED);
    if (!*stopped && (e == WP_ERR_OK || r.edited))
        wp_fields_clean(&core->fields, field);
    return e;
}

wp_err wp_ui_action(wp_core *core, const wp_field *field, bool *go_on)
{
    wp_store *store = &core->store;
    wp_field dirty;
    *go_on = false;
    store->folder_error = false;
    if (wp_fields_existing_dirty(&core->fields, &dirty) &&
        !(field != NULL && wp_fields_equal(dirty, *field))) {
        bool stopped;
        wp_err e = wp_ui_commit(core, dirty, &stopped);
        bool ok = false;
        if (e == WP_ERR_OK)
            e = wp_ui_refresh(core, &ok);
        if (e != WP_ERR_OK || stopped || !ok)
            return e;
    }
    *go_on = store->exit == WP_OK;
    return WP_ERR_OK;
}

bool wp_ui_field_valid(const wp_field *field)
{
    if ((unsigned)field->kind > (unsigned)WP_FIELD_TYPED_MINUTES)
        return false;
    switch (field->kind) {
    case WP_FIELD_BUDGET:
        return field->index >= 0 && field->index < 7;
    case WP_FIELD_CREATE_TASK:
        return field->index >= 0 && field->index < WP_DAYS_MAX * WP_PART_COUNT;
    case WP_FIELD_CREATE_TODO:
        return field->index >= 0 && field->index < WP_PRIO_COUNT;
    case WP_FIELD_STEP_TITLE:
        return wp_api_values_step_id(&field->item);
    case WP_FIELD_TITLE:
    case WP_FIELD_LENGTH:
    case WP_FIELD_CREATE_STEP:
    case WP_FIELD_TYPED_MINUTES:
        return field->item.text[0] == '\0' || wp_api_values_task_id(&field->item);
    default:
        return true;
    }
}
