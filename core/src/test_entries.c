/* core/src/test_entries.c: the entry points of waypoint_test.h that layers
   2, 4 and 6 need for section 1 (WO-2.14). */
#include <string.h>

#include "waypoint_test.h"

#include "core.h"
#include "edits.h"
#include "effective.h"
#include "entries.h"
#include "fmt.h"
#include "hlc.h"
#include "json_write.h"
#include "labels.h"
#include "readpass.h"

/* The status of an entry point that ended with `e` (1.9, 3.10). */
static wp_status test_status(const wp_store *store, wp_err e)
{
    if (store->exit != WP_OK)
        return store->exit;
    if (e == WP_ERR_NO_MEMORY)
        return WP_NO_MEMORY;
    return WP_OK;
}

/* Every entry point that works on the store starts here: the arena is
   reset; the app has ended when this is not WP_OK. */
static wp_status test_begin(wp_store *store)
{
    if (store->exit != WP_OK)
        return store->exit;
    wp_err e = wp_store_ensure_cache(store); /* a rebuild that ran out of memory (1.9) */
    if (e != WP_ERR_OK || store->exit != WP_OK)
        return test_status(store, e);
    wp_arena_reset(store->arena);
    return WP_OK;
}

/* A NUL-terminated copy of `bytes` in the store's arena; NULL when out of memory. */
static const char *test_cstr(wp_store *store, const uint8_t *bytes, size_t len)
{
    char *out = wp_arena_alloc(store->arena, len + 1);
    if (out == NULL)
        return NULL;
    if (len > 0)
        memcpy(out, bytes, len);
    out[len] = '\0';
    return out;
}

static wp_status test_item_field(const char *item, const char *field)
{
    return item == NULL || field == NULL ? WP_INVALID_ARGUMENT : WP_OK;
}

wp_status wp_test_apply_line(wp_core *core, const uint8_t *line, size_t len, bool *valid)
{
    wp_store *store = &core->store;
    wp_status status = test_begin(store);
    if (status != WP_OK)
        return status;
    if (len == 0 || line[len - 1] != '\n' || memchr(line, '\n', len - 1) != NULL) {
        *valid = false;
        return WP_OK;
    }
    wp_err e = wp_readpass_apply_line(store, line, len, valid);
    if (e == WP_ERR_CACHE) {
        store->due = WP_DUE_REBUILD;
        e = wp_store_after_action(store);
    }
    return test_status(store, e);
}

wp_status wp_test_entry(wp_core *core, const char *item, const char *field, bool *found, int64_t *l,
                        int64_t *c, char d[17], const uint8_t **value, size_t *value_len)
{
    wp_store *store = &core->store;
    wp_status status = test_begin(store);
    if (status == WP_OK)
        status = test_item_field(item, field);
    if (status != WP_OK)
        return status;
    wp_stamp stamp = {0};
    wp_err e =
        wp_entries_get(store->cache, (const uint8_t *)item, strlen(item), (const uint8_t *)field,
                       strlen(field), store->arena, found, &stamp, value, value_len);
    if (e == WP_ERR_CACHE) {
        /* 1.9: the cache is remade; what was asked is not answered. */
        *found = false;
        store->due = WP_DUE_REBUILD;
        e = wp_store_after_action(store);
    } else if (e == WP_ERR_OK && *found) {
        *l = stamp.l;
        *c = stamp.c;
        memcpy(d, stamp.d, sizeof stamp.d);
    }
    return test_status(store, e);
}

wp_status wp_test_next_stamp(wp_core *core, bool *refused, int64_t *l, int64_t *c)
{
    wp_store *store = &core->store;
    wp_status status = test_begin(store);
    if (status != WP_OK)
        return status;
    int64_t big_l = 0, big_c = 0;
    wp_err e = wp_entries_newest(store->cache, &big_l, &big_c);
    if (e != WP_ERR_OK)
        return test_status(store, e);
    wp_stamp stamp;
    const int64_t now = wp_hlc_now(store->host.clock.now_ms(store->host.clock.ctx));
    *refused = !wp_hlc_next(big_l, big_c, now, store->install_id, &stamp);
    if (!*refused) {
        *l = stamp.l;
        *c = stamp.c;
    }
    return WP_OK;
}

void wp_test_fail_cache(wp_core *core, size_t good, size_t failing)
{
    wp_cache_faults f = {.good = good, .failing = failing};
    if (core)
        core->store.faults = f;
    else
        wp_open_faults = f;
}

void wp_test_cache_faults_left(const wp_core *core, size_t *good, size_t *failing)
{
    const wp_cache_faults *f = core ? &core->store.faults : &wp_open_faults;
    *good = f->good;
    *failing = f->failing;
}

wp_status wp_test_clone(const wp_core *core, const wp_host *host, wp_core **copy)
{
    wp_arena *arena = NULL;
    wp_core *c = NULL;
    wp_status status = WP_NO_MEMORY;
    *copy = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        return WP_NO_MEMORY;
    c = wp_arena_alloc(arena, sizeof *c);
    if (c == NULL)
        goto done;
    *c = (struct wp_core){.self = arena};
    c->store = core->store;
    c->store.keep = NULL;
    c->store.cache = NULL;
    c->store.arena = NULL;
    /* The buffers are the copy's own; the scratch one starts empty (MEM-7). */
    wp_buf_init(&c->store.folder);
    wp_buf_init(&c->store.bytes);
    wp_items_init(&c->items); /* the copy loads its own snapshot */
    c->ui = core->ui;
    c->today = core->today;
    wp_undo_init(&c->undo, core->today);
    if (wp_undo_copy(&core->undo, &c->undo) != WP_ERR_OK ||
        wp_fields_copy(&c->fields, &core->fields) != WP_ERR_OK ||
        wp_arena_new(&c->act) != WP_ERR_OK || wp_arena_new(&c->shown) != WP_ERR_OK)
        goto done;
    if (wp_store_copy_host(&c->store, host) != WP_ERR_OK ||
        wp_arena_new(&c->store.arena) != WP_ERR_OK ||
        wp_buf_append(&c->store.folder, core->store.folder.data, core->store.folder.len) !=
            WP_ERR_OK ||
        wp_buf_terminate(&c->store.folder) != WP_ERR_OK)
        goto done;
    wp_err e = wp_cache_copy(core->store.cache, host->private_storage.cache_path, &c->store.faults,
                             &c->store.cache);
    if (e != WP_ERR_OK) {
        status = e == WP_ERR_NO_MEMORY ? WP_NO_MEMORY : WP_EXIT_NO_LOCAL_DATA;
        goto done;
    }
    *copy = c;
    return WP_OK;
done:
    if (c != NULL) {
        wp_fields_free(&c->fields);
        wp_items_free(&c->items);
        wp_undo_free(&c->undo);
        wp_arena_free(c->act);
        wp_arena_free(c->shown);
        wp_store_close(&c->store);
    }
    wp_arena_free(arena);
    return status;
}

/* The state of wp_test_each_entry across the callbacks of wp_entries_each:
   item and field need their NULs, which the cache's bytes do not have. */
typedef struct each_state {
    void (*each)(void *arg, const char *item, const char *field, int64_t l, int64_t c,
                 const char d[17], const uint8_t *value, size_t value_len);
    void *arg;
    wp_buf text; /* "item\0field\0" */
    bool no_memory;
} each_state;

static void each_entry(void *arg, const uint8_t *item, size_t item_len, const uint8_t *field,
                       size_t field_len, const wp_stamp *stamp, const uint8_t *value,
                       size_t value_len)
{
    each_state *st = arg;
    if (st->no_memory)
        return;
    wp_buf_clear(&st->text);
    if (wp_buf_append(&st->text, item, item_len) != WP_ERR_OK ||
        wp_buf_append_byte(&st->text, 0) != WP_ERR_OK ||
        wp_buf_append(&st->text, field, field_len) != WP_ERR_OK ||
        wp_buf_append_byte(&st->text, 0) != WP_ERR_OK) {
        st->no_memory = true;
        return;
    }
    const char *text = (const char *)st->text.data;
    st->each(st->arg, text, text + item_len + 1, stamp->l, stamp->c, stamp->d, value, value_len);
}

wp_status wp_test_each_entry(wp_core *core,
                             void (*each)(void *arg, const char *item, const char *field, int64_t l,
                                          int64_t c, const char d[17], const uint8_t *value,
                                          size_t value_len),
                             void *arg)
{
    wp_store *store = &core->store;
    wp_status status = test_begin(store);
    if (status != WP_OK)
        return status;
    each_state st = {.each = each, .arg = arg};
    wp_buf_init(&st.text);
    wp_err e = wp_entries_each(store->cache, each_entry, &st);
    wp_buf_free(&st.text);
    if (e == WP_ERR_OK && st.no_memory)
        e = WP_ERR_NO_MEMORY;
    return test_status(store, e);
}

wp_status wp_test_newest_lc(wp_core *core, int64_t *l, int64_t *c)
{
    wp_store *store = &core->store;
    wp_status status = test_begin(store);
    if (status != WP_OK)
        return status;
    return test_status(store, wp_entries_newest(store->cache, l, c));
}

wp_status wp_test_value(wp_core *core, const char *item, const char *field, const char **json)
{
    wp_store *store = &core->store;
    wp_status status = test_begin(store);
    if (status == WP_OK)
        status = test_item_field(item, field);
    if (status != WP_OK)
        return status;
    const uint8_t *value = NULL;
    size_t value_len = 0;
    wp_err e =
        wp_effective_value(store->cache, (const uint8_t *)item, strlen(item),
                           (const uint8_t *)field, strlen(field), store->arena, &value, &value_len);
    if (e == WP_ERR_OK) {
        *json = value == NULL ? NULL : test_cstr(store, value, value_len);
        if (value != NULL && *json == NULL)
            e = WP_ERR_NO_MEMORY;
    }
    return test_status(store, e);
}

wp_status wp_test_read_cache_file(const char *cache_path, bool *exists, uint64_t *generation,
                                  void (*each_log)(void *arg, const char *name, uint64_t pos,
                                                   uint32_t head),
                                  void *arg)
{
    wp_err e = wp_cache_peek(cache_path, exists, generation, each_log, arg);
    return e == WP_ERR_NO_MEMORY ? WP_NO_MEMORY : WP_OK;
}

/* One write of wp_test_edit while its value is being written: offsets into
   the value buffer, which can grow (MEM-1). */
typedef struct edit_write {
    size_t item, field; /* STRING nodes of the doc */
    size_t value_off, value_len;
} edit_write;

static const char *edit_outcome_name(wp_edits_outcome outcome)
{
    static const char *const names[] = {"written", "dropped", "refused", "disabled",
                                        "behind",  "failed",  "rebuilt"};
    return names[outcome];
}

/* writes_json parsed into `writes` (count of them), values written into `values`.
   *valid false when it is not an array of [string, string, value] arrays. */
static wp_err edit_read(const wp_json_doc *doc, wp_arena *arena, wp_buf *values,
                        edit_write **writes, size_t *count, bool *valid)
{
    const wp_json_node *root = &doc->nodes[0];
    *valid = false;
    if (root->kind != WP_JSON_ARRAY || root->count == 0)
        return WP_ERR_OK;
    *writes = wp_arena_alloc(arena, root->count * sizeof **writes);
    if (*writes == NULL)
        return WP_ERR_NO_MEMORY;
    size_t n = 0;
    for (size_t i = root->first; i != WP_JSON_NONE; i = doc->nodes[i].next) {
        const wp_json_node *w = &doc->nodes[i];
        if (w->kind != WP_JSON_ARRAY || w->count != 3)
            return WP_ERR_OK;
        const size_t item = w->first, field = doc->nodes[item].next, value = doc->nodes[field].next;
        if (doc->nodes[item].kind != WP_JSON_STRING || doc->nodes[field].kind != WP_JSON_STRING)
            return WP_ERR_OK;
        const size_t start = values->len;
        wp_err e = wp_json_write_node(values, doc, value);
        if (e != WP_ERR_OK)
            return e;
        (*writes)[n++] = (edit_write){item, field, start, values->len - start};
    }
    *count = n;
    *valid = true;
    return WP_ERR_OK;
}

wp_status wp_test_edit(wp_core *core, const char *writes_json, const char **outcome)
{
    wp_store *store = &core->store;
    wp_status status = test_begin(store);
    if (status == WP_OK && writes_json == NULL)
        status = WP_INVALID_ARGUMENT;
    if (status != WP_OK)
        return status;
    wp_arena *arena = NULL;
    wp_buf values;
    wp_buf_init(&values);
    wp_json_doc doc;
    edit_write *writes = NULL;
    size_t count = 0;
    bool valid = false;
    wp_edits_outcome result = WP_EDITS_DROPPED;
    wp_err e = wp_arena_new(&arena);
    if (e != WP_ERR_OK)
        goto done;
    e = wp_json_parse((const uint8_t *)writes_json, strlen(writes_json), arena, &valid, &doc);
    if (e != WP_ERR_OK || !valid) {
        valid = false;
        goto done;
    }
    e = edit_read(&doc, arena, &values, &writes, &count, &valid);
    if (e != WP_ERR_OK || !valid)
        goto done;
    wp_out_write *out = wp_arena_alloc(arena, count * sizeof *out);
    bool *kept = wp_arena_alloc(arena, count * sizeof *kept);
    wp_stamp stamp;
    if (out == NULL || kept == NULL) {
        e = WP_ERR_NO_MEMORY;
        goto done;
    }
    for (size_t i = 0; i < count; i++) {
        const wp_json_node *item = &doc.nodes[writes[i].item];
        const wp_json_node *field = &doc.nodes[writes[i].field];
        out[i] = (wp_out_write){doc.strings + item->text.off,      item->text.len,
                                doc.strings + field->text.off,     field->text.len,
                                values.data + writes[i].value_off, writes[i].value_len};
    }
    e = wp_edits_make(store, wp_hlc_now(store->host.clock.now_ms(store->host.clock.ctx)), out,
                      count, kept, &result, &stamp);
    if (e == WP_ERR_OK)
        e = wp_store_after_action(store);
done:
    wp_buf_free(&values);
    wp_arena_free(arena);
    if (e == WP_ERR_OK && !valid)
        return WP_INVALID_ARGUMENT;
    if (e == WP_ERR_OK)
        *outcome = edit_outcome_name(result); /* also when the edit ended the app */
    return test_status(store, e);
}

wp_status wp_test_store_shown(wp_core *core, bool *unavailable, const char **damaged_lines,
                              const char **clock_warning, const char **folder_error)
{
    wp_store *store = &core->store;
    wp_status status = test_begin(store);
    if (status != WP_OK)
        return status;
    *unavailable = store->unavailable;
    *damaged_lines = NULL;
    *clock_warning = NULL;
    *folder_error = store->folder_error ? WP_LABEL_FOLDER_ERROR : NULL;
    int64_t n = 0, big_l = 0, big_c = 0;
    wp_err e = wp_cache_damaged(store->cache, &n);
    if (e == WP_ERR_OK && n >= 1) {
        wp_buf text;
        wp_buf_init(&text);
        e = wp_fmt_damaged(&text, n);
        if (e == WP_ERR_OK) {
            *damaged_lines = test_cstr(store, text.data, text.len);
            if (*damaged_lines == NULL)
                e = WP_ERR_NO_MEMORY;
        }
        wp_buf_free(&text);
    }
    if (e == WP_ERR_OK)
        e = wp_entries_newest(store->cache, &big_l, &big_c);
    if (e == WP_ERR_OK &&
        wp_hlc_clock_wrong(big_l, wp_hlc_now(store->host.clock.now_ms(store->host.clock.ctx))))
        *clock_warning = WP_LABEL_CLOCK_WRONG;
    return test_status(store, e);
}
