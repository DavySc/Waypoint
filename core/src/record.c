#include "record.h"

#include <string.h>

#include "err.h"
#include "values.h"

#define FIELD_IS(name) (field_len == sizeof(name) - 1 && memcmp(field, name, field_len) == 0)

static const uint8_t *node_text(const wp_json_doc *doc, size_t node, size_t *len)
{
    *len = doc->nodes[node].text.len;
    return doc->strings + doc->nodes[node].text.off;
}

/* The decoded string of `node` copied into `arena`; an empty string points
   to a static "" and allocates nothing (MEM-6). */
static wp_err copy_text(const wp_json_doc *doc, size_t node, wp_arena *arena, const uint8_t **out,
                        size_t *out_len)
{
    size_t len;
    const uint8_t *src = node_text(doc, node, &len);
    if (len == 0) {
        *out = (const uint8_t *)"";
        *out_len = 0;
        return WP_ERR_OK;
    }
    uint8_t *p = wp_arena_alloc(arena, len);
    if (p == NULL)
        return WP_ERR_NO_MEMORY;
    memcpy(p, src, len);
    *out = p;
    *out_len = len;
    return WP_ERR_OK;
}

/* An integer the caller has checked as allowed (0.6). */
static int64_t int_of(const wp_json_doc *doc, size_t node)
{
    int64_t v = 0;
    const bool ok = wp_values_int(doc, node, &v);
    WP_ASSERT(ok);
    return v;
}

static bool bool_of(const wp_json_doc *doc, size_t node)
{
    return doc->nodes[node].kind == WP_JSON_TRUE;
}

/* The member `name` of the allowed object `node`, or WP_JSON_NONE. */
size_t wp_record_member(const wp_json_doc *doc, size_t node, const char *name)
{
    size_t key = doc->nodes[node].first;
    while (key != WP_JSON_NONE) {
        size_t len;
        const uint8_t *s = node_text(doc, key, &len);
        size_t value = doc->nodes[key].next;
        if (len == strlen(name) && memcmp(s, name, len) == 0)
            return value;
        key = doc->nodes[value].next;
    }
    return WP_JSON_NONE;
}

static void place_set(wp_place *place, const wp_json_doc *doc, size_t node)
{
    if (doc->nodes[node].kind == WP_JSON_NULL) {
        place->on_day = false;
        place->day = (wp_date){0, 0, 0};
        place->part = 0;
        place->start = -1;
        place->at = 0;
        return;
    }
    size_t len;
    const uint8_t *s = node_text(doc, wp_record_member(doc, node, "day"), &len);
    place->on_day = true;
    const bool parsed = wp_day_parse(s, len, &place->day);
    WP_ASSERT(parsed);
    place->part = (int)int_of(doc, wp_record_member(doc, node, "part"));
    size_t start = wp_record_member(doc, node, "start");
    place->start = doc->nodes[start].kind == WP_JSON_NULL ? -1 : (int)int_of(doc, start);
    place->at = int_of(doc, wp_record_member(doc, node, "at"));
}

/* `repeat` (2.1), allowed: null or {"every", "until"}. */
static void repeat_set(wp_repeat_rule *rule, const wp_json_doc *doc, size_t node)
{
    rule->every = WP_REPEAT_NEVER;
    rule->has_until = false;
    rule->until = (wp_date){0, 0, 0};
    if (doc->nodes[node].kind == WP_JSON_NULL)
        return;
    size_t len;
    const uint8_t *s = node_text(doc, wp_record_member(doc, node, "every"), &len);
    rule->every = wp_repeat_every_of(s, len);
    WP_ASSERT(rule->every != WP_REPEAT_NEVER);
    size_t until = wp_record_member(doc, node, "until");
    if (doc->nodes[until].kind != WP_JSON_NULL) {
        s = node_text(doc, until, &len);
        rule->has_until = wp_day_parse(s, len, &rule->until);
        WP_ASSERT(rule->has_until);
    }
}

void wp_record_task_init(wp_task_rec *task, const char id[18])
{
    memcpy(task->id.text, id, 18);
    task->title = (const uint8_t *)"";
    task->title_len = 0;
    task->created = 0;
    task->icon = wp_values_icon_name(0);
    task->prio = 0;
    task->place.on_day = false;
    task->place.day = (wp_date){0, 0, 0};
    task->place.part = 0;
    task->place.start = -1;
    task->place.at = 0;
    task->pos = 0;
    task->len = 0;
    task->done = false;
    task->done_at = 0;
    task->kept = 0;
    task->deleted = false;
    task->repeat.every = WP_REPEAT_NEVER;
    task->repeat.has_until = false;
    task->repeat.until = (wp_date){0, 0, 0};
    task->has_occ = false;
    memset(&task->occ_task, 0, sizeof task->occ_task);
    task->occ_day = (wp_date){0, 0, 0};
    task->own_place = false;
    task->visible = false;
    task->steps_visible = 0;
    task->steps_done = 0;
    task->occurrence = false;
    task->unwritten = false;
    task->series = false;
    task->series_index = SIZE_MAX;
    task->rule_day = (wp_date){0, 0, 0};
    task->repeat_shown = WP_REPEAT_NEVER;
    task->ticks = NULL;
    task->tick_count = 0;
    task->key = (const uint8_t *)"";
    task->key_len = 0;
    memset(&task->own, 0, sizeof task->own);
    task->own.title = task->title;
    task->own.icon = task->icon;
    task->own.place = task->place;
    task->own.key = task->key;
    task->measured = 0;
    task->timed = false;
    task->samples = NULL;
    task->sample_count = 0;
    task->key_rank = 0;
}

void wp_record_step_init(wp_step_rec *step, const char id[18])
{
    memcpy(step->id.text, id, 18);
    step->task = (const uint8_t *)"";
    step->task_len = 0;
    step->title = (const uint8_t *)"";
    step->title_len = 0;
    step->icon = wp_values_icon_name(0);
    step->pos = 0;
    step->done = false;
    step->deleted = false;
    step->task_index = SIZE_MAX;
    step->visible = false;
}

wp_err wp_record_seg_set(wp_seg_rec *seg, bool *present, const wp_json_doc *doc, size_t node,
                         wp_arena *arena)
{
    *present = doc->nodes[node].kind != WP_JSON_NULL;
    if (!*present)
        return WP_ERR_OK;
    seg->start = int_of(doc, wp_record_member(doc, node, "start"));
    seg->end = int_of(doc, wp_record_member(doc, node, "end"));
    seg->typed = wp_record_member(doc, node, "typed") != WP_JSON_NONE;
    wp_err err =
        copy_text(doc, wp_record_member(doc, node, "task"), arena, &seg->task, &seg->task_len);
    if (err == WP_ERR_OK)
        err = copy_text(doc, wp_record_member(doc, node, "by"), arena, &seg->by, &seg->by_len);
    return err;
}

void wp_record_budget_init(int budget[7])
{
    for (size_t i = 0; i < 7; i++)
        budget[i] = 480;
}

wp_err wp_record_task_set(wp_task_rec *task, const uint8_t *field, size_t field_len,
                          const wp_json_doc *doc, size_t node, wp_arena *arena)
{
    const wp_json_node *n = &doc->nodes[node];
    if (FIELD_IS("title")) {
        const uint8_t *p;
        size_t len;
        wp_err err = copy_text(doc, node, arena, &p, &len);
        if (err != WP_ERR_OK)
            return err;
        task->title = p;
        task->title_len = len;
    } else if (FIELD_IS("created")) {
        task->created = int_of(doc, node);
    } else if (FIELD_IS("icon")) {
        size_t len;
        const uint8_t *s = node_text(doc, node, &len);
        int index = wp_values_icon_index(s, len);
        WP_ASSERT(index >= 0);
        task->icon = wp_values_icon_name(index);
    } else if (FIELD_IS("prio")) {
        task->prio = (int)int_of(doc, node);
    } else if (FIELD_IS("place")) {
        place_set(&task->place, doc, node);
        task->own_place = true;
    } else if (FIELD_IS("pos")) {
        task->pos = int_of(doc, node);
    } else if (FIELD_IS("len")) {
        task->len = (int)int_of(doc, node);
    } else if (FIELD_IS("done")) {
        task->done = n->kind != WP_JSON_NULL;
        task->done_at = task->done ? int_of(doc, node) : 0;
    } else if (FIELD_IS("kept")) {
        task->kept = (int)int_of(doc, node);
    } else if (FIELD_IS("deleted")) {
        task->deleted = bool_of(doc, node);
    } else if (FIELD_IS("repeat")) {
        repeat_set(&task->repeat, doc, node);
    } else if (FIELD_IS("occ")) {
        task->has_occ = n->kind != WP_JSON_NULL;
        if (task->has_occ) {
            size_t len;
            const uint8_t *s = node_text(doc, wp_record_member(doc, node, "task"), &len);
            WP_ASSERT(len == 17);
            memcpy(task->occ_task.text, s, 17);
            task->occ_task.text[17] = '\0';
            s = node_text(doc, wp_record_member(doc, node, "day"), &len);
            const bool parsed = wp_day_parse(s, len, &task->occ_day);
            WP_ASSERT(parsed);
        }
    }
    return WP_ERR_OK;
}

wp_err wp_record_step_set(wp_step_rec *step, const uint8_t *field, size_t field_len,
                          const wp_json_doc *doc, size_t node, wp_arena *arena)
{
    if (FIELD_IS("task")) {
        const uint8_t *p;
        size_t len;
        wp_err err = copy_text(doc, node, arena, &p, &len);
        if (err != WP_ERR_OK)
            return err;
        step->task = p;
        step->task_len = len;
    } else if (FIELD_IS("title")) {
        const uint8_t *p;
        size_t len;
        wp_err err = copy_text(doc, node, arena, &p, &len);
        if (err != WP_ERR_OK)
            return err;
        step->title = p;
        step->title_len = len;
    } else if (FIELD_IS("icon")) {
        size_t len;
        const uint8_t *s = node_text(doc, node, &len);
        int index = wp_values_icon_index(s, len);
        WP_ASSERT(index >= 0);
        step->icon = wp_values_icon_name(index);
    } else if (FIELD_IS("pos")) {
        step->pos = int_of(doc, node);
    } else if (FIELD_IS("done")) {
        step->done = bool_of(doc, node);
    } else if (FIELD_IS("deleted")) {
        step->deleted = bool_of(doc, node);
    }
    return WP_ERR_OK;
}

void wp_record_budget_set(int budget[7], const wp_json_doc *doc, size_t node)
{
    size_t e = doc->nodes[node].first;
    for (size_t i = 0; i < 7; i++) {
        budget[i] = (int)int_of(doc, e);
        e = doc->nodes[e].next;
    }
}
