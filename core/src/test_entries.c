/* core/src/test_entries.c: the entry points of waypoint_test.h that layers
   2, 4 and 6 need for section 1 (WO-2.14). */
#include <string.h>

#include "waypoint_test.h"

#include "api_values.h"
#include "core.h"
#include "edits.h"
#include "effective.h"
#include "entries.h"
#include "fmt.h"
#include "hlc.h"
#include "id.h"
#include "input.h"
#include "json_write.h"
#include "labels.h"
#include "offers.h"
#include "ownrun.h"
#include "readpass.h"
#include "ui.h"
#include "values.h"

/* The status of an entry point that ended with `e` (1.9, 3.10). */
static wp_status test_status(const wp_store *store, wp_err e)
{
    if (store->exit != WP_OK)
        return store->exit;
    if (e == WP_ERR_NO_MEMORY)
        return WP_NO_MEMORY;
    return WP_OK;
}

/* The status of an entry point whose read ended with `e`.  1.9: after WP_ERR_CACHE the cache is
   remade and what was asked is not answered (the caller has set its outputs to "none"). */
static wp_status test_read_status(wp_store *store, wp_err e)
{
    if (e == WP_ERR_CACHE) {
        store->due = WP_DUE_REBUILD;
        e = wp_store_after_action(store);
    }
    return test_status(store, e);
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
    return test_read_status(store, e);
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
    if (e == WP_ERR_CACHE)
        *found = false;
    else if (e == WP_ERR_OK && *found) {
        *l = stamp.l;
        *c = stamp.c;
        memcpy(d, stamp.d, sizeof stamp.d);
    }
    return test_read_status(store, e);
}

wp_status wp_test_next_stamp(wp_core *core, bool *refused, int64_t *l, int64_t *c)
{
    wp_store *store = &core->store;
    wp_status status = test_begin(store);
    if (status != WP_OK)
        return status;
    int64_t big_l = 0, big_c = 0;
    *refused = false;
    *l = 0;
    *c = 0;
    wp_err e = wp_entries_newest(store->cache, &big_l, &big_c);
    if (e != WP_ERR_OK)
        return test_read_status(store, e);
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
    wp_buf_init(&c->store.own_known); /* the copy learns its own log afresh */
    c->store.own_known_head = 0;
    wp_items_init(&c->items); /* the copy loads its own snapshot */
    c->ui = core->ui;
    c->snooze = core->snooze;
    c->store.last_step_ctx = c; /* 6.3 on the copy */
    c->today = core->today;
    c->today_start = core->today_start;
    c->today_replaced = core->today_replaced;
    wp_undo_init(&c->undo, core->today);
    wp_suggest_state_init(&c->suggest, core->today);
    wp_addsheet_init(&c->add);
    if (wp_addsheet_copy(&c->add, &core->add) != WP_ERR_OK)
        goto done;
    if (wp_undo_copy(&core->undo, &c->undo) != WP_ERR_OK ||
        wp_suggest_state_copy(&core->suggest, &c->suggest) != WP_ERR_OK ||
        wp_fields_copy(&c->fields, &core->fields) != WP_ERR_OK ||
        wp_arena_new(&c->act) != WP_ERR_OK || wp_arena_new(&c->shown) != WP_ERR_OK ||
        wp_arena_new(&c->pass) != WP_ERR_OK)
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
        wp_addsheet_free(&c->add);
        wp_items_free(&c->items);
        wp_undo_free(&c->undo);
        wp_suggest_state_free(&c->suggest);
        wp_arena_free(c->act);
        wp_arena_free(c->pass);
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
    return test_read_status(store, e);
}

wp_status wp_test_newest_lc(wp_core *core, int64_t *l, int64_t *c)
{
    wp_store *store = &core->store;
    wp_status status = test_begin(store);
    if (status != WP_OK)
        return status;
    *l = 0;
    *c = 0;
    return test_read_status(store, wp_entries_newest(store->cache, l, c));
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
    *json = NULL;
    wp_err e =
        wp_effective_value(store->cache, (const uint8_t *)item, strlen(item),
                           (const uint8_t *)field, strlen(field), store->arena, &value, &value_len);
    if (e == WP_ERR_OK) {
        *json = value == NULL ? NULL : test_cstr(store, value, value_len);
        if (value != NULL && *json == NULL)
            e = WP_ERR_NO_MEMORY;
    }
    return test_read_status(store, e);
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
    if (e == WP_ERR_CACHE) {
        *damaged_lines = NULL;
        *clock_warning = NULL;
    }
    return test_read_status(store, e);
}

/* ---- M4: the day, the offers, undo on offer, any user action (WO-4.08) ------------------------ */

/* The start of an entry point that reads the snapshot: wp_ui_begin, then wp_ui_items.  *go false:
   return the status at once. */
static wp_status test_ui_start(wp_core *core, bool *go)
{
    wp_status status = wp_ui_begin(core, go);
    if (!*go)
        return status;
    wp_err e = wp_ui_items(core, go);
    return *go ? WP_OK : wp_ui_status(core, e);
}

wp_status wp_test_day(wp_core *core, wp_day day, int64_t *free_minutes, const char **line,
                      bool *amber)
{
    wp_store *store = &core->store;
    wp_date date = {0};
    if (store->exit != WP_OK)
        return store->exit;
    if (!wp_api_values_day(&day, &date))
        return WP_INVALID_ARGUMENT;
    bool go;
    wp_status status = test_ui_start(core, &go);
    if (!go)
        return status;
    const int64_t free_min =
        wp_offers_free(core->items.tasks, core->items.task_count, core->items.budget, date);
    wp_buf text;
    wp_buf_init(&text);
    bool is_amber = false;
    wp_err e = wp_fit_day_line(&text, free_min, &is_amber);
    const char *copy = e == WP_ERR_OK ? test_cstr(store, text.data, text.len) : NULL;
    wp_buf_free(&text);
    if (e == WP_ERR_OK && copy == NULL)
        e = WP_ERR_NO_MEMORY;
    if (e == WP_ERR_OK) {
        *free_minutes = free_min;
        *line = copy;
        *amber = is_amber;
    }
    return wp_ui_status(core, e);
}

/* The 1.9 answer to a cache error: the cache is remade; what was asked is not answered. */
static wp_err test_cache_error(wp_store *store)
{
    store->due = WP_DUE_REBUILD;
    return wp_store_after_action(store);
}

wp_status wp_test_offers(wp_core *core, wp_day day, void (*each)(void *arg, wp_id task, bool blue),
                         void *arg)
{
    wp_store *store = &core->store;
    wp_date date = {0};
    if (store->exit != WP_OK)
        return store->exit;
    if (!wp_api_values_day(&day, &date))
        return WP_INVALID_ARGUMENT;
    bool go;
    wp_status status = test_ui_start(core, &go);
    if (!go)
        return status;
    bool running = false;
    const uint8_t *run_task = NULL;
    size_t run_len = 0;
    int64_t start = 0;
    const wp_offers_offer *list = NULL;
    size_t count = 0;
    const wp_items *it = &core->items;
    wp_err e = wp_ownrun_get(store, store->arena, &running, &run_task, &run_len, &start);
    if (e == WP_ERR_CACHE)
        return wp_ui_status(core, test_cache_error(store));
    if (e == WP_ERR_OK)
        e = wp_offers_list(it->tasks, it->task_count, it->budget, date, core->today,
                           running ? run_task : NULL, run_len, store->arena, &list, &count);
    for (size_t i = 0; e == WP_ERR_OK && i < count; i++)
        each(arg, it->tasks[list[i].task].id, list[i].blue);
    return wp_ui_status(core, e);
}

wp_status wp_test_undo_offered(wp_core *core, wp_id task, wp_undo_field field, bool *offered)
{
    wp_store *store = &core->store;
    if (store->exit != WP_OK)
        return store->exit;
    if ((unsigned)field > (unsigned)WP_UNDO_SEGMENT ||
        !(field == WP_UNDO_SEGMENT ? wp_api_values_segment_id(&task)
                                   : wp_api_values_task_id(&task)))
        return WP_INVALID_ARGUMENT;
    bool go;
    wp_status status = test_ui_start(core, &go);
    if (!go)
        return status;
    bool on_offer = false;
    wp_err e = wp_undo_offered(&core->undo, store->cache, &task, field, store->arena, &on_offer);
    if (e == WP_ERR_CACHE)
        e = test_cache_error(store);
    else if (e == WP_ERR_OK)
        *offered = on_offer;
    return wp_ui_status(core, e);
}

/* What the arguments of a user action are (harness/sim/adapter.py Host). */
typedef enum ua_kind {
    UA_TASK,
    UA_STEP,
    UA_STEP_OR_NULL,
    UA_DAY,
    UA_DAY_OR_NULL,
    UA_TEXT,
    UA_INT,  /* |v| < 2^53 */
    UA_PART, /* 0..3 */
    UA_PART_OR_NULL,
    UA_PRIO,       /* 0..3 */
    UA_START,      /* 0..1439, or null */
    UA_WEEKDAY,    /* 0..6 */
    UA_ICON,       /* an icon name */
    UA_UNDO_FIELD, /* "place", "len", "deleted" */
    UA_MINUTES,    /* 0..1440 */
    UA_INT_OR_NULL /* the value of a number field, or none */
} ua_kind;

typedef enum ua_name {
    UA_CREATE_TASK,
    UA_SET_TITLE,
    UA_SET_ICON,
    UA_SET_PRIORITY,
    UA_SET_LENGTH,
    UA_TICK,
    UA_UNTICK,
    UA_DELETE,
    UA_PUT_ON_TODO,
    UA_PUT_ON_DAY,
    UA_SET_START,
    UA_CHANGE_BUDGET,
    UA_CREATE_STEP,
    UA_RENAME_STEP,
    UA_TICK_STEP,
    UA_UNTICK_STEP,
    UA_DELETE_STEP,
    UA_MOVE_STEP,
    UA_MOVE,
    UA_UNDO,
    UA_USE_USUAL,
    UA_KEEP_LENGTH,
    UA_START_TIMER,
    UA_STOP_TIMER,
    UA_STILL_WORKING,
    UA_STOP_NOW,
    UA_SAVE_MINUTES
} ua_name;

#define UA_MAX_ARGS 3

typedef struct ua_sig {
    const char *name;
    ua_name which;
    size_t count;
    ua_kind kinds[UA_MAX_ARGS];
} ua_sig;

static const ua_sig ua_sigs[] = {
    {"create_task", UA_CREATE_TASK, 3, {UA_TEXT, UA_DAY_OR_NULL, UA_PART_OR_NULL}},
    {"set_title", UA_SET_TITLE, 2, {UA_TASK, UA_TEXT}},
    {"set_icon", UA_SET_ICON, 2, {UA_TASK, UA_ICON}},
    {"set_priority", UA_SET_PRIORITY, 2, {UA_TASK, UA_PRIO}},
    {"set_length", UA_SET_LENGTH, 2, {UA_TASK, UA_INT}},
    {"tick", UA_TICK, 1, {UA_TASK}},
    {"untick", UA_UNTICK, 1, {UA_TASK}},
    {"delete", UA_DELETE, 1, {UA_TASK}},
    {"put_on_todo", UA_PUT_ON_TODO, 1, {UA_TASK}},
    {"put_on_day", UA_PUT_ON_DAY, 3, {UA_TASK, UA_DAY, UA_PART}},
    {"set_start", UA_SET_START, 2, {UA_TASK, UA_START}},
    {"change_budget", UA_CHANGE_BUDGET, 2, {UA_WEEKDAY, UA_INT}},
    {"create_step", UA_CREATE_STEP, 2, {UA_TASK, UA_TEXT}},
    {"rename_step", UA_RENAME_STEP, 2, {UA_STEP, UA_TEXT}},
    {"tick_step", UA_TICK_STEP, 1, {UA_STEP}},
    {"untick_step", UA_UNTICK_STEP, 1, {UA_STEP}},
    {"delete_step", UA_DELETE_STEP, 1, {UA_STEP}},
    {"move_step", UA_MOVE_STEP, 2, {UA_STEP, UA_STEP_OR_NULL}},
    {"move", UA_MOVE, 2, {UA_TASK, UA_DAY}},
    {"undo", UA_UNDO, 2, {UA_TASK, UA_UNDO_FIELD}},
    {"use_usual", UA_USE_USUAL, 2, {UA_TASK, UA_MINUTES}},
    {"keep_length", UA_KEEP_LENGTH, 2, {UA_TASK, UA_MINUTES}},
    {"start_timer", UA_START_TIMER, 1, {UA_TASK}},
    {"stop_timer", UA_STOP_TIMER, 0, {UA_TASK}},
    {"still_working", UA_STILL_WORKING, 0, {UA_TASK}},
    {"stop_now", UA_STOP_NOW, 0, {UA_TASK}},
    {"save_minutes", UA_SAVE_MINUTES, 1, {UA_INT_OR_NULL}},
};

/* One argument as the rules take it. */
typedef struct ua_arg {
    bool null;
    wp_id id;
    wp_date day;
    int64_t n; /* a number, an icon index or a wp_undo_field */
} ua_arg;

/* An id or day of a JSON string, as a shell would pass it: a fixed array with a NUL. */
static bool ua_id(const wp_json_doc *doc, const wp_json_node *node, wp_id *id)
{
    if (node->kind != WP_JSON_STRING || node->text.len >= sizeof id->text)
        return false;
    memset(id, 0, sizeof *id);
    memcpy(id->text, doc->strings + node->text.off, node->text.len);
    return true;
}

static bool ua_day(const wp_json_doc *doc, const wp_json_node *node, wp_date *date)
{
    wp_day day;
    if (node->kind != WP_JSON_STRING || node->text.len >= sizeof day.text)
        return false;
    memset(&day, 0, sizeof day);
    memcpy(day.text, doc->strings + node->text.off, node->text.len);
    return wp_api_values_day(&day, date);
}

/* A JSON integer with |v| < 2^53: the sign is stripped and wp_values_int reads the digits. */
static bool ua_int(const wp_json_doc *doc, const wp_json_node *node, int64_t *v)
{
    if (node->kind != WP_JSON_NUMBER || node->text.len == 0)
        return false;
    const bool negative = doc->input[node->text.off] == '-';
    wp_json_node digits = *node;
    if (negative) {
        digits.text.off++;
        digits.text.len--;
    }
    const wp_json_doc one = {.input = doc->input, .nodes = &digits, .node_count = 1};
    if (!wp_values_int(&one, 0, v))
        return false;
    if (negative)
        *v = -*v;
    return true;
}

static bool ua_range(const wp_json_doc *doc, const wp_json_node *node, int64_t lo, int64_t hi,
                     int64_t *v)
{
    return ua_int(doc, node, v) && *v >= lo && *v <= hi;
}

static bool ua_read(const wp_json_doc *doc, const wp_json_node *node, ua_kind kind, ua_arg *out)
{
    const bool is_null = node->kind == WP_JSON_NULL;
    out->null = false;
    switch (kind) {
    case UA_TASK:
        return ua_id(doc, node, &out->id) && wp_api_values_task_id(&out->id);
    case UA_STEP:
        return ua_id(doc, node, &out->id) && wp_api_values_step_id(&out->id);
    case UA_STEP_OR_NULL:
        out->null = is_null;
        return is_null || (ua_id(doc, node, &out->id) && wp_api_values_step_id(&out->id));
    case UA_DAY:
        return ua_day(doc, node, &out->day);
    case UA_DAY_OR_NULL:
        out->null = is_null;
        return is_null || ua_day(doc, node, &out->day);
    case UA_TEXT:
        return node->kind == WP_JSON_STRING; /* cleaned by the caller: it can run out of memory */
    case UA_INT:
        return ua_int(doc, node, &out->n);
    case UA_INT_OR_NULL:
        out->null = is_null;
        return is_null || ua_int(doc, node, &out->n);
    case UA_PART:
        return ua_range(doc, node, 0, 3, &out->n);
    case UA_PART_OR_NULL:
        out->null = is_null;
        return is_null || ua_range(doc, node, 0, 3, &out->n);
    case UA_PRIO:
        return ua_range(doc, node, 0, 3, &out->n);
    case UA_START:
        out->null = is_null;
        return is_null || ua_range(doc, node, 0, 1439, &out->n);
    case UA_WEEKDAY:
        return ua_range(doc, node, 0, 6, &out->n);
    case UA_MINUTES:
        return ua_range(doc, node, 0, 1440, &out->n);
    case UA_ICON:
        out->n = node->kind == WP_JSON_STRING
                     ? wp_values_icon_index(doc->strings + node->text.off, node->text.len)
                     : -1;
        return out->n >= 0;
    case UA_UNDO_FIELD:
        for (int f = WP_UNDO_PLACE; f <= WP_UNDO_SEGMENT && node->kind == WP_JSON_STRING; f++) {
            const char *name = wp_undo_field_name((wp_undo_field)f);
            if (strlen(name) == node->text.len &&
                memcmp(name, doc->strings + node->text.off, node->text.len) == 0) {
                out->n = f;
                return true;
            }
        }
        return false;
    }
    return false;
}

/* args_json read as the arguments of `sig`.  *valid false: not an array of the right count and
   kinds.  The text argument, if any, is cleaned (0.3) into `text`. */
static wp_err ua_args(const wp_json_doc *doc, const ua_sig *sig, ua_arg *args, wp_buf *text,
                      bool *valid)
{
    const wp_json_node *root = &doc->nodes[0];
    *valid = false;
    if (root->kind != WP_JSON_ARRAY || root->count != sig->count)
        return WP_ERR_OK;
    const wp_json_node *string = NULL; /* the text argument */
    size_t i = 0;
    for (size_t n = root->first; n != WP_JSON_NONE; n = doc->nodes[n].next, i++) {
        if (!ua_read(doc, &doc->nodes[n], sig->kinds[i], &args[i]))
            return WP_ERR_OK;
        if (sig->kinds[i] == UA_TEXT)
            string = &doc->nodes[n];
    }
    /* create_task with a day needs its part. */
    if (sig->which == UA_CREATE_TASK && !args[1].null && args[2].null)
        return WP_ERR_OK;
    *valid = true;
    if (string == NULL)
        return WP_ERR_OK;
    return wp_input_clean(text, doc->strings + string->text.off, string->text.len);
}

/* 6.5 "Save" with the value `m`, or with an empty field: only while the question is shown. */
static wp_err ua_save_minutes(wp_core *core, const wp_act *act, const ua_arg *m, wp_act_result *r)
{
    bool shown = false;
    wp_err e = wp_ui_question(core, &shown);
    if (e != WP_ERR_OK || !shown || m->null)
        return e;
    return wp_actions_save_minutes(act, m->n, r);
}

/* The rule of `sig` with its arguments, as the reference App method does. */
static wp_err ua_run(wp_core *core, const wp_act *act, const ua_sig *sig, const ua_arg *a,
                     const wp_buf *text, wp_act_result *r)
{
    switch (sig->which) {
    case UA_CREATE_TASK:
        return wp_actions_create_task(act, text->data, text->len, a[1].day,
                                      a[1].null ? -1 : (int)a[2].n, 0, r);
    case UA_SET_TITLE:
        return wp_actions_set_title(act, &a[0].id, text->data, text->len, r);
    case UA_SET_ICON:
        return wp_actions_set_icon(act, &a[0].id, (int)a[1].n, r);
    case UA_SET_PRIORITY:
        return wp_actions_set_priority(act, &a[0].id, (int)a[1].n, r);
    case UA_SET_LENGTH:
        return wp_actions_set_length(act, &a[0].id, a[1].n, r);
    case UA_TICK:
        return wp_actions_tick(act, &a[0].id, r);
    case UA_UNTICK:
        return wp_actions_untick(act, &a[0].id, r);
    case UA_DELETE:
        return wp_actions_delete_task(act, &a[0].id, r);
    case UA_PUT_ON_TODO:
        return wp_actions_put_on_todo(act, &a[0].id, r);
    case UA_PUT_ON_DAY:
        return wp_actions_put_on_day(act, &a[0].id, a[1].day, (int)a[2].n, r);
    case UA_SET_START:
        return wp_actions_set_start(act, &a[0].id, a[1].null ? -1 : (int)a[1].n, r);
    case UA_CHANGE_BUDGET:
        return wp_actions_change_budget(act, (int)a[0].n, a[1].n, r);
    case UA_CREATE_STEP:
        return wp_actions_create_step(act, &a[0].id, text->data, text->len, r);
    case UA_RENAME_STEP:
        return wp_actions_rename_step(act, &a[0].id, text->data, text->len, r);
    case UA_TICK_STEP:
        return wp_actions_tick_step(act, &a[0].id, r);
    case UA_UNTICK_STEP:
        return wp_actions_untick_step(act, &a[0].id, r);
    case UA_DELETE_STEP:
        return wp_actions_delete_step(act, &a[0].id, r);
    case UA_MOVE_STEP:
        return wp_actions_move_step(act, &a[0].id, a[1].null ? NULL : &a[1].id, r);
    case UA_MOVE:
        return wp_actions_move_to_next_day(act, &a[0].id, a[1].day, r);
    case UA_UNDO:
        return wp_actions_undo(act, &a[0].id, (wp_undo_field)a[1].n, r);
    case UA_USE_USUAL:
        return wp_actions_use_usual(act, &a[0].id, (int)a[1].n, r);
    case UA_KEEP_LENGTH:
        return wp_actions_keep_length(act, &a[0].id, (int)a[1].n, r);
    case UA_START_TIMER:
        return wp_actions_start_timer(act, &a[0].id, r);
    case UA_STOP_TIMER:
        return wp_actions_stop_timer(act, r);
    case UA_STILL_WORKING:
        return wp_ui_still_working(core);
    case UA_STOP_NOW:
        return wp_ui_stop_now(core, r);
    case UA_SAVE_MINUTES:
        return ua_save_minutes(core, act, &a[0], r);
    }
    return WP_ERR_OK;
}

/* The bytes the core drew for an id (the host's random, with a copy of the last 8 bytes). */
typedef struct ua_draw {
    wp_random host;
    uint8_t last[8];
    bool drawn;
} ua_draw;

static void ua_draw_bytes(void *ctx, uint8_t *out, size_t len)
{
    ua_draw *d = ctx;
    d->host.bytes(d->host.ctx, out, len);
    WP_ASSERT(len == sizeof d->last);
    memcpy(d->last, out, sizeof d->last);
    d->drawn = true;
}

wp_status wp_test_user_action(wp_core *core, const char *name, const char *args_json,
                              const char **result_json)
{
    wp_store *store = &core->store;
    if (store->exit != WP_OK)
        return store->exit;
    if (name == NULL || args_json == NULL)
        return WP_INVALID_ARGUMENT;
    const ua_sig *sig = NULL;
    for (size_t i = 0; i < sizeof ua_sigs / sizeof ua_sigs[0] && sig == NULL; i++)
        if (strcmp(name, ua_sigs[i].name) == 0)
            sig = &ua_sigs[i];
    if (sig == NULL)
        return WP_INVALID_ARGUMENT;
    wp_arena *arena = NULL;
    wp_json_doc doc;
    ua_arg args[UA_MAX_ARGS];
    wp_buf text;
    wp_buf_init(&text);
    bool valid = false;
    wp_status status = WP_NO_MEMORY;
    bool go = false;
    ua_draw draw = {.host = store->host.random};
    wp_err e = wp_arena_new(&arena);
    if (e == WP_ERR_OK)
        e = wp_json_parse((const uint8_t *)args_json, strlen(args_json), arena, &valid, &doc);
    if (e == WP_ERR_OK && valid)
        e = ua_args(&doc, sig, args, &text, &valid);
    if (e != WP_ERR_OK || !valid) {
        status = e == WP_ERR_OK ? WP_INVALID_ARGUMENT : WP_NO_MEMORY;
        goto done;
    }
    status = test_ui_start(core, &go);
    if (!go)
        goto done;
    store->host.random = (wp_random){&draw, ua_draw_bytes};
    const wp_act act = wp_ui_act(core);
    wp_act_result result = {0};
    e = ua_run(core, &act, sig, args, &text, &result);
    store->host.random = draw.host;
    status = wp_ui_status(core, e);
    if (status == WP_OK) {
        static const char null_json[] = "null";
        const char letter = sig->which == UA_CREATE_STEP ? 's' : 't';
        uint8_t quoted[sizeof(wp_id) + 1] = {'"'}; /* "id" */
        /* Only a create returns its id; the timer draws the id of a segment. */
        if (sig->which != UA_CREATE_TASK && sig->which != UA_CREATE_STEP)
            draw.drawn = false;
        if (draw.drawn) {
            wp_id_generate(letter, draw.last, (char *)quoted + 1);
            quoted[sizeof quoted - 1] = '"';
        }
        *result_json = draw.drawn ? test_cstr(store, quoted, sizeof quoted) : null_json;
        if (*result_json == NULL)
            status = WP_NO_MEMORY;
    }
done:
    wp_buf_free(&text);
    wp_arena_free(arena);
    return status;
}

wp_status wp_test_after_read_pass(wp_core *core, int64_t now)
{
    wp_store *store = &core->store;
    if (store->exit != WP_OK)
        return store->exit;
    if (now < 0 || now >= WP_INT_LIMIT)
        return WP_INVALID_ARGUMENT;
    bool go;
    wp_status status = wp_ui_begin(core, &go);
    if (!go)
        return status;
    wp_arena_reset(core->act);
    const wp_act act = {.store = store,
                        .items = &core->items,
                        .arena = core->act,
                        .now = now,
                        .undo = &core->undo,
                        .today = core->today,
                        .today_start = core->today_start};
    wp_act_result result = {0};
    wp_err e = wp_actions_after_read_pass(&act, &result);
    if (e == WP_ERR_CACHE)
        e = test_cache_error(store);
    return wp_ui_status(core, e);
}

wp_status wp_test_own_run(wp_core *core, bool *running, wp_id *task, int64_t *start)
{
    wp_store *store = &core->store;
    if (store->exit != WP_OK)
        return store->exit;
    bool go;
    wp_status status = wp_ui_begin(core, &go);
    if (!go)
        return status;
    bool is_running = false;
    const uint8_t *run_task = NULL;
    size_t run_len = 0;
    int64_t run_start = 0;
    wp_err e = wp_ownrun_get(store, store->arena, &is_running, &run_task, &run_len, &run_start);
    if (e == WP_ERR_CACHE)
        return wp_ui_status(core, test_cache_error(store));
    if (e == WP_ERR_OK) {
        *running = is_running;
        memset(task, 0, sizeof *task);
        /* A run on a string that does not fit a wp_id (2.4: 18 bytes or
           more, or with U+0000 in it) is given as an empty id. */
        if (is_running && run_len < sizeof task->text && memchr(run_task, 0, run_len) == NULL)
            memcpy(task->text, run_task, run_len);
        *start = is_running ? run_start : 0;
    }
    return wp_ui_status(core, e);
}

wp_status wp_test_measured_minutes(wp_core *core, wp_id task, int64_t *minutes)
{
    wp_store *store = &core->store;
    if (store->exit != WP_OK)
        return store->exit;
    if (!wp_api_values_task_id(&task))
        return WP_INVALID_ARGUMENT;
    bool go;
    wp_status status = test_ui_start(core, &go);
    if (!go)
        return status;
    const size_t t = wp_items_task(&core->items, (const uint8_t *)task.text, 17);
    *minutes = t == SIZE_MAX ? 0 : core->items.tasks[t].measured;
    return WP_OK;
}
