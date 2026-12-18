#include "fields.h"

#include <string.h>

#include "input.h"
#include "json_write.h"
#include "numfield.h"
#include "record.h"

enum {
    ID_LEN = 17,
    CREATE_TASKS = WP_DAYS_MAX * WP_PART_COUNT,
    SLOTS = CREATE_TASKS + WP_PRIO_COUNT + 7
};

/* An empty id (text[0] == '\0', whatever follows): "the task view open
   now" (waypoint.h wp_field). */
static bool id_is_zero(const wp_id *id)
{
    return id->text[0] == '\0';
}

/* A minutes value (0 to 1440) in plain decimal digits: a non-negative
   JSON integer is exactly that. */
static wp_err append_minutes(wp_buf *out, int minutes)
{
    WP_ASSERT(minutes >= 0);
    return wp_json_write_int(out, minutes);
}

static size_t id_len(const wp_id *id)
{
    size_t n = 0;
    while (n < ID_LEN && id->text[n] != '\0')
        n++;
    return n;
}

static void slot_init(wp_fields_slot *slot)
{
    memset(&slot->field, 0, sizeof slot->field);
    slot->dirty = false;
    wp_buf_init(&slot->content);
}

void wp_fields_init(wp_fields *fields)
{
    slot_init(&fields->existing);
    for (size_t i = 0; i < CREATE_TASKS; i++)
        slot_init(&fields->create_task[i]);
    for (size_t i = 0; i < WP_PRIO_COUNT; i++)
        slot_init(&fields->create_todo[i]);
    slot_init(&fields->create_step);
    slot_init(&fields->minutes_spent);
    slot_init(&fields->add_title);
    slot_init(&fields->add_length);
    slot_init(&fields->add_step);
    slot_init(&fields->typed_minutes);
}

/* Every slot, for the loops below. */
static size_t slots_of(wp_fields *fields, wp_fields_slot *all[SLOTS])
{
    size_t n = 0;
    all[n++] = &fields->existing;
    for (size_t i = 0; i < CREATE_TASKS; i++)
        all[n++] = &fields->create_task[i];
    for (size_t i = 0; i < WP_PRIO_COUNT; i++)
        all[n++] = &fields->create_todo[i];
    all[n++] = &fields->create_step;
    all[n++] = &fields->minutes_spent;
    all[n++] = &fields->add_title;
    all[n++] = &fields->add_length;
    all[n++] = &fields->add_step;
    all[n++] = &fields->typed_minutes;
    return n;
}

void wp_fields_free(wp_fields *fields)
{
    wp_fields_slot *all[SLOTS];
    size_t n = slots_of(fields, all);
    for (size_t i = 0; i < n; i++)
        wp_buf_free(&all[i]->content);
}

wp_err wp_fields_copy(wp_fields *copy, const wp_fields *fields)
{
    wp_fields_slot *to[SLOTS];
    wp_fields_slot *from[SLOTS];
    wp_fields_init(copy);
    size_t n = slots_of(copy, to);
    slots_of((wp_fields *)(uintptr_t)fields, from);
    for (size_t i = 0; i < n; i++) {
        wp_err err = wp_buf_append(&to[i]->content, from[i]->content.data, from[i]->content.len);
        if (err != WP_ERR_OK) {
            wp_fields_free(copy);
            wp_fields_init(copy);
            return err;
        }
        to[i]->dirty = from[i]->dirty;
        to[i]->field = from[i]->field;
    }
    return WP_ERR_OK;
}

bool wp_fields_existing(wp_field_kind kind)
{
    return kind == WP_FIELD_TITLE || kind == WP_FIELD_LENGTH || kind == WP_FIELD_STEP_TITLE ||
           kind == WP_FIELD_BUDGET;
}

bool wp_fields_number(wp_field_kind kind)
{
    return kind == WP_FIELD_LENGTH || kind == WP_FIELD_BUDGET || kind == WP_FIELD_MINUTES_SPENT ||
           kind == WP_FIELD_ADD_LENGTH || kind == WP_FIELD_TYPED_MINUTES;
}

static bool of_the_task_view(wp_field_kind kind)
{
    return kind == WP_FIELD_TITLE || kind == WP_FIELD_LENGTH || kind == WP_FIELD_CREATE_STEP ||
           kind == WP_FIELD_TYPED_MINUTES;
}

wp_field wp_fields_plain(wp_field field, const wp_ui *ui)
{
    wp_field plain;
    memset(&plain, 0, sizeof plain);
    plain.kind = field.kind;
    if (field.kind == WP_FIELD_STEP_TITLE) {
        plain.item = field.item;
    } else if (of_the_task_view(field.kind)) {
        if (!id_is_zero(&field.item) &&
            !(ui->task_open && memcmp(&field.item, &ui->task, sizeof field.item) == 0))
            plain.item = field.item;
    } else if (field.kind == WP_FIELD_BUDGET || field.kind == WP_FIELD_CREATE_TASK ||
               field.kind == WP_FIELD_CREATE_TODO) {
        plain.index = field.index;
    }
    return plain;
}

bool wp_fields_equal(wp_field a, wp_field b)
{
    return a.kind == b.kind && a.index == b.index && memcmp(&a.item, &b.item, sizeof a.item) == 0;
}

/* The index of the open task in the snapshot, or SIZE_MAX. */
static size_t open_task(const wp_ui *ui, const wp_items *items)
{
    if (!ui->task_open)
        return SIZE_MAX;
    return wp_items_task(items, (const uint8_t *)ui->task.text, id_len(&ui->task));
}

/* The step is a visible step of the open task's view (4.3). */
static bool step_shown(const wp_id *step, const wp_ui *ui, const wp_items *items)
{
    size_t task = open_task(ui, items);
    size_t s = wp_items_step(items, (const uint8_t *)step->text, id_len(step));
    return task != SIZE_MAX && s != SIZE_MAX && items->steps[s].visible &&
           items->steps[s].task_index == wp_items_step_owner(items, task);
}

bool wp_fields_shown(wp_field field, const wp_ui *ui, const wp_items *items, bool question,
                     bool typed)
{
    switch (field.kind) {
    case WP_FIELD_CREATE_TASK: {
        wp_date days[WP_DAYS_MAX] = {{0}};
        return ui->view == WP_VIEW_DAY && field.index >= 0 &&
               field.index < (int)wp_views_days(ui, days) * WP_PART_COUNT;
    }
    case WP_FIELD_CREATE_TODO:
        return ui->view != WP_VIEW_SETTINGS && field.index >= 0 && field.index < WP_PRIO_COUNT;
    case WP_FIELD_BUDGET:
        return ui->view == WP_VIEW_SETTINGS && field.index >= 0 && field.index < 7;
    case WP_FIELD_STEP_TITLE:
        return step_shown(&field.item, ui, items);
    case WP_FIELD_MINUTES_SPENT:
        return question;
    case WP_FIELD_ADD_TITLE:
    case WP_FIELD_ADD_LENGTH:
    case WP_FIELD_ADD_STEP:
        return ui->add_open;
    case WP_FIELD_TYPED_MINUTES:
        return typed && ui->task_open && id_is_zero(&field.item);
    case WP_FIELD_TITLE:
    case WP_FIELD_LENGTH:
    case WP_FIELD_CREATE_STEP:
        break;
    }
    return ui->task_open && id_is_zero(&field.item);
}

static wp_fields_slot *slot_of(wp_fields *fields, wp_field field)
{
    if (wp_fields_existing(field.kind))
        return &fields->existing;
    switch (field.kind) {
    case WP_FIELD_CREATE_TASK:
        WP_ASSERT(field.index >= 0 && field.index < CREATE_TASKS);
        return &fields->create_task[field.index];
    case WP_FIELD_CREATE_TODO:
        WP_ASSERT(field.index >= 0 && field.index < WP_PRIO_COUNT);
        return &fields->create_todo[field.index];
    case WP_FIELD_CREATE_STEP:
        return &fields->create_step;
    case WP_FIELD_ADD_TITLE:
        return &fields->add_title;
    case WP_FIELD_ADD_LENGTH:
        return &fields->add_length;
    case WP_FIELD_ADD_STEP:
        return &fields->add_step;
    case WP_FIELD_TYPED_MINUTES:
        return &fields->typed_minutes;
    default:
        return &fields->minutes_spent;
    }
}

const wp_fields_slot *wp_fields_dirty(const wp_fields *fields, wp_field field)
{
    if (field.kind == WP_FIELD_CREATE_TASK && (field.index < 0 || field.index >= CREATE_TASKS))
        return NULL;
    if (field.kind == WP_FIELD_CREATE_TODO && (field.index < 0 || field.index >= WP_PRIO_COUNT))
        return NULL;
    const wp_fields_slot *slot = slot_of((wp_fields *)(uintptr_t)fields, field);
    return slot->dirty && wp_fields_equal(slot->field, field) ? slot : NULL;
}

bool wp_fields_existing_dirty(const wp_fields *fields, wp_field *field)
{
    if (!fields->existing.dirty)
        return false;
    *field = fields->existing.field;
    return true;
}

static void slot_clean(wp_fields_slot *slot)
{
    slot->dirty = false;
    wp_buf_clear(&slot->content);
}

void wp_fields_clean(wp_fields *fields, wp_field field)
{
    if (wp_fields_dirty(fields, field) != NULL)
        slot_clean(slot_of(fields, field));
}

wp_err wp_fields_content(wp_buf *out, const wp_fields *fields, wp_field field, const wp_ui *ui,
                         const wp_items *items)
{
    const wp_fields_slot *slot = wp_fields_dirty(fields, field);
    if (slot != NULL)
        return wp_buf_append(out, slot->content.data, slot->content.len);

    wp_task_rec task;
    wp_step_rec step;
    wp_record_task_init(&task, "t0000000000000000");
    wp_record_step_init(&step, "s0000000000000000");
    size_t t = open_task(ui, items);
    size_t s = wp_items_step(items, (const uint8_t *)field.item.text, id_len(&field.item));
    if (t != SIZE_MAX)
        task = items->tasks[t];
    if (s != SIZE_MAX)
        step = items->steps[s];

    switch (field.kind) {
    case WP_FIELD_TITLE:
        return wp_buf_append(out, task.title, task.title_len);
    case WP_FIELD_LENGTH:
        return append_minutes(out, task.len);
    case WP_FIELD_STEP_TITLE:
        return wp_buf_append(out, step.title, step.title_len);
    case WP_FIELD_BUDGET:
        if (field.index < 0 || field.index >= 7)
            return WP_ERR_OK;
        return append_minutes(out, items->budget[field.index]);
    default:
        return WP_ERR_OK;
    }
}

wp_err wp_fields_entered(wp_buf *out, wp_field_kind kind, const uint8_t *text, size_t len)
{
    size_t start = out->len;
    wp_err err;
    if (!wp_fields_number(kind)) {
        err = wp_input_clean(out, text, len);
        if (err != WP_ERR_OK)
            out->len = start;
        return err;
    }
    wp_buf clean;
    char digits[5];
    wp_buf_init(&clean);
    err = wp_input_clean(&clean, text, len);
    if (err == WP_ERR_OK) {
        wp_numfield_filter(clean.data, clean.len, digits);
        err = wp_buf_append_str(out, digits);
    }
    wp_buf_free(&clean);
    return err;
}

/* What the field held before: `before` entered, or what it shows now when
   it is shown, else nothing. */
static wp_err was_of(wp_buf *was, const wp_fields *fields, wp_field field, bool has_before,
                     const uint8_t *before, size_t before_len, bool shown, const wp_ui *ui,
                     const wp_items *items)
{
    if (has_before)
        return wp_fields_entered(was, field.kind, before, before_len);
    if (shown)
        return wp_fields_content(was, fields, field, ui, items);
    return WP_ERR_OK;
}

static bool same(const wp_buf *a, const wp_buf *b)
{
    return a->len == b->len && (a->len == 0 || memcmp(a->data, b->data, a->len) == 0);
}

wp_err wp_fields_is_input(const wp_fields *fields, wp_field field, const uint8_t *content,
                          size_t len, bool has_before, const uint8_t *before, size_t before_len,
                          bool shown, const wp_ui *ui, const wp_items *items, wp_arena *scratch,
                          bool *input)
{
    (void)scratch;
    wp_buf clean, was;
    wp_buf_init(&clean);
    wp_buf_init(&was);
    wp_err err = wp_input_clean(&clean, content, len);
    if (err == WP_ERR_OK)
        err = was_of(&was, fields, field, has_before, before, before_len, shown, ui, items);
    if (err == WP_ERR_OK)
        *input = !same(&clean, &was);
    wp_buf_free(&clean);
    wp_buf_free(&was);
    return err;
}

wp_err wp_fields_input(wp_fields *fields, wp_field field, const uint8_t *content, size_t len,
                       bool has_before, const uint8_t *before, size_t before_len, const wp_ui *ui,
                       const wp_items *items, wp_arena *scratch)
{
    (void)scratch;
    wp_fields_slot *slot = slot_of(fields, field);
    WP_ASSERT(!wp_fields_existing(field.kind) || !slot->dirty ||
              wp_fields_equal(slot->field, field));
    wp_buf entered, was;
    wp_buf_init(&entered);
    wp_buf_init(&was);
    wp_err err = wp_fields_entered(&entered, field.kind, content, len);
    if (err == WP_ERR_OK)
        err = was_of(&was, fields, field, has_before, before, before_len, true, ui, items);
    if (err == WP_ERR_OK && (wp_fields_dirty(fields, field) != NULL || !same(&entered, &was))) {
        wp_buf old = slot->content;
        slot->content = entered;
        entered = old;
        slot->dirty = true;
        slot->field = field;
    }
    wp_buf_free(&entered);
    wp_buf_free(&was);
    return err;
}

void wp_fields_discard_task_view(wp_fields *fields)
{
    if (fields->existing.dirty && fields->existing.field.kind != WP_FIELD_BUDGET)
        slot_clean(&fields->existing);
    slot_clean(&fields->create_step);
    slot_clean(&fields->typed_minutes);
}

void wp_fields_discard_all(wp_fields *fields)
{
    wp_fields_slot *all[SLOTS];
    size_t n = slots_of(fields, all);
    for (size_t i = 0; i < n; i++)
        slot_clean(all[i]);
}

void wp_fields_discard_add(wp_fields *fields)
{
    slot_clean(&fields->add_title);
    slot_clean(&fields->add_length);
    slot_clean(&fields->add_step);
}

void wp_fields_discard_gone(wp_fields *fields, const wp_ui *ui, const wp_items *items,
                            bool question, bool typed)
{
    if (fields->existing.dirty && fields->existing.field.kind == WP_FIELD_STEP_TITLE &&
        !step_shown(&fields->existing.field.item, ui, items))
        slot_clean(&fields->existing);
    if (!question)
        slot_clean(&fields->minutes_spent);
    if (!typed)
        slot_clean(&fields->typed_minutes);
}
