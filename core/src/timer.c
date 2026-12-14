/* core/src/timer.c: the arithmetic and values of section 6. */
#include "timer.h"

#include <string.h>

#include "entries.h"
#include "id.h"
#include "json_write.h"
#include "record.h"
#include "timertext.h"
#include "values.h"

int64_t wp_timer_end(int64_t run_start, int64_t x, int64_t now)
{
    const int64_t wanted = x < now ? x : now;
    return wanted > run_start ? wanted : run_start;
}

int64_t wp_timer_threshold(int len)
{
    if (len <= 0)
        return 120;
    return 2 * len > len + 30 ? 2 * (int64_t)len : (int64_t)len + 30;
}

int64_t wp_timer_limit(int64_t run_start, int len, const wp_snooze *snooze)
{
    if (snooze->set && snooze->start == run_start)
        return snooze->minutes;
    return wp_timer_threshold(len);
}

bool wp_timer_question(int64_t run_start, int len, const wp_snooze *snooze, int64_t now)
{
    return wp_timertext_elapsed(now, run_start) >= wp_timer_limit(run_start, len, snooze);
}

wp_err wp_timer_snooze_parse(const uint8_t *data, size_t len, wp_arena *arena, wp_snooze *out)
{
    out->set = false;
    wp_json_doc doc;
    bool valid = false;
    wp_err e = wp_json_parse(data, len, arena, &valid, &doc);
    if (e != WP_ERR_OK || !valid)
        return e;
    const wp_json_node *root = &doc.nodes[0];
    if (root->kind != WP_JSON_ARRAY || root->count != 2)
        return WP_ERR_OK;
    int64_t start = 0, minutes = 0;
    if (!wp_values_int(&doc, root->first, &start) ||
        !wp_values_int(&doc, doc.nodes[root->first].next, &minutes))
        return WP_ERR_OK;
    out->set = true;
    out->start = start;
    out->minutes = minutes;
    return WP_ERR_OK;
}

wp_err wp_timer_snooze_format(wp_buf *out, int64_t start, int64_t minutes)
{
    wp_err e = wp_buf_append_byte(out, '[');
    if (e == WP_ERR_OK)
        e = wp_json_write_int(out, start);
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(out, ", ");
    if (e == WP_ERR_OK)
        e = wp_json_write_int(out, minutes);
    if (e == WP_ERR_OK)
        e = wp_buf_append_byte(out, ']');
    return e;
}

wp_err wp_timer_snooze_load(wp_snooze *snooze, const wp_private *storage, wp_arena *arena)
{
    if (snooze->loaded)
        return WP_ERR_OK;
    wp_buf raw;
    wp_buf_init(&raw);
    bool ok = false;
    wp_snooze read = {true, false, 0, 0};
    wp_err e = wp_store_private_get(storage, WP_KEY_SNOOZE, &raw, &ok);
    if (e == WP_ERR_OK && ok)
        e = wp_timer_snooze_parse(raw.data, raw.len, arena, &read);
    wp_buf_free(&raw);
    if (e == WP_ERR_OK)
        *snooze = read;
    return e;
}

wp_err wp_timer_snooze_store(wp_snooze *snooze, const wp_private *storage, int64_t start,
                             int64_t minutes)
{
    wp_buf raw;
    wp_buf_init(&raw);
    wp_err e = wp_timer_snooze_format(&raw, start, minutes);
    if (e == WP_ERR_OK) {
        (void)storage->put(storage->ctx, WP_KEY_SNOOZE, raw.data, raw.len); /* D-M5-5 */
        *snooze = (wp_snooze){true, true, start, minutes};
    }
    wp_buf_free(&raw);
    return e;
}

wp_err wp_timer_seg_json(wp_buf *out, const uint8_t *task, size_t task_len, const char *by,
                         int64_t start, int64_t end, bool typed)
{
    wp_err e = wp_buf_append_str(out, "{\"task\":");
    if (e == WP_ERR_OK)
        e = wp_json_write_string(out, task, task_len);
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(out, ",\"by\":");
    if (e == WP_ERR_OK)
        e = wp_json_write_string(out, (const uint8_t *)by, strlen(by));
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(out, ",\"start\":");
    if (e == WP_ERR_OK)
        e = wp_json_write_int(out, start);
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(out, ",\"end\":");
    if (e == WP_ERR_OK)
        e = wp_json_write_int(out, end);
    if (e == WP_ERR_OK && typed)
        e = wp_buf_append_str(out, ",\"typed\":true");
    if (e == WP_ERR_OK)
        e = wp_buf_append_byte(out, '}');
    return e;
}

wp_err wp_timer_run_json(wp_buf *out, const uint8_t *task, size_t task_len, int64_t start)
{
    wp_err e = wp_buf_append_str(out, "{\"task\":");
    if (e == WP_ERR_OK)
        e = wp_json_write_string(out, task, task_len);
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(out, ",\"start\":");
    if (e == WP_ERR_OK)
        e = wp_json_write_int(out, start);
    if (e == WP_ERR_OK)
        e = wp_buf_append_byte(out, '}');
    return e;
}

/* The search of 6.3 rule 3 across the callbacks of wp_entries_each. */
typedef struct newer {
    const uint8_t *own_item; /* "r" + install id, 17 bytes */
    wp_stamp own;
    wp_arena *arena;
    bool found;
    wp_stamp stamp;
    wp_buf value; /* the bytes of the best entry's value */
    int64_t start;
    wp_err err;
} newer;

static void newer_each(void *arg, const uint8_t *item, size_t item_len, const uint8_t *field,
                       size_t field_len, const wp_stamp *stamp, const uint8_t *value,
                       size_t value_len)
{
    newer *n = arg;
    if (n->err != WP_ERR_OK || wp_id_kind(item, item_len) != WP_KIND_RUN || field_len != 3 ||
        memcmp(field, "run", 3) != 0 || memcmp(item, n->own_item, 17) == 0) /* a run id: 17 bytes */
        return;
    if (wp_stamp_cmp(stamp, &n->own) <= 0)
        return;
    if (n->found &&
        wp_stamp_entry_cmp(stamp, value, value_len, &n->stamp, n->value.data, n->value.len) <= 0)
        return;
    /* Its effective value (1.6): null unless the value is allowed. */
    wp_json_doc doc;
    bool valid = false;
    n->err = wp_json_parse(value, value_len, n->arena, &valid, &doc);
    if (n->err != WP_ERR_OK || !valid || doc.nodes[0].kind == WP_JSON_NULL ||
        !wp_values_allowed(WP_KIND_RUN, field, field_len, &doc, 0))
        return;
    int64_t start = 0;
    const bool is_int = wp_values_int(&doc, wp_record_member(&doc, 0, "start"), &start);
    WP_ASSERT(is_int);
    wp_buf_clear(&n->value);
    n->err = wp_buf_append(&n->value, value, value_len);
    if (n->err != WP_ERR_OK)
        return;
    n->found = true;
    n->stamp = *stamp;
    n->start = start;
}

wp_err wp_timer_newer_run(wp_store *store, wp_arena *arena, bool *found, int64_t *start)
{
    uint8_t item[17];
    item[0] = 'r';
    memcpy(item + 1, store->install_id, 16);
    newer n;
    memset(&n, 0, sizeof n);
    n.own_item = item;
    n.arena = arena;
    wp_buf_init(&n.value);
    bool have = false;
    const uint8_t *own_value = NULL;
    size_t own_len = 0;
    *found = false;
    wp_err e = wp_entries_get(store->cache, item, sizeof item, (const uint8_t *)"run", 3, arena,
                              &have, &n.own, &own_value, &own_len);
    if (e == WP_ERR_OK && have)
        e = wp_entries_each(store->cache, newer_each, &n);
    if (e == WP_ERR_OK)
        e = n.err;
    if (e == WP_ERR_OK && n.found) {
        *found = true;
        *start = n.start;
    }
    wp_buf_free(&n.value);
    return e;
}
