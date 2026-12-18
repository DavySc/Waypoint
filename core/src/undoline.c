#include "undoline.h"

#include <string.h>

#include "day.h"
#include "err.h"
#include "fmt.h"
#include "json.h"
#include "record.h"
#include "stamp.h"
#include "values.h"

#define ID_LEN 17

/* The i-th slot of `undo`, in the order undo.c keeps them (task, then field). */
static const wp_undo_slot *slot_at(const wp_undo_slots *undo, size_t i)
{
    return (const wp_undo_slot *)undo->slots.data + i;
}

/* Not shown: every field zero and no text. */
static void hide(wp_undoline *out)
{
    memset(out, 0, sizeof *out);
}

/* Shows the line `b` for `slot`.  The text is copied into `arena` with a NUL
   after it, so *out is written only when every allocation succeeded. */
static wp_err show(const wp_undo_slot *slot, const wp_buf *b, wp_arena *arena, wp_undoline *out)
{
    char *text = wp_arena_alloc(arena, b->len + 1);
    if (text == NULL)
        return WP_ERR_NO_MEMORY;
    if (b->len > 0) /* MEM-6 */
        memcpy(text, b->data, b->len);
    text[b->len] = '\0';
    out->shown = true;
    out->task = slot->task;
    out->field = slot->field;
    out->stamp = slot->stamp;
    out->text = text;
    return WP_ERR_OK;
}

/* The place of a `place` value (2.1) given as the JSON text `json`: *place
   with on_day false for null.  The decoding is the record module's (ARCH-1). */
static wp_err decode_place(const uint8_t *json, size_t len, wp_arena *arena, wp_place *place)
{
    wp_json_doc doc;
    bool valid = false;
    wp_err e = wp_json_parse(json, len, arena, &valid, &doc);
    if (e != WP_ERR_OK)
        return e;
    WP_ASSERT(valid);
    wp_task_rec rec;
    wp_record_task_init(&rec, "t0000000000000000");
    e = wp_record_task_set(&rec, (const uint8_t *)"place", 5, &doc, 0, arena);
    if (e == WP_ERR_OK)
        *place = rec.place;
    return e;
}

wp_err wp_undoline_length(const wp_undo_slots *undo, wp_cache *cache, const wp_items *items,
                          size_t t, wp_arena *arena, wp_undoline *out)
{
    const wp_task_rec *task = &items->tasks[t];
    if (!task->visible) {
        hide(out);
        return WP_ERR_OK;
    }
    /* 7.5: the offer on an occurrence's card is its series' slot (2.7). */
    const wp_id *of = task->occurrence ? &items->tasks[task->series_index].id : &task->id;
    const wp_undo_slot *slot = wp_undo_find(undo, of, WP_UNDO_LENGTH);
    bool offered = false;
    if (slot != NULL) {
        wp_err e = wp_undo_offered(undo, cache, of, WP_UNDO_LENGTH, arena, &offered);
        if (e != WP_ERR_OK)
            return e;
    }
    if (!offered) {
        hide(out);
        return WP_ERR_OK;
    }
    /* `before` is an integer (0.6) of the slot's value; the slot holds it as JSON text. */
    wp_json_doc doc;
    bool valid = false;
    wp_err e = wp_json_parse(slot->value.data, slot->before_len, arena, &valid, &doc);
    if (e != WP_ERR_OK)
        return e;
    WP_ASSERT(valid);
    int64_t before = 0;
    const bool is_int = wp_values_int(&doc, 0, &before);
    WP_ASSERT(is_int);

    wp_buf b;
    wp_buf_init(&b);
    if (before == 0) {
        e = wp_buf_append_str(&b, "Changed from no length");
    } else {
        e = wp_buf_append_str(&b, "Changed from ");
        if (e == WP_ERR_OK)
            e = wp_fmt_minutes(&b, before);
    }
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(&b, WP_TEXT_SEPARATOR "Undo");
    if (e == WP_ERR_OK)
        e = show(slot, &b, arena, out);
    if (e == WP_ERR_OK)
        out->task = task->id; /* the card's task: wp_undo maps it to the slot */
    wp_buf_free(&b);
    return e;
}

wp_err wp_undoline_moved(const wp_undo_slots *undo, wp_cache *cache, const wp_items *items,
                         bool on_day, wp_date day, wp_arena *arena, wp_undoline *out)
{
    /* The offer with the greatest stamp among those that left `day` (or the
       To-do list) for a visible task.  One scan of the slots (PERF-2). */
    const wp_undo_slot *best = NULL;
    size_t best_task = 0;
    for (size_t i = 0; i < undo->count; i++) {
        const wp_undo_slot *s = slot_at(undo, i);
        if (s->field != WP_UNDO_PLACE)
            continue;
        if (best != NULL && wp_stamp_cmp(&s->stamp, &best->stamp) <= 0)
            continue;
        size_t k = wp_items_task(items, (const uint8_t *)s->task.text, ID_LEN);
        if (k == SIZE_MAX || !items->tasks[k].visible)
            continue;
        wp_place before;
        wp_err e = decode_place(s->value.data, s->before_len, arena, &before);
        if (e != WP_ERR_OK)
            return e;
        const bool left =
            on_day ? before.on_day && wp_day_compare(before.day, day) == 0 : !before.on_day;
        if (!left)
            continue;
        bool offered = false;
        e = wp_undo_offered(undo, cache, &s->task, WP_UNDO_PLACE, arena, &offered);
        if (e != WP_ERR_OK)
            return e;
        if (offered) {
            best = s;
            best_task = k;
        }
    }
    if (best == NULL) {
        hide(out);
        return WP_ERR_OK;
    }

    wp_place after;
    wp_err e = decode_place(best->value.data + best->before_len, best->value.len - best->before_len,
                            arena, &after);
    if (e != WP_ERR_OK)
        return e;
    const wp_task_rec *task = &items->tasks[best_task];
    const char *to = after.on_day ? wp_day_weekday_name(wp_day_weekday(after.day)) : "To-do";

    wp_buf b;
    wp_buf_init(&b);
    e = wp_buf_append_str(&b, "Moved ");
    if (e == WP_ERR_OK)
        e = wp_buf_append(&b, task->title, task->title_len);
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(&b, " to ");
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(&b, to);
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(&b, WP_TEXT_SEPARATOR "Undo");
    if (e == WP_ERR_OK)
        e = show(best, &b, arena, out);
    wp_buf_free(&b);
    return e;
}

wp_err wp_undoline_deleted(const wp_undo_slots *undo, wp_cache *cache, const wp_items *items,
                           wp_arena *arena, wp_undoline *out)
{
    /* The delete on offer with the greatest stamp whose `before` is false (7.5).
       The task need not be visible. */
    const wp_undo_slot *best = NULL;
    for (size_t i = 0; i < undo->count; i++) {
        const wp_undo_slot *s = slot_at(undo, i);
        if (s->field != WP_UNDO_DELETED)
            continue;
        if (best != NULL && wp_stamp_cmp(&s->stamp, &best->stamp) <= 0)
            continue;
        wp_json_doc doc;
        bool valid = false;
        wp_err e = wp_json_parse(s->value.data, s->before_len, arena, &valid, &doc);
        if (e != WP_ERR_OK)
            return e;
        WP_ASSERT(valid);
        if (doc.nodes[0].kind != WP_JSON_FALSE)
            continue;
        bool offered = false;
        e = wp_undo_offered(undo, cache, &s->task, WP_UNDO_DELETED, arena, &offered);
        if (e != WP_ERR_OK)
            return e;
        if (offered)
            best = s;
    }
    if (best == NULL) {
        hide(out);
        return WP_ERR_OK;
    }

    /* The effective title from the snapshot; "" when the snapshot has no record of it. */
    static const uint8_t none[1] = {0};
    const uint8_t *title = none;
    size_t title_len = 0;
    size_t k = wp_items_task(items, (const uint8_t *)best->task.text, ID_LEN);
    if (k != SIZE_MAX) {
        title = items->tasks[k].title;
        title_len = items->tasks[k].title_len;
    }

    wp_buf b;
    wp_buf_init(&b);
    wp_err e = wp_buf_append_str(&b, "Deleted ");
    if (e == WP_ERR_OK)
        e = wp_buf_append(&b, title, title_len);
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(&b, WP_TEXT_SEPARATOR "Undo");
    if (e == WP_ERR_OK)
        e = show(best, &b, arena, out);
    wp_buf_free(&b);
    return e;
}

/* The segment 6.6 wrote, the `after` of a WP_UNDO_SEGMENT slot, decoded by the record module
   (ARCH-1). */
static wp_err typed_after(const wp_undo_slot *s, wp_arena *arena, wp_seg_rec *seg)
{
    wp_json_doc doc;
    bool valid = false;
    wp_err e = wp_json_parse(s->value.data + s->before_len, s->value.len - s->before_len, arena,
                             &valid, &doc);
    if (e != WP_ERR_OK)
        return e;
    WP_ASSERT(valid);
    bool present = false;
    e = wp_record_seg_set(seg, &present, &doc, 0, arena);
    WP_ASSERT(e != WP_ERR_OK || present);
    return e;
}

wp_err wp_undoline_typed_task(const wp_undo_slots *undo, const wp_id *segment,
                              const wp_items *items, wp_arena *arena, size_t *t)
{
    *t = SIZE_MAX;
    const wp_undo_slot *slot = wp_undo_find(undo, segment, WP_UNDO_SEGMENT);
    if (slot == NULL)
        return WP_ERR_OK;
    wp_seg_rec seg;
    wp_err e = typed_after(slot, arena, &seg);
    if (e == WP_ERR_OK)
        *t = wp_items_task(items, seg.task, seg.task_len);
    return e;
}

wp_err wp_undoline_typed(const wp_undo_slots *undo, wp_cache *cache, const wp_items *items,
                         size_t t, wp_arena *arena, wp_undoline *out)
{
    const wp_task_rec *task = &items->tasks[t];
    WP_ASSERT(task->visible); /* the task of a card shown */
    /* The typed segment of this task on offer with the greatest stamp (7.5). */
    const wp_undo_slot *best = NULL;
    int64_t minutes = 0;
    for (size_t i = 0; i < undo->count; i++) {
        const wp_undo_slot *s = slot_at(undo, i);
        if (s->field != WP_UNDO_SEGMENT ||
            (best != NULL && wp_stamp_cmp(&s->stamp, &best->stamp) <= 0))
            continue;
        wp_seg_rec seg;
        wp_err e = typed_after(s, arena, &seg);
        if (e != WP_ERR_OK)
            return e;
        WP_ASSERT(seg.task_len == ID_LEN); /* the segment 6.6 wrote names a task */
        if (memcmp(seg.task, task->id.text, ID_LEN) != 0)
            continue;
        bool offered = false;
        e = wp_undo_offered(undo, cache, &s->task, WP_UNDO_SEGMENT, arena, &offered);
        if (e != WP_ERR_OK)
            return e;
        if (offered) {
            best = s;
            minutes = (seg.end - seg.start) / 60000;
        }
    }
    if (best == NULL) {
        hide(out);
        return WP_ERR_OK;
    }
    wp_buf b;
    wp_buf_init(&b);
    wp_err e = wp_buf_append_str(&b, "Saved ");
    if (e == WP_ERR_OK)
        e = wp_fmt_minutes(&b, minutes);
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(&b, WP_TEXT_SEPARATOR "Undo");
    if (e == WP_ERR_OK)
        e = show(best, &b, arena, out);
    wp_buf_free(&b);
    return e;
}
