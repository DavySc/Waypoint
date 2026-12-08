#include <stddef.h>

#include "core.h"
#include "folderchange.h"
#include "hlc.h"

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
    c->store.faults = wp_open_faults;
    wp_open_faults = (wp_cache_faults){0, 0};
    wp_err e = wp_store_open(&c->store, host);
    status = api_status(&c->store, e);
    if (status != WP_OK) {
        wp_open_faults = c->store.faults;
        wp_close(c);
        return status;
    }
    *core = c;
    return WP_OK;
}

void wp_close(wp_core *core)
{
    if (!core)
        return;
    wp_arena *self = core->self;
    wp_store_close(&core->store);
    wp_arena_free(self);
}

wp_status wp_folder_changed(wp_core *core)
{
    wp_store *store = &core->store;
    if (store->exit != WP_OK)
        return store->exit;
    wp_arena_reset(store->arena);
    return api_status(store, wp_store_folder_changed(store));
}

wp_status wp_thirty_seconds_passed(wp_core *core)
{
    wp_store *store = &core->store;
    if (store->exit != WP_OK)
        return store->exit;
    wp_arena_reset(store->arena);
    return api_status(store, wp_store_thirty_seconds(store));
}

wp_status wp_change_folder_tapped(wp_core *core)
{
    wp_store *store = &core->store;
    if (store->exit != WP_OK)
        return store->exit;
    wp_arena_reset(store->arena);
    store->folder_error = false;
    return api_status(store, wp_store_after_action(store));
}

wp_status wp_change_folder(wp_core *core, const char *folder)
{
    wp_store *store = &core->store;
    if (store->exit != WP_OK)
        return store->exit;
    if (!folder)
        return WP_INVALID_ARGUMENT;
    wp_arena_reset(store->arena);
    store->folder_error = false;
    wp_err e = wp_folderchange_run(store, folder,
                                   wp_hlc_now(store->host.clock.now_ms(store->host.clock.ctx)));
    if (e == WP_ERR_OK)
        e = wp_store_after_action(store);
    return api_status(store, e);
}
