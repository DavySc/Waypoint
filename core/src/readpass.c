#include "readpass.h"

#include <string.h>

#include "crc32.h"
#include "entries.h"
#include "files.h"
#include "line.h"
#include "logname.h"

static wp_err readpass_commit(wp_cache *cache, wp_err e)
{
    if (e != WP_ERR_OK) {
        wp_cache_rollback(cache);
        return e;
    }
    return wp_cache_commit(cache);
}

/* One transaction setting a log's position. */
static wp_err readpass_set(wp_cache *cache, const char *name, uint64_t pos, uint32_t head)
{
    wp_err e = wp_cache_begin(cache);
    if (e != WP_ERR_OK)
        return e;
    e = wp_cache_set_position(cache, name, pos, head);
    return readpass_commit(cache, e);
}

/* One log, already read into store->bytes.  *n is N while counting. */
static wp_err readpass_log(wp_store *store, const char *name, bool counting, int64_t *n)
{
    wp_cache *cache = store->cache;
    bool found = false;
    uint64_t pos = 0;
    uint32_t head = 0;
    wp_err e = wp_cache_position(cache, name, &found, &pos, &head);
    if (e != WP_ERR_OK)
        return e;
    if (!found) {
        pos = 0;
        head = 0;
    }
    const size_t size = store->bytes.len;
    if (pos > size || !wp_store_head_matches(store, name, store->bytes.data, (size_t)pos, head)) {
        pos = 0;
        head = 0;
        e = readpass_set(cache, name, 0, 0);
        if (e != WP_ERR_OK)
            return e;
    }
    const size_t from = (size_t)pos;
    size_t at = from;
    while (at < size) {
        const uint8_t *nl = memchr(store->bytes.data + at, '\n', size - at);
        if (nl == NULL)
            break;
        const size_t len = (size_t)(nl - (store->bytes.data + at)) + 1;
        const uint8_t *line = store->bytes.data + at;
        wp_arena_reset(store->arena);
        bool valid = false;
        wp_edit edit;
        e = wp_line_parse(line, len, store->arena, &valid, &edit);
        if (e != WP_ERR_OK)
            return e;
        head = wp_crc32_update(head, line, len);
        at += len;
        e = wp_cache_begin(cache);
        if (e != WP_ERR_OK)
            return e;
        if (valid)
            e = wp_entries_apply(cache, &edit);
        if (e == WP_ERR_OK && !valid && counting)
            e = wp_cache_set_damaged(cache, *n + 1);
        if (e == WP_ERR_OK)
            e = wp_cache_set_position(cache, name, at, head);
        e = readpass_commit(cache, e);
        if (e != WP_ERR_OK)
            return e;
        if (!valid && counting)
            (*n)++;
    }
    if (strcmp(name, store->own) == 0 && at > from)
        wp_store_own_seen(store, from, store->bytes.data + from, at - from);
    return WP_ERR_OK;
}

static wp_err readpass_run(wp_store *store, wp_arena *pass, bool *complete)
{
    const char *folder = (const char *)store->folder.data;
    const char **names = NULL;
    size_t count = 0;
    bool ok = false;
    wp_err e = wp_files_list(&store->host.folder, folder, pass, &ok, &names, &count);
    if (e != WP_ERR_OK)
        return e;
    if (!ok) {
        *complete = false;
        return WP_ERR_OK;
    }
    const char **logs = wp_arena_alloc(pass, (count + 1) * sizeof *logs);
    if (logs == NULL)
        return WP_ERR_NO_MEMORY;
    size_t log_count = 0;
    size_t copies = 0;
    for (size_t i = 0; i < count; i++) {
        if (wp_logname_is_log(names[i])) {
            logs[log_count++] = names[i];
            copies += strlen(names[i]) != WP_LOGNAME_OWN_LEN; /* 1.15: a copy */
        }
    }
    store->conflict_copies = copies;
    wp_logname_sort(logs, log_count, store->install_id);

    bool counting = false;
    int64_t n = 0;
    e = wp_cache_is_empty(store->cache, &counting);
    if (e != WP_ERR_OK)
        return e;
    if (counting) {
        e = wp_cache_damaged(store->cache, &n);
        if (e != WP_ERR_OK)
            return e;
        if (n != 0) {
            e = wp_cache_begin(store->cache);
            if (e != WP_ERR_OK)
                return e;
            e = readpass_commit(store->cache, wp_cache_set_damaged(store->cache, 0));
            if (e != WP_ERR_OK)
                return e;
            n = 0;
        }
    }

    for (size_t i = 0; i < log_count; i++) {
        e = wp_files_read_all(&store->host.folder, folder, logs[i], &store->bytes, &ok);
        if (e != WP_ERR_OK)
            return e;
        if (!ok) {
            if (strncmp(logs[i], store->install_id, 16) == 0) {
                *complete = false;
                return WP_ERR_OK;
            }
            continue;
        }
        if (store->fresh) {
            store->fresh = false;
            store->rebuilding = true;
        }
        e = readpass_log(store, logs[i], counting, &n);
        if (e != WP_ERR_OK)
            return e;
    }
    *complete = true;
    return WP_ERR_OK;
}

wp_err wp_readpass_logs(wp_store *store, bool *complete)
{
    wp_arena *pass = NULL;
    wp_err e = wp_arena_new(&pass);
    if (e != WP_ERR_OK)
        return e;
    bool done = false;
    e = readpass_run(store, pass, &done);
    wp_arena_free(pass);
    if (e == WP_ERR_OK)
        *complete = done;
    return e;
}

wp_err wp_readpass_apply_line(wp_store *store, const uint8_t *line, size_t len, bool *valid)
{
    wp_arena_reset(store->arena);
    bool ok = false;
    wp_edit edit;
    wp_err e = wp_line_parse(line, len, store->arena, &ok, &edit);
    if (e != WP_ERR_OK)
        return e;
    if (ok) {
        e = wp_cache_begin(store->cache);
        if (e != WP_ERR_OK)
            return e;
        e = readpass_commit(store->cache, wp_entries_apply(store->cache, &edit));
        if (e != WP_ERR_OK)
            return e;
    }
    *valid = ok;
    return WP_ERR_OK;
}
