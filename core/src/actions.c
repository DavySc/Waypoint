#include "actions.h"

#include <string.h>

#include "id.h"
#include "json_write.h"
#include "lists.h"
#include "newvalue.h"
#include "title.h"
#include "values.h"

/* One write of an action: its value is the span of the action's value buffer. */
typedef struct act_write {
    wp_id item;
    size_t item_len; /* 17, or 8 for the settings */
    const char *field;
    wp_span value;
} act_write;

/* The one place that makes an edit (1.12) for every action. */
static wp_err act_edit(const wp_act *a, const act_write *w, size_t n, const wp_buf *vals,
                       wp_act_result *result)
{
    wp_out_write *out = wp_arena_alloc(a->arena, n * sizeof *out);
    bool *kept = wp_arena_alloc(a->arena, n * sizeof *kept);
    if (out == NULL || kept == NULL)
        return WP_ERR_NO_MEMORY;
    for (size_t i = 0; i < n; i++) {
        out[i].item = (const uint8_t *)w[i].item.text;
        out[i].item_len = w[i].item_len;
        out[i].field = (const uint8_t *)w[i].field;
        out[i].field_len = strlen(w[i].field);
        out[i].value = vals->data + w[i].value.off;
        out[i].value_len = w[i].value.len;
    }
    wp_edits_outcome outcome = WP_EDITS_DROPPED;
    wp_stamp stamp;
    memset(&stamp, 0, sizeof stamp);
    wp_err e = wp_edits_make(a->store, a->now, out, n, kept, &outcome, &stamp);
    if (e == WP_ERR_OK || a->store->due == WP_DUE_CATCH_UP) {
        /* After step 5 the edit stands, though the call ran out of memory. */
        result->edited = true;
        result->outcome = e == WP_ERR_OK ? outcome : WP_EDITS_WRITTEN;
    }
    wp_err after = wp_store_after_action(a->store);
    return e != WP_ERR_OK ? e : after;
}

/* The edit of one write whose value is all of `vals`. */
static wp_err act_one(const wp_act *a, const wp_id *item, const char *field, const wp_buf *vals,
                      wp_act_result *result)
{
    act_write w = {*item, 17, field, {0, vals->len}};
    return act_edit(a, &w, 1, vals, result);
}

static void act_nothing(wp_act_result *result)
{
    result->edited = false;
    result->outcome = WP_EDITS_DROPPED;
}

/* The snapshot now.  *ok false: 1.9 ran on a cache read error and the action ended. */
static wp_err act_read(const wp_act *a, wp_act_result *result, bool *ok)
{
    wp_err e = wp_items_get(a->items, a->store);
    *ok = e == WP_ERR_OK;
    if (e != WP_ERR_CACHE)
        return e;
    a->store->due = WP_DUE_REBUILD;
    act_nothing(result);
    return wp_store_after_action(a->store);
}

/* The task's place; a task the snapshot lacks has the default. */
static wp_place act_place(const wp_act *a, const wp_id *task)
{
    size_t i = wp_items_task(a->items, (const uint8_t *)task->text, 17);
    wp_task_rec rec;
    if (i != SIZE_MAX)
        return a->items->tasks[i].place;
    wp_record_task_init(&rec, task->text);
    return rec.place;
}

static void act_new_id(const wp_act *a, char letter, wp_id *id)
{
    uint8_t raw[8];
    a->store->host.random.bytes(a->store->host.random.ctx, raw, sizeof raw);
    wp_id_generate(letter, raw, id->text);
}

static wp_err act_put_string(wp_buf *vals, const uint8_t *s, size_t len)
{
    return wp_json_write_string(vals, s, len);
}

/* A task or step edit of one field, value `text` cleaned (3.1); empty: nothing. */
static wp_err act_set_text(const wp_act *a, const wp_id *item, const uint8_t *text, size_t len,
                           wp_act_result *result)
{
    wp_buf clean, vals;
    wp_buf_init(&clean);
    wp_buf_init(&vals);
    wp_err e = wp_title_clean(&clean, text, len);
    if (e == WP_ERR_OK) {
        if (clean.len == 0)
            act_nothing(result);
        else if ((e = act_put_string(&vals, clean.data, clean.len)) == WP_ERR_OK)
            e = act_one(a, item, "title", &vals, result);
    }
    wp_buf_free(&clean);
    wp_buf_free(&vals);
    return e;
}

static wp_err act_set_int(const wp_act *a, const wp_id *item, const char *field, int64_t v,
                          wp_act_result *result)
{
    wp_buf vals;
    wp_buf_init(&vals);
    wp_err e = wp_json_write_int(&vals, v);
    if (e == WP_ERR_OK)
        e = act_one(a, item, field, &vals, result);
    wp_buf_free(&vals);
    return e;
}

static wp_err act_set_raw(const wp_act *a, const wp_id *item, const char *field, const char *json,
                          wp_act_result *result)
{
    wp_buf vals;
    wp_buf_init(&vals);
    wp_err e = wp_buf_append_str(&vals, json);
    if (e == WP_ERR_OK)
        e = act_one(a, item, field, &vals, result);
    wp_buf_free(&vals);
    return e;
}

static wp_err act_set_place(const wp_act *a, const wp_id *task, const wp_place *place,
                            wp_act_result *result)
{
    wp_buf vals;
    wp_buf_init(&vals);
    wp_err e = wp_newvalue_place_json(&vals, place);
    if (e == WP_ERR_OK)
        e = act_one(a, task, "place", &vals, result);
    wp_buf_free(&vals);
    return e;
}

wp_err wp_actions_create_task(const wp_act *a, const uint8_t *text, size_t len, wp_date day,
                              int part, wp_act_result *result)
{
    wp_buf clean, vals;
    wp_buf_init(&clean);
    wp_buf_init(&vals);
    act_write w[3];
    size_t n = 0;
    wp_err e = wp_title_clean(&clean, text, len);
    if (e != WP_ERR_OK || clean.len == 0) {
        if (e == WP_ERR_OK)
            act_nothing(result);
        goto done;
    }
    wp_id id;
    act_new_id(a, 't', &id);
    w[n] = (act_write){id, 17, "created", {vals.len, 0}};
    if ((e = wp_json_write_int(&vals, a->now)) != WP_ERR_OK)
        goto done;
    w[n++].value.len = vals.len - w[0].value.off;
    w[n] = (act_write){id, 17, "title", {vals.len, 0}};
    if ((e = act_put_string(&vals, clean.data, clean.len)) != WP_ERR_OK)
        goto done;
    w[n].value.len = vals.len - w[n].value.off;
    n++;
    if (part >= 0) {
        wp_place place = {true, day, part, -1, a->now};
        w[n] = (act_write){id, 17, "place", {vals.len, 0}};
        if ((e = wp_newvalue_place_json(&vals, &place)) != WP_ERR_OK)
            goto done;
        w[n].value.len = vals.len - w[n].value.off;
        n++;
    }
    e = act_edit(a, w, n, &vals, result);
done:
    wp_buf_free(&clean);
    wp_buf_free(&vals);
    return e;
}

wp_err wp_actions_set_title(const wp_act *a, const wp_id *task, const uint8_t *text, size_t len,
                            wp_act_result *result)
{
    return act_set_text(a, task, text, len, result);
}

wp_err wp_actions_set_icon(const wp_act *a, const wp_id *task, int icon, wp_act_result *result)
{
    wp_buf vals;
    wp_buf_init(&vals);
    const char *name = wp_values_icon_name(icon);
    wp_err e = act_put_string(&vals, (const uint8_t *)name, strlen(name));
    if (e == WP_ERR_OK)
        e = act_one(a, task, "icon", &vals, result);
    wp_buf_free(&vals);
    return e;
}

wp_err wp_actions_set_priority(const wp_act *a, const wp_id *task, int prio, wp_act_result *result)
{
    return act_set_int(a, task, "prio", prio, result);
}

wp_err wp_actions_set_length(const wp_act *a, const wp_id *task, int64_t minutes,
                             wp_act_result *result)
{
    return act_set_int(a, task, "len", wp_newvalue_minutes(minutes), result);
}

wp_err wp_actions_tick(const wp_act *a, const wp_id *task, wp_act_result *result)
{
    return act_set_int(a, task, "done", a->now, result);
}

wp_err wp_actions_untick(const wp_act *a, const wp_id *task, wp_act_result *result)
{
    return act_set_raw(a, task, "done", "null", result);
}

wp_err wp_actions_delete_task(const wp_act *a, const wp_id *task, wp_act_result *result)
{
    return act_set_raw(a, task, "deleted", "true", result);
}

wp_err wp_actions_put_on_todo(const wp_act *a, const wp_id *task, wp_act_result *result)
{
    return act_set_raw(a, task, "place", "null", result);
}

wp_err wp_actions_put_on_day(const wp_act *a, const wp_id *task, wp_date day, int part,
                             wp_act_result *result)
{
    bool ok;
    wp_err e = act_read(a, result, &ok);
    if (!ok)
        return e;
    wp_place current = act_place(a, task);
    wp_place next;
    bool same;
    wp_newvalue_put_on_day(&current, day, part, a->now, &same, &next);
    if (same) {
        act_nothing(result);
        return WP_ERR_OK;
    }
    return act_set_place(a, task, &next, result);
}

wp_err wp_actions_set_start(const wp_act *a, const wp_id *task, int start, wp_act_result *result)
{
    bool ok;
    wp_err e = act_read(a, result, &ok);
    if (!ok)
        return e;
    wp_place current = act_place(a, task);
    if (!current.on_day) {
        act_nothing(result);
        return WP_ERR_OK;
    }
    wp_place next = wp_newvalue_start(&current, start);
    return act_set_place(a, task, &next, result);
}

wp_err wp_actions_create_step(const wp_act *a, const wp_id *task, const uint8_t *text, size_t len,
                              wp_act_result *result)
{
    bool ok;
    wp_err e = act_read(a, result, &ok);
    if (!ok)
        return e;
    wp_buf clean, vals;
    wp_buf_init(&clean);
    wp_buf_init(&vals);
    e = wp_title_clean(&clean, text, len);
    if (e != WP_ERR_OK || clean.len == 0) {
        if (e == WP_ERR_OK)
            act_nothing(result);
        goto done;
    }
    int64_t pos = 1;
    size_t ti = wp_items_task(a->items, (const uint8_t *)task->text, 17);
    if (ti != SIZE_MAX) {
        const size_t *order;
        size_t count;
        if ((e = wp_lists_steps(a->items->steps, a->items->step_count, ti, a->arena, &order,
                                &count)) != WP_ERR_OK)
            goto done;
        int64_t *poses = wp_arena_alloc(a->arena, count * sizeof *poses);
        if (poses == NULL) {
            e = WP_ERR_NO_MEMORY;
            goto done;
        }
        for (size_t i = 0; i < count; i++)
            poses[i] = a->items->steps[order[i]].pos;
        pos = wp_newvalue_step_pos(poses, count);
    }
    wp_id id;
    act_new_id(a, 's', &id);
    act_write w[3];
    w[0] = (act_write){id, 17, "task", {vals.len, 0}};
    if ((e = act_put_string(&vals, (const uint8_t *)task->text, 17)) != WP_ERR_OK)
        goto done;
    w[0].value.len = vals.len - w[0].value.off;
    w[1] = (act_write){id, 17, "title", {vals.len, 0}};
    if ((e = act_put_string(&vals, clean.data, clean.len)) != WP_ERR_OK)
        goto done;
    w[1].value.len = vals.len - w[1].value.off;
    w[2] = (act_write){id, 17, "pos", {vals.len, 0}};
    if ((e = wp_json_write_int(&vals, pos)) != WP_ERR_OK)
        goto done;
    w[2].value.len = vals.len - w[2].value.off;
    e = act_edit(a, w, 3, &vals, result);
done:
    wp_buf_free(&clean);
    wp_buf_free(&vals);
    return e;
}

wp_err wp_actions_rename_step(const wp_act *a, const wp_id *step, const uint8_t *text, size_t len,
                              wp_act_result *result)
{
    return act_set_text(a, step, text, len, result);
}

wp_err wp_actions_tick_step(const wp_act *a, const wp_id *step, wp_act_result *result)
{
    return act_set_raw(a, step, "done", "true", result);
}

wp_err wp_actions_untick_step(const wp_act *a, const wp_id *step, wp_act_result *result)
{
    return act_set_raw(a, step, "done", "false", result);
}

wp_err wp_actions_delete_step(const wp_act *a, const wp_id *step, wp_act_result *result)
{
    return act_set_raw(a, step, "deleted", "true", result);
}

wp_err wp_actions_move_step(const wp_act *a, const wp_id *step, const wp_id *before,
                            wp_act_result *result)
{
    bool ok;
    wp_err e = act_read(a, result, &ok);
    if (!ok)
        return e;
    const wp_items *it = a->items;
    size_t si = wp_items_step(it, (const uint8_t *)step->text, 17);
    if (si == SIZE_MAX || it->steps[si].task_index == SIZE_MAX) {
        act_nothing(result);
        return WP_ERR_OK;
    }
    const size_t *order;
    size_t n;
    if ((e = wp_lists_steps(it->steps, it->step_count, it->steps[si].task_index, a->arena, &order,
                            &n)) != WP_ERR_OK)
        return e;
    size_t from = n, to = n;
    for (size_t k = 0; k < n; k++) {
        if (order[k] == si)
            from = k;
        if (before != NULL && strcmp(it->steps[order[k]].id.text, before->text) == 0)
            to = k;
    }
    size_t *perm = wp_arena_alloc(a->arena, n * sizeof *perm);
    act_write *w = wp_arena_alloc(a->arena, n * sizeof *w);
    if (perm == NULL || w == NULL)
        return WP_ERR_NO_MEMORY;
    if (from == n || (before != NULL && (to == n || to == from)) ||
        !wp_newvalue_step_order(n, from, to, perm)) {
        act_nothing(result);
        return WP_ERR_OK;
    }
    wp_buf vals;
    wp_buf_init(&vals);
    for (size_t j = 0; j < n && e == WP_ERR_OK; j++) {
        w[j] = (act_write){it->steps[order[perm[j]]].id, 17, "pos", {vals.len, 0}};
        e = wp_json_write_int(&vals, (int64_t)j + 1);
        w[j].value.len = vals.len - w[j].value.off;
    }
    if (e == WP_ERR_OK)
        e = act_edit(a, w, n, &vals, result);
    wp_buf_free(&vals);
    return e;
}

wp_err wp_actions_change_budget(const wp_act *a, int weekday, int64_t minutes,
                                wp_act_result *result)
{
    bool ok;
    wp_err e = act_read(a, result, &ok);
    if (!ok)
        return e;
    int budget[7];
    memcpy(budget, a->items->budget, sizeof budget);
    budget[weekday] = wp_newvalue_minutes(minutes);
    wp_buf vals;
    wp_buf_init(&vals);
    e = wp_newvalue_budget_json(&vals, budget);
    if (e == WP_ERR_OK) {
        wp_id settings;
        memset(&settings, 0, sizeof settings);
        memcpy(settings.text, "settings", 8);
        act_write w = {settings, 8, "budget", {0, vals.len}};
        e = act_edit(a, &w, 1, &vals, result);
    }
    wp_buf_free(&vals);
    return e;
}
