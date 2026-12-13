#include "folderchange.h"

#include <stdlib.h>
#include <string.h>

#include "files.h"
#include "logname.h"

static int folderchange_compare(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

/* True when `name` is one of the NUL-separated names in `added`. */
static bool folderchange_added(const wp_buf *added, const char *name)
{
    const size_t len = strlen(name) + 1;
    size_t at = 0;
    while (at < added->len) {
        const char *s = (const char *)added->data + at;
        const size_t n = strlen(s) + 1;
        if (n == len && memcmp(s, name, len) == 0)
            return true;
        at += n;
    }
    return false;
}

/* The name for a copy of `name` made now: `name` itself, or a .from- name. */
static wp_err folderchange_name(const char *name, int64_t now, const char *const *there,
                                size_t count, const wp_buf *added, bool different, wp_buf *out)
{
    wp_buf_clear(out);
    if (!different) {
        wp_err e = wp_buf_append_str(out, name);
        return e == WP_ERR_OK ? wp_buf_terminate(out) : e;
    }
    for (int64_t k = 0;; k++) {
        wp_buf_clear(out);
        wp_err e = wp_logname_copy(out, name, now, k);
        if (e == WP_ERR_OK)
            e = wp_buf_terminate(out);
        if (e != WP_ERR_OK)
            return e;
        const char *candidate = (const char *)out->data;
        if (!wp_files_contains(there, count, candidate) && !folderchange_added(added, candidate))
            return WP_ERR_OK;
    }
}

/* Step 2.  *failed true when a copy could not be written. */
static wp_err folderchange_copy(wp_store *store, const char *path, int64_t now,
                                const char *const *there, size_t there_count, bool *failed)
{
    const wp_folder *f = &store->host.folder;
    const char **names = NULL;
    size_t count = 0;
    bool ok = false;
    wp_err e =
        wp_files_list(f, (const char *)store->folder.data, store->arena, &ok, &names, &count);
    if (e != WP_ERR_OK || !ok)
        return e;
    const char **logs = wp_arena_alloc(store->arena, (count + 1) * sizeof *logs);
    if (logs == NULL)
        return WP_ERR_NO_MEMORY;
    size_t n = 0;
    for (size_t i = 0; i < count; i++) {
        if (wp_logname_is_log(names[i]))
            logs[n++] = names[i];
    }
    qsort(logs, n, sizeof *logs, folderchange_compare);

    wp_buf other, out, added;
    wp_buf_init(&other);
    wp_buf_init(&out);
    wp_buf_init(&added);
    for (size_t i = 0; i < n && e == WP_ERR_OK && !*failed; i++) {
        ok = false;
        e = wp_files_read_all(f, (const char *)store->folder.data, logs[i], &store->bytes, &ok);
        if (e != WP_ERR_OK || !ok)
            continue;
        bool skip = false;
        bool different = false;
        if (wp_files_contains(there, there_count, logs[i])) {
            bool read = false;
            e = wp_files_read_all(f, path, logs[i], &other, &read);
            if (e != WP_ERR_OK)
                break;
            skip = read && other.len == store->bytes.len &&
                   (other.len == 0 || memcmp(other.data, store->bytes.data, other.len) == 0);
            different = !skip;
        }
        if (skip)
            continue;
        e = folderchange_name(logs[i], now, there, there_count, &added, different, &out);
        if (e != WP_ERR_OK)
            break;
        /* Every name written is taken, a log's own name too: a later
           log's .from- name must not be one of them (3.10 step 2).  Noted
           before the write, so that out of memory leaves no copy of this
           log behind (a name noted and not written is the last one). */
        e = wp_buf_append(&added, out.data, out.len + 1);
        if (e != WP_ERR_OK)
            break;
        /* Step 2 flushes every copy, an empty one too (wp_files_append
           does not flush when it only creates). */
        const char *to = (const char *)out.data;
        if (!wp_files_append(f, path, to, store->bytes.data, store->bytes.len) ||
            (store->bytes.len == 0 && !f->flush(f->ctx, path, to)))
            *failed = true;
    }
    wp_buf_free(&other);
    wp_buf_free(&out);
    wp_buf_free(&added);
    return e;
}

/* Step 3. */
static wp_err folderchange_store(wp_store *store, const char *path)
{
    const wp_private *p = &store->host.private_storage;
    if (!p->put(p->ctx, WP_KEY_FOLDER, (const uint8_t *)path, strlen(path))) {
        store->folder_error = true;
        return WP_ERR_OK;
    }
    wp_err e = wp_cache_forget_positions(store->cache);
    if (e == WP_ERR_CACHE) {
        wp_cache_close(store->cache);
        store->cache = NULL;
        store->cache_serial++;
        if (!p->delete_cache(p->ctx)) {
            store->exit = WP_EXIT_NO_LOCAL_DATA; /* 1.9 */
            return WP_ERR_OK;
        }
    } else if (e != WP_ERR_OK) {
        return e;
    }
    store->exit = WP_RESTART;
    return WP_ERR_OK;
}

wp_err wp_folderchange_run(wp_store *store, const char *path, int64_t now)
{
    if (store->exit != WP_OK)
        return WP_ERR_OK;
    wp_err e = wp_store_ensure_cache(store); /* step 3 needs the cache (1.9) */
    if (e != WP_ERR_OK || store->exit != WP_OK)
        return e;
    if (strlen(path) == store->folder.len &&
        memcmp(path, store->folder.data, store->folder.len) == 0)
        return WP_ERR_OK;
    const wp_folder *f = &store->host.folder;
    const char **there = NULL;
    size_t there_count = 0;
    bool ok = false;
    e = wp_files_list(f, path, store->arena, &ok, &there, &there_count);
    if (e != WP_ERR_OK)
        return e;
    if (!ok || !f->can_write(f->ctx, path)) {
        store->folder_error = true;
        return WP_ERR_OK;
    }
    bool failed = false;
    e = folderchange_copy(store, path, now, there, there_count, &failed);
    if (e != WP_ERR_OK)
        return e;
    if (failed) {
        store->folder_error = true;
        return WP_ERR_OK;
    }
    return folderchange_store(store, path);
}
