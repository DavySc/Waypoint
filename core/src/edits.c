#include "edits.h"

#include "crc32.h"
#include "effective.h"
#include "entries.h"
#include "files.h"
#include "hlc.h"
#include "line.h"

/* 1.9: a cache failure met by an edit. */
static wp_edits_outcome edits_cache_failed(wp_store *store)
{
    if (store->in_last_step && store->rebuilding)
        store->exit = WP_EXIT_NO_LOCAL_DATA;
    else
        store->due = WP_DUE_REBUILD;
    return WP_EDITS_REBUILT;
}

/* Step 2: *caught on true when the own log is caught up; *length is then its length. */
static wp_err edits_caught_up(wp_store *store, bool *caught, size_t *own_length)
{
    const char *folder = (const char *)store->folder.data;
    *caught = false;
    bool found = false;
    uint64_t pos = 0;
    uint32_t head = 0;
    wp_err e = wp_cache_position(store->cache, store->own, &found, &pos, &head);
    if (e != WP_ERR_OK)
        return e;
    if (!found) {
        pos = 0;
        head = 0;
    }
    wp_arena_reset(store->arena);
    const char **names = NULL;
    size_t count = 0;
    bool ok = false;
    e = wp_files_list(&store->host.folder, folder, store->arena, &ok, &names, &count);
    if (e != WP_ERR_OK || !ok)
        return e;
    size_t length = 0;
    if (wp_files_contains(names, count, store->own)) {
        e = wp_files_read_all(&store->host.folder, folder, store->own, &store->bytes, &ok);
        if (e != WP_ERR_OK || !ok)
            return e;
        length = store->bytes.len;
    }
    if (pos == length && (pos == 0 || wp_store_head_matches(store, store->own, store->bytes.data,
                                                            (size_t)pos, head)))
        *caught = true;
    *own_length = length;
    return WP_ERR_OK;
}

/* Step 6: apply the parsed `edit` of `line` and advance the own log, one
   transaction. */
static wp_err edits_apply(wp_store *store, const wp_buf *line, bool valid, const wp_edit *edit)
{
    wp_cache *cache = store->cache;
    bool found = false;
    uint64_t pos = 0;
    uint32_t head = 0;
    wp_err e = wp_cache_position(cache, store->own, &found, &pos, &head);
    if (e != WP_ERR_OK)
        return e;
    if (!found) {
        pos = 0;
        head = 0;
    }
    e = wp_cache_begin(cache);
    if (e != WP_ERR_OK)
        return e;
    if (valid)
        e = wp_entries_apply(cache, edit);
    if (e == WP_ERR_OK)
        e = wp_cache_set_position(cache, store->own, pos + line->len,
                                  wp_crc32_update(head, line->data, line->len));
    if (e != WP_ERR_OK) {
        wp_cache_rollback(cache);
        return e;
    }
    return wp_cache_commit(cache);
}

static wp_err edits_run(wp_store *store, int64_t now, const wp_out_write *writes, size_t count,
                        bool *kept, wp_edits_outcome *outcome, wp_stamp *stamp)
{
    if (store->unavailable || store->exit != WP_OK) {
        *outcome = WP_EDITS_DISABLED;
        return WP_ERR_OK;
    }
    /* A rebuild that ran out of memory earlier is made first (1.9). */
    wp_err ensured = wp_store_ensure_cache(store);
    if (ensured != WP_ERR_OK)
        return ensured;
    if (store->unavailable || store->exit != WP_OK) {
        *outcome = WP_EDITS_DISABLED;
        return WP_ERR_OK;
    }
    /* Step 1. */
    size_t kept_count = 0;
    wp_arena_reset(store->arena);
    for (size_t i = 0; i < count; i++) {
        bool same = false;
        wp_err e = wp_effective_same(store->cache, writes[i].item, writes[i].item_len,
                                     writes[i].field, writes[i].field_len, writes[i].value,
                                     writes[i].value_len, store->arena, &same);
        if (e != WP_ERR_OK)
            return e;
        kept[i] = !same;
        if (!same)
            kept_count++;
    }
    if (kept_count == 0) {
        *outcome = WP_EDITS_DROPPED;
        return WP_ERR_OK;
    }
    /* Step 2. */
    bool caught = false;
    size_t length = 0;
    wp_err e = edits_caught_up(store, &caught, &length);
    if (e != WP_ERR_OK)
        return e;
    if (!caught) {
        store->due = WP_DUE_CATCH_UP;
        *outcome = WP_EDITS_BEHIND;
        return WP_ERR_OK;
    }
    /* Step 3. */
    int64_t big_l = 0, big_c = 0;
    e = wp_entries_newest(store->cache, &big_l, &big_c);
    if (e != WP_ERR_OK)
        return e;
    wp_stamp next;
    if (!wp_hlc_next(big_l, big_c, now, store->install_id, &next)) {
        *outcome = WP_EDITS_REFUSED;
        return WP_ERR_OK;
    }
    /* Step 4. */
    wp_out_write *use = wp_arena_alloc(store->arena, count * sizeof *use);
    if (use == NULL)
        return WP_ERR_NO_MEMORY;
    size_t n = 0;
    for (size_t i = 0; i < count; i++)
        if (kept[i])
            use[n++] = writes[i];
    wp_buf line;
    wp_buf_init(&line);
    e = wp_line_build(&line, &next, use, n);
    if (e != WP_ERR_OK) {
        wp_buf_free(&line);
        return e;
    }
    /* Everything that can fail for lack of memory is made before the line
       reaches the log (step 6 then has the line's edit ready). */
    bool valid = false;
    wp_edit edit;
    e = wp_line_parse(line.data, line.len, store->arena, &valid, &edit);
    if (e != WP_ERR_OK) {
        wp_buf_free(&line);
        return e;
    }
    /* Step 5. */
    if (!wp_files_append(&store->host.folder, (const char *)store->folder.data, store->own,
                         line.data, line.len)) {
        wp_buf_free(&line);
        store->unavailable = true;
        *outcome = WP_EDITS_FAILED;
        return WP_ERR_OK;
    }
    wp_store_own_seen(store, length, line.data, line.len);
    /* Step 6. */
    e = edits_apply(store, &line, valid, &edit);
    wp_buf_free(&line);
    if (e == WP_ERR_NO_MEMORY) {
        /* The line is in the log: the next read applies it. */
        store->due = WP_DUE_CATCH_UP;
        return e;
    }
    if (e != WP_ERR_OK) {
        *outcome = edits_cache_failed(store);
        return WP_ERR_OK;
    }
    *stamp = next;
    *outcome = WP_EDITS_WRITTEN;
    return WP_ERR_OK;
}

wp_err wp_edits_make(wp_store *store, int64_t now, const wp_out_write *writes, size_t count,
                     bool *kept, wp_edits_outcome *outcome, wp_stamp *stamp)
{
    wp_edits_outcome o = WP_EDITS_WRITTEN;
    wp_err e = edits_run(store, now, writes, count, kept, &o, stamp);
    if (e == WP_ERR_OK) {
        *outcome = o;
        return WP_ERR_OK;
    }
    if (e == WP_ERR_NO_MEMORY)
        return e;
    *outcome = edits_cache_failed(store);
    return WP_ERR_OK;
}
