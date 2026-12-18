#include "actions.h"

#include <string.h>

#include "id.h"
#include "effective.h"
#include "entries.h"
#include "hlc.h"
#include "json_write.h"
#include "key.h"
#include "lists.h"
#include "newvalue.h"
#include "notes.h"
#include "offers.h"
#include "ownrun.h"
#include "repeat.h"
#include "timer.h"
#include "timertext.h"
#include "title.h"
#include "values.h"

/* One write of an action: its value is the span of the action's value buffer. */
typedef struct act_write {
    wp_id item;
    size_t item_len; /* 17, or 8 for the settings */
    const char *field;
    wp_span value;
} act_write;

static void act_nothing(wp_act_result *result)
{
    result->edited = false;
    result->outcome = WP_EDITS_DROPPED;
}

/* What the edit of one action needs besides its writes (7.1). */
typedef struct act_mode {
    bool fills;    /* false: fills no slot (Undo itself) */
    bool creating; /* true: wp_actions_create_task */
    bool typed;    /* true: the segment write of 6.6, which fills the slot of its `seg` */
} act_mode;

/* The undo field a write is for, or false when it is for none (7.1; a
   `len` write made by 3.2 is for none). */
static bool act_slot_field(const act_write *w, act_mode mode, wp_undo_field *field)
{
    const wp_kind kind = wp_id_kind((const uint8_t *)w->item.text, w->item_len);
    if (kind == WP_KIND_SEGMENT && mode.typed) {
        *field = WP_UNDO_SEGMENT; /* 7.1: the `seg` of a segment written by 6.6 */
        return true;
    }
    if (kind != WP_KIND_TASK)
        return false;
    if (strcmp(w->field, "place") == 0)
        *field = WP_UNDO_PLACE;
    else if (strcmp(w->field, "len") == 0 && !mode.creating)
        *field = WP_UNDO_LENGTH;
    else if (strcmp(w->field, "deleted") == 0)
        *field = WP_UNDO_DELETED;
    else
        return false;
    return true;
}

/* The size of the own log; 0 when it cannot be read. */
static uint64_t act_own_size(const wp_store *store)
{
    uint64_t size = 0;
    const wp_folder *f = &store->host.folder;
    if (!f->size(f->ctx, (const char *)store->folder.data, store->own, &size))
        return 0;
    return size;
}

/* The snapshot's record of `task`, or NULL (the snapshot must be loaded). */
static const wp_task_rec *act_rec(const wp_act *a, const wp_id *task)
{
    size_t i = wp_items_task(a->items, (const uint8_t *)task->text, 17);
    return i == SIZE_MAX ? NULL : &a->items->tasks[i];
}

/* 2.7: an occurrence whose series is in the snapshot. */
static bool act_is_occurrence(const wp_task_rec *t)
{
    return t != NULL && t->occurrence && t->series_index != SIZE_MAX;
}

/* 7.1 `before` of an occurrence's `place` while it follows its series (2.7):
   its derived place, which wp_effective_value does not know.  *json NULL
   for every other write. */
static wp_err act_derived_before(const wp_act *a, const act_write *w, const uint8_t **json,
                                 size_t *len)
{
    *json = NULL;
    *len = 0;
    if (strcmp(w->field, "place") != 0 ||
        wp_id_kind((const uint8_t *)w->item.text, w->item_len) != WP_KIND_TASK)
        return WP_ERR_OK;
    const wp_task_rec *t = act_rec(a, &w->item);
    if (!act_is_occurrence(t) || t->own_place)
        return WP_ERR_OK;
    wp_buf b;
    wp_buf_init(&b);
    wp_err e = wp_newvalue_place_json(&b, &t->place);
    uint8_t *copy = e == WP_ERR_OK ? wp_arena_alloc(a->arena, b.len) : NULL;
    if (e == WP_ERR_OK && copy == NULL)
        e = WP_ERR_NO_MEMORY;
    if (e == WP_ERR_OK) {
        memcpy(copy, b.data, b.len);
        *json = copy;
        *len = b.len;
    }
    wp_buf_free(&b);
    return e;
}

/* The one place that makes an edit (1.12) for every action. */
static wp_err act_edit_writes(const wp_act *a, const act_write *w, size_t n, const wp_buf *vals,
                              act_mode mode, wp_act_result *result)
{
    wp_out_write *out = wp_arena_alloc(a->arena, n * sizeof *out);
    bool *kept = wp_arena_alloc(a->arena, n * sizeof *kept);
    const uint8_t **before = wp_arena_alloc(a->arena, n * sizeof *before);
    size_t *before_len = wp_arena_alloc(a->arena, n * sizeof *before_len);
    if (out == NULL || kept == NULL || before == NULL || before_len == NULL)
        return WP_ERR_NO_MEMORY;
    for (size_t i = 0; i < n; i++) {
        out[i].item = (const uint8_t *)w[i].item.text;
        out[i].item_len = w[i].item_len;
        out[i].field = (const uint8_t *)w[i].field;
        out[i].field_len = strlen(w[i].field);
        out[i].value = vals->data + w[i].value.off;
        out[i].value_len = w[i].value.len;
        before[i] = NULL;
        before_len[i] = 0;
    }
    /* 7.1: the effective values just before the edit (wp_edits_make resets
       store->arena and may rebuild the cache). */
    if (mode.fills) {
        wp_err e = wp_store_ensure_cache(a->store);
        if (e != WP_ERR_OK)
            return e;
        for (size_t i = 0; i < n && a->store->cache != NULL; i++) {
            wp_undo_field field;
            if (!act_slot_field(&w[i], mode, &field))
                continue;
            e = act_derived_before(a, &w[i], &before[i], &before_len[i]);
            if (e == WP_ERR_OK && before[i] == NULL)
                e = wp_effective_value(a->store->cache, out[i].item, out[i].item_len, out[i].field,
                                       out[i].field_len, a->arena, &before[i], &before_len[i]);
            if (e == WP_ERR_CACHE) { /* 1.9 */
                a->store->due = WP_DUE_REBUILD;
                act_nothing(result);
                return wp_store_after_action(a->store);
            }
            if (e != WP_ERR_OK)
                return e;
        }
    }
    wp_edits_outcome outcome = WP_EDITS_DROPPED;
    wp_stamp stamp;
    memset(&stamp, 0, sizeof stamp);
    const uint64_t size_before = act_own_size(a->store);
    wp_err e = wp_edits_make(a->store, a->now, out, n, kept, &outcome, &stamp);
    /* After step 5 the edit stands, though step 6 ran out of memory: the
       own log has grown.  Its stamp is then not known. */
    const bool stamped = e == WP_ERR_OK && outcome == WP_EDITS_WRITTEN;
    const bool appended = stamped || (e != WP_ERR_OK && act_own_size(a->store) > size_before);
    if (e == WP_ERR_OK || appended) {
        result->edited = true;
        result->outcome = e == WP_ERR_OK ? outcome : WP_EDITS_WRITTEN;
    }
    wp_err noted = WP_ERR_OK;
    if (mode.fills && appended) {
        /* The line is in the log but step 6 did not finish: no stamp came
           back.  The cache is unchanged, so step 3 gives the same one. */
        bool have = stamped;
        int64_t big_l = 0, big_c = 0;
        if (!have && a->store->cache != NULL &&
            wp_entries_newest(a->store->cache, &big_l, &big_c) == WP_ERR_OK)
            have = wp_hlc_next(big_l, big_c, a->now, a->store->install_id, &stamp);
        for (size_t i = 0; i < n; i++) {
            wp_undo_field field;
            if (!kept[i] || !act_slot_field(&w[i], mode, &field) || before[i] == NULL)
                continue;
            if (!have) {
                wp_undo_remove(a->undo, &w[i].item, field);
                continue;
            }
            wp_err ne =
                wp_undo_note(a->undo, &w[i].item, field, before[i], before_len[i], out[i].value,
                             out[i].value_len, &stamp, mode.creating, a->arena);
            if (ne != WP_ERR_OK)
                noted = ne;
        }
    }
    wp_err after = wp_store_after_action(a->store);
    if (e != WP_ERR_OK)
        return e;
    return noted != WP_ERR_OK ? noted : after;
}

/* The snapshot now.  *ok false: 1.9 ran on a cache read error and the action ended. */
static wp_err act_read(const wp_act *a, wp_act_result *result, bool *ok);

/* Append {"task":S,"day":R}, the `occ` of an occurrence (2.7). */
static wp_err act_occ_json(wp_buf *out, const wp_id *series, wp_date day)
{
    char text[11];
    wp_day_format(day, text);
    wp_err e = wp_buf_append_str(out, "{\"task\":");
    if (e == WP_ERR_OK)
        e = wp_json_write_string(out, (const uint8_t *)series->text, 17);
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(out, ",\"day\":");
    if (e == WP_ERR_OK)
        e = wp_json_write_string(out, (const uint8_t *)text, 10);
    if (e == WP_ERR_OK)
        e = wp_buf_append_byte(out, '}');
    return e;
}

/* An edit as act_edit_writes makes it, with the `occ` write of each
   occurrence it names right before its first write (2.7); a write of
   `occ` itself stands for it. */
static wp_err act_edit(const wp_act *a, const act_write *w, size_t n, const wp_buf *vals,
                       act_mode mode, wp_act_result *result)
{
    bool ok;
    wp_err e = act_read(a, result, &ok);
    if (!ok)
        return e;
    act_write *all = wp_arena_alloc(a->arena, 2 * n * sizeof *all);
    if (all == NULL)
        return WP_ERR_NO_MEMORY;
    wp_buf more;
    wp_buf_init(&more);
    e = vals->len > 0 ? wp_buf_append(&more, vals->data, vals->len) : WP_ERR_OK;
    size_t m = 0;
    for (size_t i = 0; i < n && e == WP_ERR_OK; i++) {
        bool first = wp_id_kind((const uint8_t *)w[i].item.text, w[i].item_len) == WP_KIND_TASK &&
                     strcmp(w[i].field, "occ") != 0;
        for (size_t j = 0; j < i && first; j++)
            first = strcmp(w[j].item.text, w[i].item.text) != 0;
        const wp_task_rec *t = first ? act_rec(a, &w[i].item) : NULL;
        if (act_is_occurrence(t)) {
            all[m] = (act_write){w[i].item, 17, "occ", {more.len, 0}};
            e = act_occ_json(&more, &a->items->tasks[t->series_index].id, t->rule_day);
            all[m].value.len = more.len - all[m].value.off;
            m++;
        }
        all[m++] = w[i];
    }
    if (e == WP_ERR_OK)
        e = act_edit_writes(a, all, m, &more, mode, result);
    wp_buf_free(&more);
    return e;
}

/* The edit of one write whose value is all of `vals`. */
static wp_err act_one(const wp_act *a, const wp_id *item, const char *field, const wp_buf *vals,
                      wp_act_result *result)
{
    act_write w = {*item, 17, field, {0, vals->len}};
    return act_edit(a, &w, 1, vals, (act_mode){true, false, false}, result);
}

static wp_err act_read(const wp_act *a, wp_act_result *result, bool *ok)
{
    /* No cache (1.9's rebuild ran out of memory): it is made again first.
       With none still the app has ended: the snapshot stays as it was and
       the edit that follows is disabled. */
    *ok = false;
    wp_err e = wp_store_ensure_cache(a->store);
    if (e != WP_ERR_OK)
        return e;
    *ok = true;
    if (a->store->cache == NULL)
        return WP_ERR_OK;
    e = wp_items_get(a->items, a->store);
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

/* 2.7: *item is the item that holds what `task` shows of its content
   (3.3, 3.8, 8.5): its series for an occurrence, else itself.  *ok false:
   the action ended (as act_read). */
static wp_err act_content(const wp_act *a, const wp_id *task, wp_id *item, wp_act_result *result,
                          bool *ok)
{
    *item = *task;
    wp_err e = act_read(a, result, ok);
    if (!*ok)
        return e;
    const wp_task_rec *t = act_rec(a, task);
    if (act_is_occurrence(t))
        *item = a->items->tasks[t->series_index].id;
    return WP_ERR_OK;
}

static void act_new_id(const wp_act *a, char letter, wp_id *id)
{
    uint8_t raw[8];
    a->store->host.random.bytes(a->store->host.random.ctx, raw, sizeof raw);
    wp_id_generate(letter, raw, id->text);
}

/* 8.2, 8.3: the U of the key of `title` for a task that does not exist yet (3.2, 3.11). */
static wp_err act_key_usual(const wp_act *a, const uint8_t *title, size_t len, int *usual,
                            bool *has)
{
    wp_buf key;
    wp_buf_init(&key);
    wp_err e = wp_key(&key, title, len);
    if (e == WP_ERR_OK) {
        /* No task with the key: no sample (8.2).  Else its list of the key's samples. */
        const size_t via = wp_items_key_task(a->items, key.data, key.len);
        *has = via != SIZE_MAX && wp_notes_key_usual(a->items->tasks, a->items->task_count, via,
                                                     key.data, key.len, SIZE_MAX, usual);
    }
    wp_buf_free(&key);
    return e;
}

static wp_err act_put_string(wp_buf *vals, const uint8_t *s, size_t len)
{
    return wp_json_write_string(vals, s, len);
}

/* An edit of one field `field` of `item`, value `text` cleaned (3.1); empty: nothing. */
static wp_err act_set_text(const wp_act *a, const wp_id *item, const char *field, act_mode mode,
                           const uint8_t *text, size_t len, wp_act_result *result)
{
    wp_buf clean, vals;
    wp_buf_init(&clean);
    wp_buf_init(&vals);
    wp_err e = wp_title_clean(&clean, text, len);
    if (e == WP_ERR_OK) {
        if (clean.len == 0) {
            act_nothing(result);
        } else if ((e = act_put_string(&vals, clean.data, clean.len)) == WP_ERR_OK) {
            act_write w = {*item, 17, field, {0, vals.len}};
            e = act_edit(a, &w, 1, &vals, mode, result);
        }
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

/* This install's run (2.4) as a rule reads it; `task` is in a->arena. */
typedef struct act_run {
    bool running;
    const uint8_t *task;
    size_t task_len;
    int64_t start;
} act_run;

/* The run now.  *ok false: the action ended (memory, or 1.9 ran on a
   cache read error).  With no cache (the app has ended) no timer runs:
   the edit that follows is disabled. */
static wp_err act_own_run(const wp_act *a, act_run *run, wp_act_result *result, bool *ok)
{
    memset(run, 0, sizeof *run);
    *ok = false;
    wp_err e = wp_store_ensure_cache(a->store);
    if (e != WP_ERR_OK)
        return e;
    *ok = true;
    if (a->store->cache == NULL)
        return WP_ERR_OK;
    e = wp_ownrun_get(a->store, a->arena, &run->running, &run->task, &run->task_len, &run->start);
    *ok = e == WP_ERR_OK;
    if (e != WP_ERR_CACHE)
        return e;
    a->store->due = WP_DUE_REBUILD;
    act_nothing(result);
    return wp_store_after_action(a->store);
}

static bool act_run_on(const act_run *run, const wp_id *task)
{
    return run->running && run->task_len == 17 && memcmp(run->task, task->text, 17) == 0;
}

/* The item of this install's run: "r" + install id (2.4). */
static wp_id act_run_item(const wp_act *a)
{
    wp_id id;
    memset(&id, 0, sizeof id);
    id.text[0] = 'r';
    memcpy(id.text + 1, a->store->install_id, 16);
    return id;
}

/* 6.2: the writes that end `run` with wanted end `x` at a->now, put at
   w[*n] on (at most two) with their values appended to `vals`: the
   segment when e > run.start, then `run = null` when `null_run` (6.1
   leaves it out).  *end is e. */
static wp_err act_end_writes(const wp_act *a, const act_run *run, int64_t x, bool null_run,
                             act_write *w, size_t *n, wp_buf *vals, int64_t *end)
{
    wp_err e = WP_ERR_OK;
    *end = wp_timer_end(run->start, x, a->now);
    if (*end > run->start) {
        wp_id seg;
        act_new_id(a, 'g', &seg);
        w[*n] = (act_write){seg, 17, "seg", {vals->len, 0}};
        e = wp_timer_seg_json(vals, run->task, run->task_len, a->store->install_id, run->start,
                              *end, false);
        w[*n].value.len = vals->len - w[*n].value.off;
        (*n)++;
    }
    if (e == WP_ERR_OK && null_run) {
        w[*n] = (act_write){act_run_item(a), 17, "run", {vals->len, 0}};
        e = wp_buf_append_str(vals, "null");
        w[*n].value.len = vals->len - w[*n].value.off;
        (*n)++;
    }
    return e;
}

/* The timer rule of section 3: when this install's timer is on `task`,
   the writes that end it (6.2, x = now), as act_end_writes puts them. */
static wp_err act_timer_rule(const wp_act *a, const act_run *run, const wp_id *task, act_write *w,
                             size_t *n, wp_buf *vals)
{
    int64_t end = 0;
    if (!act_run_on(run, task))
        return WP_ERR_OK;
    return act_end_writes(a, run, a->now, true, w, n, vals, &end);
}

/* 3.4, 3.5: the write of `field` of `task`, whose value is all of `vals`,
   and the timer rule, one edit. */
static wp_err act_one_and_rule(const wp_act *a, const wp_id *task, const char *field, wp_buf *vals,
                               wp_act_result *result)
{
    act_run run;
    bool ok = false;
    wp_err e = act_own_run(a, &run, result, &ok);
    if (!ok)
        return e;
    act_write w[3];
    size_t n = 0;
    w[n++] = (act_write){*task, 17, field, {0, vals->len}};
    e = act_timer_rule(a, &run, task, w, &n, vals);
    if (e == WP_ERR_OK)
        e = act_edit(a, w, n, vals, (act_mode){true, false, false}, result);
    return e;
}

wp_err wp_actions_create_task(const wp_act *a, const uint8_t *text, size_t len, wp_date day,
                              int part, int prio, wp_act_result *result)
{
    WP_ASSERT(prio >= 0 && prio <= 3 && (part < 0 || prio == 0));
    wp_buf clean, vals;
    wp_buf_init(&clean);
    wp_buf_init(&vals);
    act_write w[5];
    size_t n = 0;
    wp_err e = wp_title_clean(&clean, text, len);
    if (e != WP_ERR_OK || clean.len == 0) {
        if (e == WP_ERR_OK)
            act_nothing(result);
        goto done;
    }
    /* 8.2, 8.3: the U of the title's key, computed before the edit. */
    bool ok = false;
    e = act_read(a, result, &ok);
    int usual = 0;
    bool has_usual = false;
    if (ok)
        e = act_key_usual(a, clean.data, clean.len, &usual, &has_usual);
    if (e != WP_ERR_OK || !ok)
        goto done;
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
    if (prio > 0) {
        w[n] = (act_write){id, 17, "prio", {vals.len, 0}};
        if ((e = wp_json_write_int(&vals, prio)) != WP_ERR_OK)
            goto done;
        w[n].value.len = vals.len - w[n].value.off;
        n++;
    }
    if (has_usual) { /* 7.1: fills and empties no slot (act_slot_field) */
        w[n] = (act_write){id, 17, "len", {vals.len, 0}};
        if ((e = wp_json_write_int(&vals, usual)) != WP_ERR_OK)
            goto done;
        w[n].value.len = vals.len - w[n].value.off;
        n++;
    }
    e = act_edit(a, w, n, &vals, (act_mode){true, true, false}, result);
done:
    wp_buf_free(&clean);
    wp_buf_free(&vals);
    return e;
}

wp_err wp_actions_add_suggestion(const wp_act *a, const uint8_t *title, size_t title_len,
                                 const char *icon, int len, wp_id *id, wp_act_result *result)
{
    /* 3.11: the U of the key of the title, computed before the edit, else the suggestion's. */
    int usual = 0;
    bool has_usual = false;
    wp_err e = act_key_usual(a, title, title_len, &usual, &has_usual);
    if (e != WP_ERR_OK)
        return e;
    if (has_usual)
        len = usual;
    wp_buf vals;
    wp_buf_init(&vals);
    act_write w[4];
    act_new_id(a, 't', id);
    w[0] = (act_write){*id, 17, "created", {vals.len, 0}};
    e = wp_json_write_int(&vals, a->now);
    w[0].value.len = vals.len;
    w[1] = (act_write){*id, 17, "title", {vals.len, 0}};
    if (e == WP_ERR_OK)
        e = act_put_string(&vals, title, title_len);
    w[1].value.len = vals.len - w[1].value.off;
    w[2] = (act_write){*id, 17, "icon", {vals.len, 0}};
    if (e == WP_ERR_OK)
        e = act_put_string(&vals, (const uint8_t *)icon, strlen(icon));
    w[2].value.len = vals.len - w[2].value.off;
    w[3] = (act_write){*id, 17, "len", {vals.len, 0}};
    if (e == WP_ERR_OK)
        e = wp_json_write_int(&vals, len);
    w[3].value.len = vals.len - w[3].value.off;
    if (e == WP_ERR_OK)
        e = act_edit(a, w, 4, &vals, (act_mode){false, true, false}, result);
    wp_buf_free(&vals);
    return e;
}

/* One write of `item` whose value is appended to `vals` by the caller after this call. */
static act_write *act_put_begin(act_write *w, size_t *n, const wp_id *item, const char *field,
                                const wp_buf *vals)
{
    w[*n] = (act_write){*item, 17, field, {vals->len, 0}};
    return &w[(*n)++];
}

static void act_put_end(act_write *w, const wp_buf *vals)
{
    w->value.len = vals->len - w->value.off;
}

wp_err wp_actions_add_save(const wp_act *a, const wp_addsheet *d, const uint8_t *title,
                           size_t title_len, int len, wp_act_result *result)
{
    WP_ASSERT(title_len > 0 && len >= 0 && len <= 1440);
    wp_buf vals;
    wp_buf_init(&vals);
    act_write *w = wp_arena_alloc(a->arena, (6 + 3 * d->step_count) * sizeof *w);
    if (w == NULL)
        return WP_ERR_NO_MEMORY;
    size_t n = 0;
    wp_id id;
    act_new_id(a, 't', &id);
    act_write *x = act_put_begin(w, &n, &id, "created", &vals);
    wp_err e = wp_json_write_int(&vals, a->now);
    act_put_end(x, &vals);
    x = act_put_begin(w, &n, &id, "title", &vals);
    if (e == WP_ERR_OK)
        e = act_put_string(&vals, title, title_len);
    act_put_end(x, &vals);
    x = act_put_begin(w, &n, &id, "icon", &vals);
    if (e == WP_ERR_OK)
        e = act_put_string(&vals, (const uint8_t *)d->icon, strlen(d->icon));
    act_put_end(x, &vals);
    x = act_put_begin(w, &n, &id, "prio", &vals);
    if (e == WP_ERR_OK)
        e = wp_json_write_int(&vals, d->prio);
    act_put_end(x, &vals);
    x = act_put_begin(w, &n, &id, "len", &vals);
    if (e == WP_ERR_OK)
        e = wp_json_write_int(&vals, len);
    act_put_end(x, &vals);
    if (d->on_day) {
        wp_place place = {true, d->day, d->part, d->start, a->now};
        x = act_put_begin(w, &n, &id, "place", &vals);
        if (e == WP_ERR_OK)
            e = wp_newvalue_place_json(&vals, &place);
        act_put_end(x, &vals);
    }
    for (size_t i = 0; i < d->step_count; i++) {
        wp_id step;
        act_new_id(a, 's', &step);
        x = act_put_begin(w, &n, &step, "task", &vals);
        if (e == WP_ERR_OK)
            e = act_put_string(&vals, (const uint8_t *)id.text, 17);
        act_put_end(x, &vals);
        x = act_put_begin(w, &n, &step, "title", &vals);
        if (e == WP_ERR_OK)
            e = act_put_string(&vals, d->steps[i].title.data, d->steps[i].title.len);
        act_put_end(x, &vals);
        x = act_put_begin(w, &n, &step, "pos", &vals);
        if (e == WP_ERR_OK)
            e = wp_json_write_int(&vals, (int64_t)i + 1);
        act_put_end(x, &vals);
    }
    if (e == WP_ERR_OK)
        e = act_edit(a, w, n, &vals, (act_mode){false, true, false}, result);
    wp_buf_free(&vals);
    return e;
}

wp_err wp_actions_delete_tasks(const wp_act *a, const wp_id *tasks, size_t n, wp_act_result *result)
{
    if (n == 0) {
        act_nothing(result);
        return WP_ERR_OK;
    }
    act_run run;
    bool ok = false;
    wp_err e = act_own_run(a, &run, result, &ok);
    if (!ok)
        return e;
    wp_buf vals;
    wp_buf_init(&vals);
    act_write *w = wp_arena_alloc(a->arena, (n + 2) * sizeof *w);
    e = w == NULL ? WP_ERR_NO_MEMORY : wp_buf_append_str(&vals, "true");
    size_t m = 0;
    for (size_t i = 0; e == WP_ERR_OK && i < n; i++) {
        w[m++] = (act_write){tasks[i], 17, "deleted", {0, 4}};
        /* The timer rule (3.5), once: a second delete of the same task
           finds the timer ended by this edit. */
        if (act_run_on(&run, &tasks[i])) {
            e = act_timer_rule(a, &run, &tasks[i], w, &m, &vals);
            run.running = false;
        }
    }
    if (e == WP_ERR_OK)
        e = act_edit(a, w, m, &vals, (act_mode){true, false, false}, result);
    wp_buf_free(&vals);
    return e;
}

wp_err wp_actions_set_title(const wp_act *a, const wp_id *task, const uint8_t *text, size_t len,
                            wp_act_result *result)
{
    wp_id item;
    bool ok = false;
    wp_err e = act_content(a, task, &item, result, &ok);
    return ok ? act_set_text(a, &item, "title", (act_mode){true, false, false}, text, len, result)
              : e;
}

/* 3.3 for a task, 3.8 for a step (D-I-1): `icon` of the item. */
static wp_err act_set_icon(const wp_act *a, const wp_id *item, int icon, wp_act_result *result)
{
    wp_buf vals;
    wp_buf_init(&vals);
    const char *name = wp_values_icon_name(icon);
    wp_err e = act_put_string(&vals, (const uint8_t *)name, strlen(name));
    if (e == WP_ERR_OK)
        e = act_one(a, item, "icon", &vals, result);
    wp_buf_free(&vals);
    return e;
}

wp_err wp_actions_set_icon(const wp_act *a, const wp_id *task, int icon, wp_act_result *result)
{
    wp_id item;
    bool ok = false;
    wp_err e = act_content(a, task, &item, result, &ok);
    return ok ? act_set_icon(a, &item, icon, result) : e;
}

wp_err wp_actions_set_priority(const wp_act *a, const wp_id *task, int prio, wp_act_result *result)
{
    wp_id item;
    bool ok = false;
    wp_err e = act_content(a, task, &item, result, &ok);
    return ok ? act_set_int(a, &item, "prio", prio, result) : e;
}

wp_err wp_actions_set_length(const wp_act *a, const wp_id *task, int64_t minutes,
                             wp_act_result *result)
{
    wp_id item;
    bool ok = false;
    wp_err e = act_content(a, task, &item, result, &ok);
    return ok ? act_set_int(a, &item, "len", wp_newvalue_minutes(minutes), result) : e;
}

wp_err wp_actions_use_usual(const wp_act *a, const wp_id *task, int minutes, wp_act_result *result)
{
    return act_set_int(a, task, "len", minutes, result);
}

wp_err wp_actions_keep_length(const wp_act *a, const wp_id *task, int minutes,
                              wp_act_result *result)
{
    return act_set_int(a, task, "kept", minutes, result);
}

wp_err wp_actions_tick(const wp_act *a, const wp_id *task, wp_act_result *result)
{
    wp_buf vals;
    wp_buf_init(&vals);
    wp_err e = wp_json_write_int(&vals, a->now);
    if (e == WP_ERR_OK)
        e = act_one_and_rule(a, task, "done", &vals, result);
    wp_buf_free(&vals);
    return e;
}

wp_err wp_actions_untick(const wp_act *a, const wp_id *task, wp_act_result *result)
{
    return act_set_raw(a, task, "done", "null", result);
}

wp_err wp_actions_delete_task(const wp_act *a, const wp_id *task, wp_act_result *result)
{
    wp_buf vals;
    wp_buf_init(&vals);
    wp_err e = wp_buf_append_str(&vals, "true");
    if (e == WP_ERR_OK)
        e = act_one_and_rule(a, task, "deleted", &vals, result);
    wp_buf_free(&vals);
    return e;
}

wp_err wp_actions_start_timer(const wp_act *a, const wp_id *task, wp_act_result *result)
{
    bool ok = false;
    wp_err e = act_read(a, result, &ok);
    if (!ok)
        return e;
    act_run run;
    e = act_own_run(a, &run, result, &ok);
    if (!ok)
        return e;
    const size_t t = wp_items_task(a->items, (const uint8_t *)task->text, 17);
    if (t == SIZE_MAX || !a->items->tasks[t].visible || a->items->tasks[t].done ||
        act_run_on(&run, task)) {
        act_nothing(result);
        return WP_ERR_OK;
    }
    /* E of 6.1, "including the one written by this edit". */
    int64_t last = a->items->own_last_end;
    act_write w[3];
    size_t n = 0;
    wp_buf vals;
    wp_buf_init(&vals);
    if (run.running) {
        int64_t end = 0;
        e = act_end_writes(a, &run, a->now, false, w, &n, &vals, &end);
        if (n > 0 && end > last)
            last = end;
    }
    const wp_task_rec *rec = &a->items->tasks[t];
    if (e == WP_ERR_OK && act_is_occurrence(rec)) {
        /* 2.7: a timer started on an occurrence writes its `occ` right before the `run`. */
        w[n] = (act_write){*task, 17, "occ", {vals.len, 0}};
        e = act_occ_json(&vals, &a->items->tasks[rec->series_index].id, rec->rule_day);
        w[n].value.len = vals.len - w[n].value.off;
        n++;
    }
    if (e == WP_ERR_OK) {
        w[n] = (act_write){act_run_item(a), 17, "run", {vals.len, 0}};
        e = wp_timer_run_json(&vals, (const uint8_t *)task->text, 17,
                              a->now > last ? a->now : last);
        w[n].value.len = vals.len - w[n].value.off;
        n++;
    }
    if (e == WP_ERR_OK)
        e = act_edit(a, w, n, &vals, (act_mode){true, false, false}, result);
    wp_buf_free(&vals);
    return e;
}

/* 6.2: end `run` with wanted end `x`, one edit. */
static wp_err act_end(const wp_act *a, const act_run *run, int64_t x, act_mode mode,
                      wp_act_result *result)
{
    act_write w[2];
    size_t n = 0;
    int64_t end = 0;
    wp_buf vals;
    wp_buf_init(&vals);
    wp_err e = act_end_writes(a, run, x, true, w, &n, &vals, &end);
    if (e == WP_ERR_OK)
        e = act_edit(a, w, n, &vals, mode, result);
    wp_buf_free(&vals);
    return e;
}

wp_err wp_actions_stop_timer(const wp_act *a, wp_act_result *result)
{
    act_run run;
    bool ok = false;
    wp_err e = act_own_run(a, &run, result, &ok);
    if (!ok)
        return e;
    if (!run.running) {
        act_nothing(result);
        return WP_ERR_OK;
    }
    return act_end(a, &run, a->now, (act_mode){true, false, false}, result);
}

wp_err wp_actions_save_minutes(const wp_act *a, int64_t minutes, wp_act_result *result)
{
    act_run run;
    bool ok = false;
    wp_err e = act_own_run(a, &run, result, &ok);
    if (!ok)
        return e;
    if (!run.running || minutes < 0 || minutes > wp_timertext_elapsed(a->now, run.start)) {
        act_nothing(result);
        return WP_ERR_OK;
    }
    return act_end(a, &run, run.start + minutes * 60000, (act_mode){true, false, false}, result);
}

wp_err wp_actions_save_typed(const wp_act *a, const wp_id *task, int64_t minutes,
                             wp_act_result *result)
{
    bool ok = false;
    wp_err e = act_read(a, result, &ok);
    if (!ok)
        return e;
    act_run run;
    e = act_own_run(a, &run, result, &ok);
    if (!ok)
        return e;
    const size_t t = wp_items_task(a->items, (const uint8_t *)task->text, 17);
    if (t == SIZE_MAX || minutes < 1 || minutes > 1440 ||
        !wp_notes_untimed(&a->items->tasks[t], a->today_start, run.running ? run.task : NULL,
                          run.task_len)) {
        act_nothing(result);
        return WP_ERR_OK;
    }
    const int64_t done = a->items->tasks[t].done_at;
    const int64_t start = done > minutes * 60000 ? done - minutes * 60000 : 0;
    if (start == done) {
        act_nothing(result);
        return WP_ERR_OK;
    }
    wp_id seg;
    act_new_id(a, 'g', &seg);
    wp_buf vals;
    wp_buf_init(&vals);
    e = wp_timer_seg_json(&vals, (const uint8_t *)task->text, 17, a->store->install_id, start, done,
                          true);
    if (e == WP_ERR_OK) {
        act_write w = {seg, 17, "seg", {0, vals.len}};
        e = act_edit(a, &w, 1, &vals, (act_mode){true, false, true}, result);
    }
    wp_buf_free(&vals);
    return e;
}

wp_err wp_actions_after_read_pass(const wp_act *a, wp_act_result *result)
{
    act_nothing(result);
    wp_err e = wp_items_get(a->items, a->store);
    if (e != WP_ERR_OK)
        return e;
    act_run run;
    memset(&run, 0, sizeof run);
    e = wp_ownrun_get(a->store, a->arena, &run.running, &run.task, &run.task_len, &run.start);
    if (e != WP_ERR_OK || !run.running)
        return e;
    const size_t t = wp_items_task(a->items, run.task, run.task_len);
    int64_t x = a->now; /* rule 2 */
    if (t != SIZE_MAX && a->items->tasks[t].done) {
        x = a->items->tasks[t].done_at; /* rule 1 */
    } else if (t != SIZE_MAX && a->items->tasks[t].visible) {
        bool found = false;
        e = wp_timer_newer_run(a->store, a->arena, &found, &x); /* rule 3 */
        if (e != WP_ERR_OK || !found)
            return e;
    }
    return act_end(a, &run, x, (act_mode){false, false, false}, result);
}

/* The cards target `to` shows (3.6): the whole To-do list (4.1) or one part of a day (4.2), as
   indices into the snapshot's tasks, in a->arena. */
static wp_err act_target(const wp_act *a, const wp_actions_target *to, const size_t **shown,
                         size_t *n)
{
    const wp_items *it = a->items;
    if (!to->on_day) {
        wp_lists_group groups[WP_LISTS_TODO_GROUPS];
        wp_err e = wp_lists_todo(it->tasks, it->task_count, a->today_start, a->arena, groups);
        if (e != WP_ERR_OK)
            return e;
        /* The groups are runs of one array, prio 3 first, "Done" last (lists.h). */
        *shown = groups[0].task;
        *n = 0;
        for (int g = 0; g < WP_LISTS_TODO_GROUPS; g++)
            *n += groups[g].count;
        return WP_ERR_OK;
    }
    wp_lists_part parts[4];
    wp_err e = wp_lists_day(it->tasks, it->task_count, to->day, a->arena, parts);
    if (e != WP_ERR_OK)
        return e;
    *shown = parts[to->part].task;
    *n = parts[to->part].count;
    return WP_ERR_OK;
}

/* 3.6, a drop at a position whose new place has no start: the writes of `place` (when
   `write_place`) and of `pos` for the new hand list.  *same: nothing to do. */
static wp_err act_hand(const wp_act *a, const wp_id *task, const wp_actions_target *to,
                       const wp_id *before, bool write_place, const wp_place *next,
                       wp_act_result *result)
{
    const wp_items *it = a->items;
    const size_t ti = wp_items_task(it, (const uint8_t *)task->text, 17);
    const size_t *shown = NULL;
    size_t n = 0;
    wp_err e = act_target(a, to, &shown, &n);
    if (e != WP_ERR_OK)
        return e;
    bool *hand = wp_arena_alloc(a->arena, (n + 1) * sizeof *hand);
    size_t *order = wp_arena_alloc(a->arena, (n + 1) * sizeof *order);
    act_write *w = wp_arena_alloc(a->arena, (n + 2) * sizeof *w);
    if (hand == NULL || order == NULL || w == NULL)
        return WP_ERR_NO_MEMORY;
    const int prio = ti == SIZE_MAX ? 0 : it->tasks[ti].prio;
    size_t self = n, at = before == NULL ? n : SIZE_MAX;
    for (size_t i = 0; i < n; i++) {
        const wp_task_rec *t = &it->tasks[shown[i]];
        hand[i] = to->on_day ? t->place.start < 0 : t->prio == prio;
        if (shown[i] == ti)
            self = i;
        if (before != NULL && strcmp(t->id.text, before->text) == 0)
            at = i;
    }
    size_t count = 0;
    if (at == SIZE_MAX || !wp_newvalue_hand_order(n, hand, self, at, order, &count)) {
        act_nothing(result); /* 0.1: the card it was dropped before is gone */
        return WP_ERR_OK;
    }
    wp_buf vals;
    wp_buf_init(&vals);
    size_t m = 0;
    if (write_place) {
        w[m] = (act_write){*task, 17, "place", {vals.len, 0}};
        e = wp_newvalue_place_json(&vals, next);
        w[m].value.len = vals.len - w[m].value.off;
        m++;
    }
    for (size_t j = 0; j < count && e == WP_ERR_OK; j++) {
        w[m] = (act_write){
            order[j] == n ? *task : it->tasks[shown[order[j]]].id, 17, "pos", {vals.len, 0}};
        e = wp_json_write_int(&vals, (int64_t)j + 1);
        w[m].value.len = vals.len - w[m].value.off;
        m++;
    }
    if (e == WP_ERR_OK)
        e = act_edit(a, w, m, &vals, (act_mode){true, false, false}, result);
    wp_buf_free(&vals);
    return e;
}

/* The writes `place`, then `pos = 0` (3.6 with no position, 5.6). */
static wp_err act_place_and_pos0(const wp_act *a, const wp_id *task, const wp_place *place,
                                 wp_act_result *result)
{
    wp_buf vals;
    wp_buf_init(&vals);
    act_write w[2];
    w[0] = (act_write){*task, 17, "place", {0, 0}};
    wp_err e = wp_newvalue_place_json(&vals, place);
    w[0].value.len = vals.len;
    w[1] = (act_write){*task, 17, "pos", {vals.len, 0}};
    if (e == WP_ERR_OK)
        e = wp_buf_append_byte(&vals, '0');
    w[1].value.len = vals.len - w[1].value.off;
    if (e == WP_ERR_OK)
        e = act_edit(a, w, 2, &vals, (act_mode){true, false, false}, result);
    wp_buf_free(&vals);
    return e;
}

wp_err wp_actions_put(const wp_act *a, const wp_id *task, const wp_actions_target *to,
                      bool positioned, const wp_id *before, wp_act_result *result)
{
    bool ok;
    wp_err e = act_read(a, result, &ok);
    if (!ok)
        return e;
    wp_place current = act_place(a, task);
    const wp_task_rec *rec = act_rec(a, task);
    if (act_is_occurrence(rec)) {
        if (!to->on_day) { /* 3.6: never on the To-do list */
            act_nothing(result);
            return WP_ERR_OK;
        }
        if (!positioned && !rec->own_place && wp_day_compare(to->day, current.day) == 0 &&
            to->part != current.part) {
            /* 3.6: the part of an occurrence that follows its series is the series'. */
            const wp_task_rec *s = &a->items->tasks[rec->series_index];
            wp_place place = s->place;
            place.part = to->part;
            if (place.start >= 0 && wp_values_part_of(place.start) != to->part)
                place.start = -1;
            const wp_id series = s->id;
            return act_set_place(a, &series, &place, result);
        }
    }
    wp_place next;
    memset(&next, 0, sizeof next);
    next.start = -1;
    bool there = !current.on_day;
    if (to->on_day) {
        wp_newvalue_put_on_day(&current, to->day, to->part, a->now, &there, &next);
        if (there)
            next = current;
    }
    if (!positioned || next.start >= 0) {
        if (there) {
            act_nothing(result);
            return WP_ERR_OK;
        }
        return act_place_and_pos0(a, task, &next, result);
    }
    return act_hand(a, task, to, before, !there, &next, result);
}

wp_err wp_actions_put_on_todo(const wp_act *a, const wp_id *task, wp_act_result *result)
{
    const wp_actions_target to = {false, {0, 0, 0}, 0};
    return wp_actions_put(a, task, &to, false, NULL, result);
}

wp_err wp_actions_put_on_day(const wp_act *a, const wp_id *task, wp_date day, int part,
                             wp_act_result *result)
{
    const wp_actions_target to = {true, day, part};
    return wp_actions_put(a, task, &to, false, NULL, result);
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
    const wp_task_rec *rec = act_rec(a, task);
    if (act_is_occurrence(rec) && !rec->own_place) {
        /* 3.7: an occurrence that follows its series sets the series' place. */
        const wp_task_rec *s = &a->items->tasks[rec->series_index];
        if (s->place.on_day) {
            const wp_place next = wp_newvalue_start(&s->place, start);
            const wp_id series = s->id;
            return act_set_place(a, &series, &next, result);
        }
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
    const wp_id owner =
        ti == SIZE_MAX ? *task : a->items->tasks[wp_items_step_owner(a->items, ti)].id;
    if (ti != SIZE_MAX) {
        const size_t *order;
        size_t count;
        if ((e = wp_lists_steps(a->items->steps, a->items->step_count,
                                wp_items_step_owner(a->items, ti), a->arena, &order, &count)) !=
            WP_ERR_OK)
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
    if ((e = act_put_string(&vals, (const uint8_t *)owner.text, 17)) != WP_ERR_OK)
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
    e = act_edit(a, w, 3, &vals, (act_mode){true, false, false}, result);
done:
    wp_buf_free(&clean);
    wp_buf_free(&vals);
    return e;
}

wp_err wp_actions_rename_step(const wp_act *a, const wp_id *step, const uint8_t *text, size_t len,
                              wp_act_result *result)
{
    return act_set_text(a, step, "title", (act_mode){true, false, false}, text, len, result);
}

wp_err wp_actions_set_step_icon(const wp_act *a, const wp_id *step, int icon, wp_act_result *result)
{
    return act_set_icon(a, step, icon, result);
}

wp_err wp_actions_tick_step(const wp_act *a, const wp_id *step, wp_act_result *result)
{
    return act_set_raw(a, step, "done", "true", result);
}

wp_err wp_actions_untick_step(const wp_act *a, const wp_id *step, wp_act_result *result)
{
    return act_set_raw(a, step, "done", "false", result);
}

wp_err wp_actions_tick_step_of(const wp_act *a, const wp_id *task, const wp_id *step, bool done,
                               wp_act_result *result)
{
    bool ok;
    wp_err e = act_read(a, result, &ok);
    if (!ok)
        return e;
    const char *value = done ? "true" : "false";
    /* 2.7: on an occurrence, its tick of the step (the field named by the step id). */
    if (act_is_occurrence(act_rec(a, task)))
        return act_set_raw(a, task, step->text, value, result);
    return act_set_raw(a, step, "done", value, result);
}

/* Append {"every":e,"until":u} (2.1). */
static wp_err act_repeat_json(wp_buf *out, wp_repeat every, const wp_date *until)
{
    const char *name = wp_repeat_every_name(every);
    wp_err e = wp_buf_append_str(out, "{\"every\":");
    if (e == WP_ERR_OK)
        e = wp_json_write_string(out, (const uint8_t *)name, strlen(name));
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(out, ",\"until\":");
    if (e == WP_ERR_OK && until == NULL)
        e = wp_buf_append_str(out, "null");
    else if (e == WP_ERR_OK) {
        char text[11];
        wp_day_format(*until, text);
        e = wp_json_write_string(out, (const uint8_t *)text, 10);
    }
    if (e == WP_ERR_OK)
        e = wp_buf_append_byte(out, '}');
    return e;
}

wp_err wp_actions_set_repeat(const wp_act *a, const wp_id *task, wp_repeat every,
                             wp_act_result *result)
{
    bool ok;
    wp_err e = act_read(a, result, &ok);
    if (!ok)
        return e;
    act_run run;
    e = act_own_run(a, &run, result, &ok);
    if (!ok)
        return e;
    const wp_items *it = a->items;
    const size_t ti = wp_items_task(it, (const uint8_t *)task->text, 17);
    const wp_task_rec *t = ti == SIZE_MAX ? NULL : &it->tasks[ti];
    wp_buf vals;
    wp_buf_init(&vals);
    if (act_is_occurrence(t)) {
        /* 3.13 on an occurrence: the series' repeat; Never stops it after this one. */
        const wp_task_rec *s = &it->tasks[t->series_index];
        const wp_id series = s->id;
        if (every == WP_REPEAT_NEVER)
            e = act_repeat_json(&vals, s->repeat.every, &t->rule_day);
        else
            e = act_repeat_json(&vals, every, NULL);
        if (e == WP_ERR_OK)
            e = act_one(a, &series, "repeat", &vals, result);
        wp_buf_free(&vals);
        return e;
    }
    if (t == NULL || every == WP_REPEAT_NEVER || !t->place.on_day) {
        act_nothing(result);
        return WP_ERR_OK;
    }
    /* A task becomes a series; its first occurrence takes its done, pos and ticks. */
    const size_t *order = NULL;
    size_t count = 0;
    e = wp_lists_steps(it->steps, it->step_count, ti, a->arena, &order, &count);
    act_write *w = e == WP_ERR_OK ? wp_arena_alloc(a->arena, (count + 6) * sizeof *w) : NULL;
    if (e == WP_ERR_OK && w == NULL)
        e = WP_ERR_NO_MEMORY;
    wp_id first;
    wp_repeat_occ_id(task, t->place.day, &first);
    size_t n = 0;
    if (e == WP_ERR_OK) {
        w[n] = (act_write){*task, 17, "repeat", {vals.len, 0}};
        e = act_repeat_json(&vals, every, NULL);
        w[n].value.len = vals.len - w[n].value.off;
        n++;
    }
    if (e == WP_ERR_OK) {
        w[n] = (act_write){first, 17, "occ", {vals.len, 0}};
        e = act_occ_json(&vals, task, t->place.day);
        w[n].value.len = vals.len - w[n].value.off;
        n++;
    }
    if (e == WP_ERR_OK) {
        w[n] = (act_write){first, 17, "done", {vals.len, 0}};
        e = t->done ? wp_json_write_int(&vals, t->done_at) : wp_buf_append_str(&vals, "null");
        w[n].value.len = vals.len - w[n].value.off;
        n++;
    }
    if (e == WP_ERR_OK) {
        w[n] = (act_write){first, 17, "pos", {vals.len, 0}};
        e = wp_json_write_int(&vals, t->pos);
        w[n].value.len = vals.len - w[n].value.off;
        n++;
    }
    for (size_t k = 0; k < count && e == WP_ERR_OK; k++) {
        const wp_step_rec *st = &it->steps[order[k]];
        if (!st->done)
            continue;
        w[n] = (act_write){first, 17, st->id.text, {vals.len, 0}};
        e = wp_buf_append_str(&vals, "true");
        w[n].value.len = vals.len - w[n].value.off;
        n++;
    }
    /* The timer rule: a timer on the task ends; it does not go on on the
       first occurrence (docs/PLAN.md "Repeating tasks", question 5). */
    if (e == WP_ERR_OK)
        e = act_timer_rule(a, &run, task, w, &n, &vals);
    if (e == WP_ERR_OK)
        e = act_edit(a, w, n, &vals, (act_mode){true, false, false}, result);
    wp_buf_free(&vals);
    return e;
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
        e = act_edit(a, w, n, &vals, (act_mode){true, false, false}, result);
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
        e = act_edit(a, &w, 1, &vals, (act_mode){true, false, false}, result);
    }
    wp_buf_free(&vals);
    return e;
}

wp_err wp_actions_device_name(const wp_act *a, const uint8_t *text, size_t len,
                              wp_act_result *result)
{
    wp_id device;
    memset(&device, 0, sizeof device);
    device.text[0] = 'd';
    memcpy(device.text + 1, a->store->install_id, 16);
    /* 1.12 step 1 drops a name equal to the raw value, which is the effective one whenever
       the cleaned name equals that (an empty name is not written). */
    return act_set_text(a, &device, "name", (act_mode){false, false, false}, text, len, result);
}

wp_err wp_actions_move_to_next_day(const wp_act *a, const wp_id *task, wp_date day,
                                   wp_act_result *result)
{
    bool ok;
    wp_err e = act_read(a, result, &ok);
    if (!ok)
        return e;
    bool running = false;
    const uint8_t *run_task = NULL;
    size_t run_len = 0;
    int64_t start = 0;
    e = wp_ownrun_get(a->store, a->arena, &running, &run_task, &run_len, &start);
    if (e == WP_ERR_CACHE) { /* 1.9 */
        a->store->due = WP_DUE_REBUILD;
        act_nothing(result);
        return wp_store_after_action(a->store);
    }
    if (e != WP_ERR_OK)
        return e;
    const wp_items *it = a->items;
    const wp_offers_offer *list = NULL;
    size_t count = 0;
    e = wp_offers_list(it->tasks, it->task_count, it->budget, day, a->today,
                       running ? run_task : NULL, run_len, a->arena, &list, &count);
    if (e != WP_ERR_OK)
        return e;
    size_t ti = wp_items_task(it, (const uint8_t *)task->text, 17);
    wp_date next;
    if (ti == SIZE_MAX || !wp_offers_has(list, count, it->tasks, task) ||
        !wp_day_next(day, &next)) {
        act_nothing(result);
        return WP_ERR_OK;
    }
    wp_place place = {true, next, it->tasks[ti].place.part, -1, a->now};
    return act_place_and_pos0(a, task, &place, result);
}

wp_err wp_actions_undo(const wp_act *a, const wp_id *task, wp_undo_field field,
                       wp_act_result *result)
{
    act_nothing(result);
    const wp_undo_slot *slot = wp_undo_find(a->undo, task, field);
    if (slot == NULL)
        return WP_ERR_OK;
    bool offered = false;
    if (wp_store_ensure_cache(a->store) != WP_ERR_OK)
        return WP_ERR_NO_MEMORY;
    wp_err e = a->store->cache == NULL
                   ? WP_ERR_OK
                   : wp_undo_offered(a->undo, a->store->cache, task, field, a->arena, &offered);
    if (e == WP_ERR_CACHE) { /* 1.9 */
        a->store->due = WP_DUE_REBUILD;
        act_nothing(result);
        return wp_store_after_action(a->store);
    }
    if (e != WP_ERR_OK)
        return e;
    if (!offered) {
        act_nothing(result);
        return WP_ERR_OK;
    }
    /* The slot may move: its `before` is copied first, written as 1.12
       step 4 asks (it is the effective value as some line wrote it, whose
       members and escapes may be in another form). */
    wp_buf vals;
    wp_buf_init(&vals);
    wp_json_doc doc;
    bool valid = false;
    e = wp_json_parse(slot->value.data, slot->before_len, a->arena, &valid, &doc);
    if (e == WP_ERR_OK)
        e = valid ? wp_json_write_node(&vals, &doc, 0)
                  : wp_buf_append(&vals, slot->value.data, slot->before_len);
    if (e == WP_ERR_OK) {
        act_write w = {*task, 17, wp_undo_field_name(field), {0, vals.len}};
        e = act_edit(a, &w, 1, &vals, (act_mode){false, false, false}, result);
        if (result->edited &&
            (result->outcome == WP_EDITS_WRITTEN || result->outcome == WP_EDITS_DROPPED))
            wp_undo_remove(a->undo, task, field);
    }
    wp_buf_free(&vals);
    return e;
}
