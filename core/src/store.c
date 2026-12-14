#include "store.h"

#include "crc32.h"

#include <string.h>

#include "files.h"
#include "hlc.h"
#include "id.h"
#include "logname.h"
#include "readpass.h"

static wp_err store_pass(wp_store *store);

wp_err wp_store_private_get(const wp_private *p, const char *key, wp_buf *out, bool *ok)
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
    store->cache_serial++;
    if (!p->delete_cache(p->ctx)) {
        store->exit = WP_EXIT_NO_LOCAL_DATA;
        return WP_ERR_OK;
    }
    wp_err e = wp_cache_create(p->cache_path, store->install_id, &store->faults, &store->cache);
    store->cache_serial++;
    if (e == WP_ERR_NO_MEMORY) {
        /* No cache now: the next action makes it (wp_store_ensure_cache). */
        store->cache = NULL;
        store->cache_serial++;
        store->due = WP_DUE_REBUILD;
        return e;
    }
    if (e == WP_ERR_CACHE) {
        store->exit = WP_EXIT_NO_LOCAL_DATA;
        return WP_ERR_OK;
    }
    store->fresh = true; /* wp_cache_create answers only OK, NO_MEMORY and CACHE */
    return WP_ERR_OK;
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
        /* 1.9, 1.10: in the mode the next attempt's read pass is the rebuild. */
        if (e != WP_ERR_OK || store->exit != WP_OK || store->unavailable)
            return e;
        return store_pass(store);
    }
    return WP_ERR_OK;
}

wp_err wp_store_ensure_cache(wp_store *store)
{
    if (store->cache != NULL || store->exit != WP_OK)
        return WP_ERR_OK;
    store->due = WP_DUE_REBUILD;
    return store_run_due(store);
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
    store->last_step_no_memory = false;
    if (store->last_step != NULL)
        store->last_step(store->last_step_ctx, now);
    store->in_last_step = false;
    const bool no_memory = store->last_step_no_memory;
    store->last_step_no_memory = false;
    e = store->exit == WP_OK ? store_run_due(store) : WP_ERR_OK;
    return no_memory ? WP_ERR_NO_MEMORY : e;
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
    wp_err e = wp_store_private_get(p, WP_KEY_INSTALL_ID, value, &ok);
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
        e = wp_store_private_get(p, WP_KEY_FOLDER, value, &ok);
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

/* A copy of `s` in the store's own arena; NULL when s is NULL or memory is out. */
static const char *store_keep_str(wp_store *store, const char *s)
{
    if (s == NULL)
        return NULL;
    const size_t len = strlen(s) + 1;
    char *copy = wp_arena_alloc(store->keep, len);
    if (copy != NULL)
        memcpy(copy, s, len);
    return copy;
}

wp_err wp_store_copy_host(wp_store *store, const wp_host *host)
{
    store->host = *host;
    wp_err e = wp_arena_new(&store->keep);
    if (e != WP_ERR_OK)
        return e;
    wp_private *p = &store->host.private_storage;
    p->default_folder = store_keep_str(store, host->private_storage.default_folder);
    p->cache_path = store_keep_str(store, host->private_storage.cache_path);
    if ((p->default_folder == NULL && host->private_storage.default_folder != NULL) ||
        (p->cache_path == NULL && host->private_storage.cache_path != NULL))
        return WP_ERR_NO_MEMORY;
    return WP_ERR_OK;
}

wp_err wp_store_open(wp_store *store, const wp_host *host)
{
    wp_buf value;
    wp_buf_init(&value);
    wp_buf_init(&store->folder);
    wp_buf_init(&store->bytes);
    wp_buf_init(&store->own_known);
    const wp_private *p = &store->host.private_storage;
    wp_err e = wp_store_copy_host(store, host);
    if (e == WP_ERR_OK)
        e = wp_arena_new(&store->arena);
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
    store->cache_serial++;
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

bool wp_store_head_matches(wp_store *store, const char *name, const uint8_t *bytes, size_t pos,
                           uint32_t head)
{
    const bool own = strcmp(name, store->own) == 0;
    wp_buf *known = &store->own_known;
    /* The bytes known are the log's first `pos`: their CRC is own_known_head (spec 1.7). */
    if (own && known->len == pos && (pos == 0 || memcmp(known->data, bytes, pos) == 0))
        return store->own_known_head == head;
    if (wp_crc32(bytes, pos) != head)
        return false;
    if (own) {
        wp_buf_clear(known);
        const bool kept = wp_buf_append(known, bytes, pos) == WP_ERR_OK;
        if (!kept)
            wp_buf_clear(known);
        store->own_known_head = kept ? head : 0;
    }
    return true;
}

void wp_store_own_seen(wp_store *store, size_t from, const uint8_t *bytes, size_t len)
{
    wp_buf *known = &store->own_known;
    if (known->len != from || wp_buf_append(known, bytes, len) != WP_ERR_OK) {
        wp_buf_clear(known);
        store->own_known_head = 0;
        return;
    }
    store->own_known_head = wp_crc32_update(store->own_known_head, bytes, len);
}

void wp_store_close(wp_store *store)
{
    wp_cache_close(store->cache);
    store->cache = NULL;
    store->cache_serial++;
    wp_buf_free(&store->folder);
    wp_buf_free(&store->bytes);
    wp_buf_free(&store->own_known);
    wp_arena_free(store->arena);
    store->arena = NULL;
    wp_arena_free(store->keep);
    store->keep = NULL;
}

wp_err wp_store_read_pass(wp_store *store)
{
    wp_err e = wp_store_ensure_cache(store);
    if (e != WP_ERR_OK || store->exit != WP_OK)
        return e;
    return store_pass(store);
}

wp_err wp_store_folder_changed(wp_store *store)
{
    if (store->exit != WP_OK || store->unavailable)
        return WP_ERR_OK;
    wp_err e = wp_store_ensure_cache(store);
    if (e != WP_ERR_OK || store->exit != WP_OK)
        return e;
    return store_pass(store);
}

wp_err wp_store_thirty_seconds(wp_store *store)
{
    wp_err e = wp_store_ensure_cache(store);
    if (e != WP_ERR_OK || store->exit != WP_OK)
        return e;
    return store->unavailable ? store_attempt(store) : store_pass(store);
}

wp_err wp_store_after_action(wp_store *store)
{
    return store->in_last_step ? WP_ERR_OK : store_run_due(store);
}

wp_store_token wp_store_token_now(const wp_store *store)
{
    wp_store_token t = {store->cache_serial, store->cache ? wp_cache_commits(store->cache) : 0};
    return t;
}

bool wp_store_token_equal(wp_store_token a, wp_store_token b)
{
    return a.serial == b.serial && a.commits == b.commits;
}
