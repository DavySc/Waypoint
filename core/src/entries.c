#include "entries.h"

#include <sqlite3.h>
#include <string.h>

#include "buf.h"
#include "stamp.h"

enum { WP_ENTRIES_D_LEN = 16 };

static const uint8_t WP_ENTRIES_EMPTY[1] = {0};

static wp_err rc_err(int rc)
{
    return rc == SQLITE_NOMEM ? WP_ERR_NO_MEMORY : WP_ERR_CACHE;
}

static wp_err prepare(wp_cache *cache, const char *sql, sqlite3_stmt **st)
{
    int rc = sqlite3_prepare_v2(wp_cache_db(cache), sql, -1, st, NULL);
    return rc == SQLITE_OK ? WP_ERR_OK : rc_err(rc);
}

/* A blob bound with its length; never SQL NULL, also when empty. */
static int bind_bytes(sqlite3_stmt *st, int index, const uint8_t *p, size_t len)
{
    return sqlite3_bind_blob64(st, index, p != NULL ? p : WP_ENTRIES_EMPTY, len, SQLITE_STATIC);
}

/* The bytes of a blob column, never NULL. */
static const uint8_t *column_bytes(sqlite3_stmt *st, int col, size_t *len)
{
    int n = sqlite3_column_bytes(st, col);
    const void *p = n > 0 ? sqlite3_column_blob(st, col) : NULL;
    *len = n > 0 ? (size_t)n : 0;
    return p != NULL ? (const uint8_t *)p : WP_ENTRIES_EMPTY;
}

static bool in_range(int64_t v)
{
    return v >= 0 && v < WP_INT_LIMIT;
}

/* The stamp of columns col, col + 1, col + 2 (l, c, d); WP_ERR_CACHE when
   the file breaks the schema's promises (MEM-4). */
static wp_err column_stamp(sqlite3_stmt *st, int col, wp_stamp *stamp)
{
    int64_t l = sqlite3_column_int64(st, col);
    int64_t c = sqlite3_column_int64(st, col + 1);
    const unsigned char *d = sqlite3_column_text(st, col + 2);
    int n = sqlite3_column_bytes(st, col + 2);
    if (!in_range(l) || !in_range(c) || d == NULL || n != WP_ENTRIES_D_LEN)
        return WP_ERR_CACHE;
    stamp->l = l;
    stamp->c = c;
    memcpy(stamp->d, d, WP_ENTRIES_D_LEN);
    stamp->d[WP_ENTRIES_D_LEN] = '\0';
    return WP_ERR_OK;
}

static wp_err step_done(sqlite3_stmt *st)
{
    int rc = sqlite3_step(st);
    return rc == SQLITE_DONE ? WP_ERR_OK : rc_err(rc);
}

static wp_err bind_key(sqlite3_stmt *st, const uint8_t *item, size_t item_len, const uint8_t *field,
                       size_t field_len)
{
    int rc = bind_bytes(st, 1, item, item_len);
    if (rc == SQLITE_OK)
        rc = bind_bytes(st, 2, field, field_len);
    return rc == SQLITE_OK ? WP_ERR_OK : rc_err(rc);
}

/* Whether (stamp, value) beats what the cache holds for the key; *store
   says so, and *exists whether the cache holds anything. */
static wp_err wins(sqlite3_stmt *sel, const uint8_t *item, size_t item_len, const uint8_t *field,
                   size_t field_len, const wp_stamp *stamp, const uint8_t *value, size_t value_len,
                   bool *store)
{
    wp_err err = bind_key(sel, item, item_len, field, field_len);
    if (err != WP_ERR_OK)
        return err;
    int rc = sqlite3_step(sel);
    if (rc == SQLITE_DONE) {
        *store = true;
    } else if (rc == SQLITE_ROW) {
        wp_stamp old;
        err = column_stamp(sel, 0, &old);
        if (err == WP_ERR_OK) {
            size_t old_len;
            const uint8_t *old_value = column_bytes(sel, 3, &old_len);
            *store = wp_stamp_entry_cmp(stamp, value, value_len, &old, old_value, old_len) > 0;
        }
    } else {
        err = rc_err(rc);
    }
    sqlite3_reset(sel);
    sqlite3_clear_bindings(sel);
    return err;
}

static wp_err store(sqlite3_stmt *put, const uint8_t *item, size_t item_len, const uint8_t *field,
                    size_t field_len, const wp_stamp *stamp, const uint8_t *value, size_t value_len)
{
    wp_err err = bind_key(put, item, item_len, field, field_len);
    if (err == WP_ERR_OK) {
        int rc = sqlite3_bind_int64(put, 3, stamp->l);
        if (rc == SQLITE_OK)
            rc = sqlite3_bind_int64(put, 4, stamp->c);
        if (rc == SQLITE_OK)
            rc = sqlite3_bind_text(put, 5, stamp->d, WP_ENTRIES_D_LEN, SQLITE_STATIC);
        if (rc == SQLITE_OK)
            rc = bind_bytes(put, 6, value, value_len);
        err = rc == SQLITE_OK ? WP_ERR_OK : rc_err(rc);
    }
    if (err == WP_ERR_OK)
        err = step_done(put);
    sqlite3_reset(put);
    sqlite3_clear_bindings(put);
    return err;
}

wp_err wp_entries_apply(wp_cache *cache, const wp_edit *edit)
{
    sqlite3_stmt *sel = NULL;
    sqlite3_stmt *put = NULL;
    wp_err err =
        prepare(cache, "SELECT l, c, d, value FROM entries WHERE item = ?1 AND field = ?2", &sel);
    if (err == WP_ERR_OK)
        err = prepare(cache,
                      "INSERT OR REPLACE INTO entries(item, field, l, c, d, value) "
                      "VALUES(?1, ?2, ?3, ?4, ?5, ?6)",
                      &put);
    for (size_t i = 0; err == WP_ERR_OK && i < edit->write_count; i++) {
        const wp_write *w = &edit->writes[i];
        const wp_json_node *item = &edit->doc.nodes[w->item];
        const wp_json_node *field = &edit->doc.nodes[w->field];
        const wp_json_node *value = &edit->doc.nodes[w->value];
        const uint8_t *ip = edit->doc.strings + item->text.off;
        const uint8_t *fp = edit->doc.strings + field->text.off;
        const uint8_t *vp = edit->doc.input + value->raw.off;
        bool newer = false;
        err = wins(sel, ip, item->text.len, fp, field->text.len, &edit->stamp, vp, value->raw.len,
                   &newer);
        if (err == WP_ERR_OK && newer) {
            wp_cache_note(cache, ip, item->text.len);
            err = store(put, ip, item->text.len, fp, field->text.len, &edit->stamp, vp,
                        value->raw.len);
        }
    }
    sqlite3_finalize(sel);
    sqlite3_finalize(put);
    return err;
}

wp_err wp_entries_get(wp_cache *cache, const uint8_t *item, size_t item_len, const uint8_t *field,
                      size_t field_len, wp_arena *arena, bool *found, wp_stamp *stamp,
                      const uint8_t **value, size_t *value_len)
{
    sqlite3_stmt *st = NULL;
    wp_err err =
        prepare(cache, "SELECT l, c, d, value FROM entries WHERE item = ?1 AND field = ?2", &st);
    if (err == WP_ERR_OK)
        err = bind_key(st, item, item_len, field, field_len);
    if (err != WP_ERR_OK) {
        sqlite3_finalize(st);
        return err;
    }
    int rc = sqlite3_step(st);
    if (rc == SQLITE_DONE) {
        *found = false;
    } else if (rc == SQLITE_ROW) {
        wp_stamp s;
        err = column_stamp(st, 0, &s);
        size_t len = 0;
        const uint8_t *bytes = column_bytes(st, 3, &len);
        uint8_t *copy = NULL;
        if (err == WP_ERR_OK) {
            copy = wp_arena_alloc(arena, len);
            if (copy == NULL)
                err = WP_ERR_NO_MEMORY;
        }
        if (err == WP_ERR_OK) {
            if (len > 0)
                memcpy(copy, bytes, len);
            *stamp = s;
            *value = copy;
            *value_len = len;
            *found = true;
        }
    } else {
        err = rc_err(rc);
    }
    sqlite3_finalize(st);
    return err;
}

wp_err wp_entries_newest(wp_cache *cache, int64_t *l, int64_t *c)
{
    sqlite3_stmt *st = NULL;
    wp_err err = prepare(cache, "SELECT l, c FROM entries ORDER BY l DESC, c DESC LIMIT 1", &st);
    if (err != WP_ERR_OK)
        return err;
    int rc = sqlite3_step(st);
    if (rc == SQLITE_DONE) {
        *l = 0;
        *c = 0;
    } else if (rc == SQLITE_ROW) {
        int64_t nl = sqlite3_column_int64(st, 0);
        int64_t nc = sqlite3_column_int64(st, 1);
        if (in_range(nl) && in_range(nc)) {
            *l = nl;
            *c = nc;
        } else {
            err = WP_ERR_CACHE;
        }
    } else {
        err = rc_err(rc);
    }
    sqlite3_finalize(st);
    return err;
}

wp_err wp_entries_devices(wp_cache *cache, const char own[17], wp_buf *out)
{
    sqlite3_stmt *st = NULL;
    wp_err err = prepare(cache, "SELECT d, max(l) FROM entries GROUP BY d ORDER BY 2 DESC, 1", &st);
    while (err == WP_ERR_OK) {
        int rc = sqlite3_step(st);
        if (rc == SQLITE_DONE)
            break;
        if (rc != SQLITE_ROW) {
            err = rc_err(rc);
            break;
        }
        const unsigned char *d = sqlite3_column_text(st, 0);
        const int n = sqlite3_column_bytes(st, 0);
        wp_entries_device row;
        memset(&row, 0, sizeof row);
        row.last = sqlite3_column_int64(st, 1);
        if (d == NULL || n != WP_ENTRIES_D_LEN || !in_range(row.last)) {
            err = WP_ERR_CACHE;
            break;
        }
        if (memcmp(d, own, WP_ENTRIES_D_LEN) == 0)
            continue; /* this device */
        memcpy(row.d, d, WP_ENTRIES_D_LEN);
        err = wp_buf_append(out, &row, sizeof row);
    }
    sqlite3_finalize(st);
    return err;
}

static wp_err each_row(wp_cache *cache, const uint8_t *only, size_t only_len,
                       void (*each)(void *arg, const uint8_t *item, size_t item_len,
                                    const uint8_t *field, size_t field_len, const wp_stamp *stamp,
                                    const uint8_t *value, size_t value_len),
                       void *arg)
{
    sqlite3_stmt *st = NULL;
    wp_err err = prepare(cache,
                         only != NULL ? "SELECT item, field, l, c, d, value FROM entries "
                                        "WHERE item = ?1"
                                      : "SELECT item, field, l, c, d, value FROM entries",
                         &st);
    if (err == WP_ERR_OK && only != NULL) {
        int rc = bind_bytes(st, 1, only, only_len);
        err = rc == SQLITE_OK ? WP_ERR_OK : rc_err(rc);
    }
    while (err == WP_ERR_OK) {
        int rc = sqlite3_step(st);
        if (rc == SQLITE_DONE)
            break;
        if (rc != SQLITE_ROW) {
            err = rc_err(rc);
            break;
        }
        wp_stamp s;
        err = column_stamp(st, 2, &s);
        if (err != WP_ERR_OK)
            break;
        size_t item_len, field_len, value_len;
        const uint8_t *item = column_bytes(st, 0, &item_len);
        const uint8_t *field = column_bytes(st, 1, &field_len);
        const uint8_t *value = column_bytes(st, 5, &value_len);
        each(arg, item, item_len, field, field_len, &s, value, value_len);
    }
    sqlite3_finalize(st);
    return err;
}

wp_err wp_entries_each(wp_cache *cache,
                       void (*each)(void *arg, const uint8_t *item, size_t item_len,
                                    const uint8_t *field, size_t field_len, const wp_stamp *stamp,
                                    const uint8_t *value, size_t value_len),
                       void *arg)
{
    return each_row(cache, NULL, 0, each, arg);
}

wp_err wp_entries_of_item(wp_cache *cache, const uint8_t *item, size_t item_len,
                          void (*each)(void *arg, const uint8_t *item, size_t item_len,
                                       const uint8_t *field, size_t field_len,
                                       const wp_stamp *stamp, const uint8_t *value,
                                       size_t value_len),
                          void *arg)
{
    return each_row(cache, item, item_len, each, arg);
}
