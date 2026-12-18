#include <stddef.h>
#include <string.h>

#include "core.h"
#include "day.h"
#include "folderchange.h"
#include "hlc.h"
#include "input.h"
#include "ui.h"

const char *wp_exit_message(wp_status status)
{
    return status == WP_EXIT_NO_LOCAL_DATA ? "Cannot open local data" : NULL;
}

/* The status of an entry point that ended with `e`. */
static wp_status api_status(const wp_store *store, wp_err e)
{
    if (store->exit != WP_OK)
        return store->exit;
    return e == WP_ERR_NO_MEMORY ? WP_NO_MEMORY : WP_OK;
}

/* Cache faults for the next wp_open (wp_test_fail_cache with no core);
   after a wp_open that made no core, what it left unused. */
wp_cache_faults wp_open_faults;

wp_status wp_open(const wp_host *host, wp_core **core)
{
    wp_arena *arena = NULL;
    wp_core *c = NULL;
    wp_status status = WP_OK;
    *core = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        return WP_NO_MEMORY;
    c = wp_arena_alloc(arena, sizeof *c);
    if (!c) {
        wp_arena_free(arena);
        return WP_NO_MEMORY;
    }
    *c = (struct wp_core){.self = arena};
    wp_items_init(&c->items);
    wp_fields_init(&c->fields);
    wp_folds_init(&c->folds); /* 10.1: every card folded */
    wp_addsheet_init(&c->add);
    c->store.faults = wp_open_faults;
    wp_open_faults = (wp_cache_faults){0, 0};
    /* 6.3 is the last step of every read pass, the startup's included. */
    c->store.last_step = wp_ui_last_step;
    c->store.last_step_ctx = c;
    wp_err e = wp_arena_new(&c->pass);
    if (e == WP_ERR_OK)
        e = wp_store_open(&c->store, host);
    status = api_status(&c->store, e);
    if (status == WP_OK &&
        (wp_arena_new(&c->act) != WP_ERR_OK || wp_arena_new(&c->shown) != WP_ERR_OK))
        status = WP_NO_MEMORY;
    if (status != WP_OK) {
        wp_open_faults = c->store.faults;
        wp_close(c);
        return status;
    }
    int year, month, day;
    c->store.host.clock.local_date(c->store.host.clock.ctx, &year, &month, &day);
    c->today = wp_day_today(year, month, day);
    c->today_replaced = wp_day_replaced(year);
    c->today_start = wp_hlc_now(c->store.host.clock.today_start_ms(c->store.host.clock.ctx));
    wp_undo_init(&c->undo, c->today);
    wp_suggest_state_init(&c->suggest, c->today); /* 4.5 */
    wp_views_init(&c->ui, c->today);              /* 10.1 */
    /* 6.5: the snooze is read here, so that showing the screen calls no host.  Out of memory
       leaves it for the first need (wp_ui_timer_now, wp_screen_now). */
    (void)wp_timer_snooze_load(&c->snooze, &c->store.host.private_storage, c->store.arena);
    *core = c;
    return WP_OK;
}

void wp_close(wp_core *core)
{
    if (!core)
        return;
    wp_arena *self = core->self;
    wp_fields_free(&core->fields);
    wp_folds_free(&core->folds);
    wp_addsheet_free(&core->add);
    wp_items_free(&core->items);
    wp_buf_free(&core->exported);
    wp_undo_free(&core->undo);
    wp_suggest_state_free(&core->suggest);
    wp_arena_free(core->act);
    wp_arena_free(core->pass);
    wp_arena_free(core->shown);
    wp_store_close(&core->store);
    wp_arena_free(self);
}

/* The status after a read pass or an action that ended with `e` (0.1). */
static wp_status api_finish(wp_core *core, wp_err e)
{
    bool ok; /* nothing follows the refresh */
    wp_err r = wp_ui_refresh(core, &ok);
    return wp_ui_status(core, e != WP_ERR_OK ? e : r);
}

wp_status wp_folder_changed(wp_core *core)
{
    bool go;
    wp_status status = wp_ui_begin(core, &go);
    if (!go)
        return status;
    return api_finish(core, wp_store_folder_changed(&core->store));
}

wp_status wp_thirty_seconds_passed(wp_core *core)
{
    bool go;
    wp_status status = wp_ui_begin(core, &go);
    if (!go)
        return status;
    return api_finish(core, wp_store_thirty_seconds(&core->store));
}

/* 1.15: not a user action (no wp_ui_action: nothing is committed); "Folder unavailable" mode
   is left to 1.12 (edits.c makes no edit in it). */
wp_status wp_set_device_name(wp_core *core, const char *name)
{
    wp_store *store = &core->store;
    if (store->exit != WP_OK)
        return store->exit;
    if (!name)
        return WP_INVALID_ARGUMENT;
    bool go;
    wp_status status = wp_ui_begin(core, &go);
    if (!go)
        return status;
    wp_buf text;
    wp_buf_init(&text);
    wp_err e = wp_input_clean(&text, (const uint8_t *)name, strlen(name)); /* 0.3 */
    if (e == WP_ERR_OK) {
        const wp_act a = wp_ui_act(core);
        wp_act_result result;
        e = wp_actions_device_name(&a, text.data, text.len, &result);
    }
    wp_buf_free(&text);
    return api_finish(core, e);
}

wp_status wp_change_folder_tapped(wp_core *core)
{
    bool go_on;
    wp_status status = wp_ui_begin(core, &go_on);
    if (!go_on)
        return status;
    wp_err e = wp_ui_action(core, NULL, &go_on);
    if (e != WP_ERR_OK || !go_on)
        return wp_ui_status(core, e);
    return api_finish(core, WP_ERR_OK);
}

wp_status wp_change_folder(wp_core *core, const char *folder)
{
    wp_store *store = &core->store;
    if (store->exit != WP_OK)
        return store->exit;
    if (!folder)
        return WP_INVALID_ARGUMENT;
    bool go_on;
    wp_status status = wp_ui_begin(core, &go_on);
    if (!go_on)
        return status;
    wp_err e = wp_ui_action(core, NULL, &go_on);
    if (e != WP_ERR_OK || !go_on)
        return wp_ui_status(core, e);
    if (core->ui.view != WP_VIEW_SETTINGS) /* 10.2: the control is in Settings */
        return api_finish(core, WP_ERR_OK);
    e = wp_folderchange_run(store, folder, wp_ui_act(core).now);
    if (e == WP_ERR_OK)
        e = wp_store_after_action(store);
    return api_finish(core, e);
}
