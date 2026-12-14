#include "undo.h"

#include <string.h>

#include "entries.h"
#include "json.h"
#include "json_equal.h"

#define ID_LEN 17

static wp_undo_slot *slot_at(const wp_undo_slots *undo, size_t i)
{
    return (wp_undo_slot *)undo->slots.data + i;
}

/* The index of the first slot not less than (task, field); *found says
   whether it is the slot of (task, field). */
static size_t slot_search(const wp_undo_slots *undo, const wp_id *task, wp_undo_field field,
                          bool *found)
{
    size_t lo = 0, hi = undo->count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const wp_undo_slot *s = slot_at(undo, mid);
        int c = memcmp(s->task.text, task->text, ID_LEN);
        if (c == 0)
            c = (s->field > field) - (s->field < field);
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    *found = false;
    if (lo < undo->count) {
        const wp_undo_slot *s = slot_at(undo, lo);
        *found = memcmp(s->task.text, task->text, ID_LEN) == 0 && s->field == field;
    }
    return lo;
}

void wp_undo_init(wp_undo_slots *undo, wp_date today)
{
    wp_buf_init(&undo->slots);
    undo->count = 0;
    undo->day = today;
}

static void free_values(wp_undo_slots *undo)
{
    for (size_t i = 0; i < undo->count; i++)
        wp_buf_free(&slot_at(undo, i)->value);
    undo->count = 0;
    undo->slots.len = 0;
}

void wp_undo_free(wp_undo_slots *undo)
{
    if (!undo)
        return;
    free_values(undo);
    wp_buf_free(&undo->slots);
}

wp_err wp_undo_copy(const wp_undo_slots *from, wp_undo_slots *to)
{
    wp_undo_slots copy;
    wp_undo_init(&copy, from->day);
    wp_err err = WP_ERR_OK;
    if (from->count > 0) {
        err = wp_buf_reserve(&copy.slots, from->count * sizeof(wp_undo_slot));
        for (size_t i = 0; err == WP_ERR_OK && i < from->count; i++) {
            wp_undo_slot *d = slot_at(&copy, i);
            *d = *slot_at(from, i);
            wp_buf_init(&d->value);
            copy.slots.len += sizeof(wp_undo_slot);
            copy.count++;
            err =
                wp_buf_append(&d->value, slot_at(from, i)->value.data, slot_at(from, i)->value.len);
        }
    }
    if (err != WP_ERR_OK) {
        wp_undo_free(&copy);
        return err;
    }
    *to = copy;
    return WP_ERR_OK;
}

void wp_undo_expire(wp_undo_slots *undo, wp_date today)
{
    if (wp_day_compare(undo->day, today) != 0)
        free_values(undo);
    undo->day = today;
}

void wp_undo_expire_old(wp_undo_slots *undo, int64_t now)
{
    size_t kept = 0;
    for (size_t i = 0; i < undo->count; i++) {
        wp_undo_slot *s = slot_at(undo, i);
        if (s->stamp.l <= now - WP_UNDO_MS) {
            wp_buf_free(&s->value);
            continue;
        }
        if (kept != i)
            *slot_at(undo, kept) = *s;
        kept++;
    }
    undo->count = kept;
    undo->slots.len = kept * sizeof(wp_undo_slot);
}

int64_t wp_undo_next_expiry(const wp_undo_slots *undo)
{
    int64_t next = INT64_MAX;
    for (size_t i = 0; i < undo->count; i++) {
        const wp_undo_slot *s = slot_at(undo, i);
        if (s->stamp.l + WP_UNDO_MS < next)
            next = s->stamp.l + WP_UNDO_MS;
    }
    return next;
}

const char *wp_undo_field_name(wp_undo_field field)
{
    switch (field) {
    case WP_UNDO_PLACE:
        return "place";
    case WP_UNDO_LENGTH:
        return "len";
    case WP_UNDO_SEGMENT:
        return "seg";
    case WP_UNDO_DELETED:
        break;
    }
    return "deleted";
}

const wp_undo_slot *wp_undo_find(const wp_undo_slots *undo, const wp_id *task, wp_undo_field field)
{
    bool found;
    size_t i = slot_search(undo, task, field, &found);
    return found ? slot_at(undo, i) : NULL;
}

void wp_undo_remove(wp_undo_slots *undo, const wp_id *task, wp_undo_field field)
{
    bool found;
    size_t i = slot_search(undo, task, field, &found);
    if (!found)
        return;
    wp_buf_free(&slot_at(undo, i)->value);
    if (i + 1 < undo->count)
        memmove(slot_at(undo, i), slot_at(undo, i + 1),
                (undo->count - i - 1) * sizeof(wp_undo_slot));
    undo->count--;
    undo->slots.len -= sizeof(wp_undo_slot);
}

/* The day of a place value: *has false for null (or anything without a
   day); else *day is the decoded string in the doc. */
static void place_day(const wp_json_doc *doc, bool *has, const uint8_t **day, size_t *len)
{
    *has = false;
    if (doc->nodes[0].kind != WP_JSON_OBJECT)
        return;
    for (size_t n = doc->nodes[0].first; n != WP_JSON_NONE;
         n = doc->nodes[doc->nodes[n].next].next) {
        const wp_json_node *name = &doc->nodes[n];
        if (name->text.len == 3 && memcmp(doc->strings + name->text.off, "day", 3) == 0) {
            const wp_json_node *v = &doc->nodes[name->next];
            *has = v->kind == WP_JSON_STRING;
            *day = doc->strings + v->text.off;
            *len = v->text.len;
            return;
        }
    }
}

static wp_err same_day(const uint8_t *before, size_t before_len, const uint8_t *after,
                       size_t after_len, wp_arena *scratch, bool *same)
{
    wp_json_doc a, b;
    bool valid;
    wp_err err = wp_json_parse(before, before_len, scratch, &valid, &a);
    if (err != WP_ERR_OK)
        return err;
    err = wp_json_parse(after, after_len, scratch, &valid, &b);
    if (err != WP_ERR_OK)
        return err;
    bool has_a, has_b;
    const uint8_t *day_a = NULL, *day_b = NULL;
    size_t len_a = 0, len_b = 0;
    place_day(&a, &has_a, &day_a, &len_a);
    place_day(&b, &has_b, &day_b, &len_b);
    *same = has_a == has_b && (!has_a || (len_a == len_b && memcmp(day_a, day_b, len_a) == 0));
    return WP_ERR_OK;
}

wp_err wp_undo_note(wp_undo_slots *undo, const wp_id *task, wp_undo_field field,
                    const uint8_t *before, size_t before_len, const uint8_t *after,
                    size_t after_len, const wp_stamp *stamp, bool creating, wp_arena *scratch)
{
    wp_err err = WP_ERR_OK;
    wp_buf value;
    wp_buf_init(&value);
    if (field == WP_UNDO_PLACE) {
        bool same = creating;
        if (!creating)
            err = same_day(before, before_len, after, after_len, scratch, &same);
        if (err != WP_ERR_OK || same) {
            wp_undo_remove(undo, task, field);
            return err;
        }
    }
    bool found;
    size_t i = slot_search(undo, task, field, &found);
    err = wp_buf_append(&value, before, before_len);
    if (err == WP_ERR_OK)
        err = wp_buf_append(&value, after, after_len);
    if (err == WP_ERR_OK && !found)
        err = wp_buf_reserve(&undo->slots, sizeof(wp_undo_slot));
    if (err != WP_ERR_OK) {
        wp_buf_free(&value);
        wp_undo_remove(undo, task, field);
        return err;
    }
    if (found) {
        wp_buf_free(&slot_at(undo, i)->value);
    } else {
        if (i < undo->count)
            memmove(slot_at(undo, i + 1), slot_at(undo, i),
                    (undo->count - i) * sizeof(wp_undo_slot));
        undo->count++;
        undo->slots.len += sizeof(wp_undo_slot);
    }
    wp_undo_slot *s = slot_at(undo, i);
    s->task = *task;
    s->field = field;
    s->stamp = *stamp;
    s->value = value;
    s->before_len = before_len;
    return WP_ERR_OK;
}

static bool stamp_equal(const wp_stamp *a, const wp_stamp *b)
{
    return a->l == b->l && a->c == b->c && memcmp(a->d, b->d, sizeof a->d - 1) == 0;
}

wp_err wp_undo_offered(const wp_undo_slots *undo, wp_cache *cache, const wp_id *task,
                       wp_undo_field field, wp_arena *arena, bool *offered)
{
    const wp_undo_slot *slot = wp_undo_find(undo, task, field);
    if (!slot) {
        *offered = false;
        return WP_ERR_OK;
    }
    const char *name = wp_undo_field_name(field);
    bool found;
    wp_stamp stamp;
    const uint8_t *value;
    size_t value_len;
    wp_err err = wp_entries_get(cache, (const uint8_t *)task->text, ID_LEN, (const uint8_t *)name,
                                strlen(name), arena, &found, &stamp, &value, &value_len);
    if (err != WP_ERR_OK)
        return err;
    if (!found || !stamp_equal(&stamp, &slot->stamp)) {
        *offered = false;
        return WP_ERR_OK;
    }
    wp_json_doc a, b;
    bool valid;
    err = wp_json_parse(value, value_len, arena, &valid, &a);
    if (err != WP_ERR_OK)
        return err;
    const uint8_t *after = slot->value.data + slot->before_len;
    err = wp_json_parse(after, slot->value.len - slot->before_len, arena, &valid, &b);
    if (err != WP_ERR_OK)
        return err;
    bool equal;
    err = wp_json_equal(&a, 0, &b, 0, &equal);
    if (err == WP_ERR_OK)
        *offered = equal;
    return err;
}
