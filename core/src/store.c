#include "store.h"

#include <string.h>

#include "files.h"
#include "hlc.h"
#include "id.h"
#include "logname.h"
#include "readpass.h"

static wp_err store_pass(wp_store *store);

/* The value of a key, all of it (the interface never cuts).  *ok false
   when the storage cannot be read. */
static wp_err store_get(const wp_private *p, const char *key, wp_buf *out, bool *ok)
{
    wp_buf_clear(out);
    wp_err e = wp_buf_reserve(out, 64);
    for (;;) {
        if (e != WP_ERR_OK)
            return e;
        size_t len = 0;
        if (p->get(p->ctx, key, out->data, out->cap, &len)) {
            out->len = len;
            *ok = true;
            return WP_ERR_OK;
        }
        if (len <= out->cap) {
            *ok = false;
            return WP_ERR_OK;
        }
        e = wp_buf_reserve(out, len);
    }
}

/* 1.9: delete the cache and make an empty one.  A failure there ends the
   app (store->exit). */
static wp_err store_new_cache(wp_store *store)
{
    const wp_private *p = &store->host.private_storage;
    wp_cache_close(store->cache);
    store->cache = NULL;
    if (!p->delete_cache(p->ctx)) {
        store->exit = WP_EXIT_NO_LOCAL_DATA;
        return WP_ERR_OK;
    }
    wp_err e = wp_cache_create(p->cache_path, store->install_id, &store->faults, &store->cache);
    if (e == WP_ERR_CACHE) {
        store->exit = WP_EXIT_NO_LOCAL_DATA;
        return WP_ERR_OK;
    }
    if (e == WP_ERR_OK)
        store->fresh = true;
    return e;
}

/* 1.12 step 2, 1.9: what an action leaves to run once it has ended. */
static wp_err store_run_due(wp_store *store)
{
    const wp_store_due due = store->due;
    store->due = WP_DUE_NONE;
    if (store->exit != WP_OK)
        return WP_ERR_OK;
    if (due == WP_DUE_CATCH_UP) {
        const char *folder = (const char *)store->folder.data;
        if (!wp_files_repair(&store->host.folder, folder, store->own)) {
            store->unavailable = true;
            return WP_ERR_OK;
        }
        return store_pass(store);
    }
    if (due == WP_DUE_REBUILD) {
        wp_err e = store_new_cache(store);
        if (e != WP_ERR_OK || store->exit != WP_OK)
            return e;
        return store_pass(store);
    }
    return WP_ERR_OK;
}

static wp_err store_pass(wp_store *store)
{
    bool complete = false;
    const int64_t now = wp_hlc_now(store->host.clock.now_ms(store->host.clock.ctx));
    store->rebuilding = false;
    wp_err e = wp_readpass_logs(store, &complete);
    if (e == WP_ERR_CACHE) {
        if (store->rebuilding) {
            store->exit = WP_EXIT_NO_LOCAL_DATA;
            return WP_ERR_OK;
        }
        e = store_new_cache(store);
        if (e != WP_ERR_OK || store->exit != WP_OK || store->unavailable)
            return e;
        return store_pass(store);
    }
    if (e != WP_ERR_OK)
        return e;
    if (!complete) {
        store->unavailable = true;
        return WP_ERR_OK;
    }
    store->unavailable = false;
    store->in_last_step = true;
    if (store->last_step != NULL)
        store->last_step(store->last_step_ctx, now);
    store->in_last_step = false;
    if (store->exit == WP_OK)
        return store_run_due(store);
    return WP_ERR_OK;
}

/* The steps of 1.8 from "create the default folder" on (also 1.10's attempt). */
static wp_err store_attempt(wp_store *store)
{
    const wp_folder *f = &store->host.folder;
    const char *folder = (const char *)store->folder.data;
    if (strcmp(folder, store->host.private_storage.default_folder) == 0 &&
        !f->create(f->ctx, folder)) {
        store->unavailable = true;
        return WP_ERR_OK;
    }
    if (!wp_files_repair(f, folder, store->own)) {
        store->unavailable = true;
        return WP_ERR_OK;
    }
    return store_pass(store);
}

/* 10.1, 1.2: the install id and the folder.  store->exit is set when the
   private storage fails. */
static wp_err store_identity(wp_store *store, wp_buf *value)
{
    const wp_private *p = &store->host.private_storage;
    bool ok = false;
    wp_err e = store_get(p, WP_KEY_INSTALL_ID, value, &ok);
    if (e != WP_ERR_OK)
        return e;
    if (!ok) {
        store->exit = WP_EXIT_NO_LOCAL_DATA;
        return WP_ERR_OK;
    }
    const bool have_id = wp_id_is_hex16(value->data, value->len);
    if (have_id) {
        memcpy(store->install_id, value->data, 16);
    } else {
        uint8_t raw[8];
        store->host.random.bytes(store->host.random.ctx, raw, sizeof raw);
        wp_id_generate_install(raw, store->install_id);
        if (!p->put(p->ctx, WP_KEY_INSTALL_ID, (const uint8_t *)store->install_id, 16)) {
            store->exit = WP_EXIT_NO_LOCAL_DATA;
            return WP_ERR_OK;
        }
    }
    wp_logname_own(store->install_id, store->own);
    if (have_id) {
        e = store_get(p, WP_KEY_FOLDER, value, &ok);
        if (e != WP_ERR_OK)
            return e;
        if (!ok) {
            store->exit = WP_EXIT_NO_LOCAL_DATA;
            return WP_ERR_OK;
        }
    }
    if (!have_id || value->len == 0 || memchr(value->data, 0, value->len) != NULL) {
        wp_buf_clear(value);
        e = wp_buf_append_str(value, p->default_folder);
        if (e != WP_ERR_OK)
            return e;
        if (!p->put(p->ctx, WP_KEY_FOLDER, value->data, value->len)) {
            store->exit = WP_EXIT_NO_LOCAL_DATA;
            return WP_ERR_OK;
        }
    }
    e = wp_buf_append(&store->folder, value->data, value->len);
    return e != WP_ERR_OK ? e : wp_buf_terminate(&store->folder);
}

wp_err wp_store_open(wp_store *store, const wp_host *host)
{
    wp_buf value;
    wp_buf_init(&value);
    wp_buf_init(&store->folder);
    wp_buf_init(&store->bytes);
    store->host = *host;
    const wp_private *p = &store->host.private_storage;
    wp_err e = wp_arena_new(&store->arena);
    if (e != WP_ERR_OK)
        goto done;
    if (!p->take_lock(p->ctx)) {
        store->exit = WP_EXIT_ALREADY_RUNNING;
        goto done;
    }
    e = store_identity(store, &value);
    if (e != WP_ERR_OK || store->exit != WP_OK)
        goto done;
    bool usable = false;
    e = wp_cache_open(p->cache_path, store->install_id, &store->faults, &usable, &store->cache);
    if (e != WP_ERR_OK)
        goto done;
    if (!usable) {
        e = store_new_cache(store);
        if (e != WP_ERR_OK || store->exit != WP_OK)
            goto done;
    }
    e = store_attempt(store);
done:
    wp_buf_free(&value);
    return e;
}

void wp_store_close(wp_store *store)
{
    wp_cache_close(store->cache);
    store->cache = NULL;
    wp_buf_free(&store->folder);
    wp_buf_free(&store->bytes);
    wp_arena_free(store->arena);
    store->arena = NULL;
}

wp_err wp_store_read_pass(wp_store *store)
{
    return store->exit == WP_OK ? store_pass(store) : WP_ERR_OK;
}

wp_err wp_store_folder_changed(wp_store *store)
{
    return store->exit == WP_OK && !store->unavailable ? store_pass(store) : WP_ERR_OK;
}

wp_err wp_store_thirty_seconds(wp_store *store)
{
    if (store->exit != WP_OK)
        return WP_ERR_OK;
    return store->unavailable ? store_attempt(store) : store_pass(store);
}

wp_err wp_store_after_action(wp_store *store)
{
    return store->in_last_step ? WP_ERR_OK : store_run_due(store);
}
