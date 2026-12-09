/* core/src/screen.c: the wp_screen built from the state (10.2, 10.6, 10.7, 4.4, 1.14). */
#include "screen.h"

#include <string.h>

#include "fmt.h"
#include "hlc.h"
#include "entries.h"
#include "labels.h"
#include "lists.h"

typedef struct sctx {
    const wp_screen_in *in;
    wp_arena *arena;
    wp_buf scratch;
} sctx;

/* A NUL-terminated copy of `len` bytes in the arena. */
static wp_err copy_text(sctx *c, const void *bytes, size_t len, const char **out)
{
    char *p = wp_arena_alloc(c->arena, len + 1);
    if (!p)
        return WP_ERR_NO_MEMORY;
    if (len > 0)
        memcpy(p, bytes, len);
    p[len] = '\0';
    *out = p;
    return WP_ERR_OK;
}

/* The scratch text, copied into the arena. */
static wp_err scratch_text(sctx *c, const char **out)
{
    return copy_text(c, c->scratch.data, c->scratch.len, out);
}

static wp_err input_make(sctx *c, wp_field field, wp_input *out)
{
    wp_buf_clear(&c->scratch);
    wp_err e = wp_fields_content(&c->scratch, c->in->fields, wp_fields_plain(field, c->in->ui),
                                 c->in->ui, c->in->items);
    if (e != WP_ERR_OK)
        return e;
    e = scratch_text(c, &out->content);
    out->enabled = !c->in->store->unavailable;
    return e;
}

static wp_err plain_text(sctx *c, wp_err formatted, wp_text *out)
{
    if (formatted != WP_ERR_OK)
        return formatted;
    out->colour = WP_COLOUR_PLAIN;
    out->tappable = false;
    return scratch_text(c, &out->text);
}

static wp_err card_make(sctx *c, size_t index, wp_card *card)
{
    const wp_task_rec *t = &c->in->items->tasks[index];
    memset(card, 0, sizeof *card);
    card->task = t->id;
    card->icon = t->icon;
    card->ticked = t->done;
    card->priority = wp_labels_priority(t->prio);
    wp_err e = copy_text(c, t->title, t->title_len, &card->title);
    if (e != WP_ERR_OK)
        return e;
    if (t->place.start >= 0) {
        wp_buf_clear(&c->scratch);
        e = plain_text(c, wp_fmt_time_of_day(&c->scratch, t->place.start),
                       &card->texts[card->text_count]);
        if (e != WP_ERR_OK)
            return e;
        card->text_count++;
    }
    if (t->len > 0) {
        wp_buf_clear(&c->scratch);
        e = plain_text(c, wp_fmt_minutes(&c->scratch, t->len), &card->texts[card->text_count]);
        if (e != WP_ERR_OK)
            return e;
        card->text_count++;
    }
    if (t->steps_visible > 0) {
        wp_buf_clear(&c->scratch);
        e = plain_text(c, wp_labels_steps(&c->scratch, t->steps_done, t->steps_visible),
                       &card->texts[card->text_count]);
        if (e != WP_ERR_OK)
            return e;
        card->text_count++;
    }
    return WP_ERR_OK;
}

/* The cards of the tasks `index[0..count)`, in one array (MEM-1). */
static wp_err cards_make(sctx *c, const size_t *index, size_t count, const wp_card **out)
{
    wp_card *cards = wp_arena_alloc(c->arena, count * sizeof *cards);
    if (!cards)
        return WP_ERR_NO_MEMORY;
    for (size_t i = 0; i < count; i++) {
        wp_err e = card_make(c, index[i], &cards[i]);
        if (e != WP_ERR_OK)
            return e;
    }
    *out = cards;
    return WP_ERR_OK;
}

static wp_err day_make(sctx *c, wp_screen *out)
{
    const wp_ui *ui = c->in->ui;
    wp_day_format(ui->day, out->day.text);
    out->weekday = wp_day_weekday_name(wp_day_weekday(ui->day));
    wp_buf_clear(&c->scratch);
    wp_err e = wp_day_long_text(&c->scratch, ui->day);
    if (e == WP_ERR_OK)
        e = scratch_text(c, &out->date);
    if (e != WP_ERR_OK)
        return e;
    out->day_line.text = "";
    out->day_line.colour = WP_COLOUR_PLAIN;
    out->day_line.tappable = false;
    wp_lists_part parts[WP_PART_COUNT];
    e = wp_lists_day(c->in->items->tasks, c->in->items->task_count, ui->day, c->arena, parts);
    for (int p = 0; e == WP_ERR_OK && p < WP_PART_COUNT; p++) {
        out->parts[p].heading = wp_labels_part(p);
        wp_field create = {WP_FIELD_CREATE_TASK, {{0}}, p};
        e = cards_make(c, parts[p].task, parts[p].count, &out->parts[p].cards);
        if (e == WP_ERR_OK) {
            out->parts[p].card_count = parts[p].count;
            e = input_make(c, create, &out->parts[p].create);
        }
    }
    return e;
}

static wp_err todo_make(sctx *c, wp_screen *out)
{
    wp_lists_group groups[4];
    wp_err e = wp_lists_todo(c->in->items->tasks, c->in->items->task_count, c->arena, groups);
    if (e != WP_ERR_OK)
        return e;
    size_t shown = 0;
    for (int g = 0; g < 4; g++)
        shown += groups[g].count > 0;
    wp_group *list = wp_arena_alloc(c->arena, shown * sizeof *list);
    if (!list)
        return WP_ERR_NO_MEMORY;
    size_t n = 0;
    for (int g = 0; g < 4; g++) {
        if (groups[g].count == 0)
            continue;
        list[n].heading = wp_labels_group(groups[g].prio);
        e = cards_make(c, groups[g].task, groups[g].count, &list[n].cards);
        if (e != WP_ERR_OK)
            return e;
        list[n].card_count = groups[g].count;
        n++;
    }
    out->groups = list;
    out->group_count = n;
    wp_field create = {WP_FIELD_CREATE_TODO, {{0}}, 0};
    return input_make(c, create, &out->create_todo);
}

static wp_err settings_make(sctx *c, wp_screen *out)
{
    wp_store *store = c->in->store;
    wp_err e = WP_ERR_OK;
    for (int i = 0; e == WP_ERR_OK && i < 7; i++) {
        wp_field budget = {WP_FIELD_BUDGET, {{0}}, i};
        e = input_make(c, budget, &out->budgets[i]);
    }
    if (e != WP_ERR_OK)
        return e;
    e = copy_text(c, store->folder.data, store->folder.len, &out->folder);
    if (e != WP_ERR_OK)
        return e;
    int64_t damaged;
    e = wp_cache_damaged(store->cache, &damaged);
    if (e != WP_ERR_OK)
        return e;
    if (damaged >= 1) {
        wp_buf_clear(&c->scratch);
        e = wp_fmt_damaged(&c->scratch, damaged);
        if (e == WP_ERR_OK)
            e = scratch_text(c, &out->damaged_lines);
        if (e != WP_ERR_OK)
            return e;
    }
    int64_t big_l, big_c;
    e = wp_entries_newest(store->cache, &big_l, &big_c);
    if (e != WP_ERR_OK)
        return e;
    if (wp_hlc_clock_wrong(big_l, c->in->now)) {
        out->clock_warning = WP_LABEL_CLOCK_WRONG;
        if (c->in->clock_in_range)
            out->next_change = big_l - 600000;
    }
    if (store->folder_error)
        out->folder_error = WP_LABEL_FOLDER_ERROR;
    return WP_ERR_OK;
}

static wp_err task_view_make(sctx *c, wp_screen *out)
{
    const wp_items *items = c->in->items;
    const wp_ui *ui = c->in->ui;
    size_t index = wp_items_task(items, (const uint8_t *)ui->task.text, strlen(ui->task.text));
    WP_ASSERT(index != SIZE_MAX && items->tasks[index].visible);
    const wp_task_rec *t = &items->tasks[index];
    wp_card *card = wp_arena_alloc(c->arena, sizeof *card);
    if (!card)
        return WP_ERR_NO_MEMORY;
    wp_err e = card_make(c, index, card);
    if (e != WP_ERR_OK)
        return e;
    out->task = card;
    wp_field title = {WP_FIELD_TITLE, {{0}}, 0};
    wp_field length = {WP_FIELD_LENGTH, {{0}}, 0};
    wp_field create = {WP_FIELD_CREATE_STEP, {{0}}, 0};
    e = input_make(c, title, &out->task_title);
    if (e == WP_ERR_OK)
        e = input_make(c, length, &out->task_length);
    if (e == WP_ERR_OK)
        e = input_make(c, create, &out->create_step);
    if (e != WP_ERR_OK)
        return e;
    out->task_has_start_control = t->place.on_day;
    out->task_start = t->place.start;
    const size_t *order;
    size_t count;
    e = wp_lists_steps(items->steps, items->step_count, index, c->arena, &order, &count);
    if (e != WP_ERR_OK)
        return e;
    wp_step *steps = wp_arena_alloc(c->arena, count * sizeof *steps);
    if (!steps)
        return WP_ERR_NO_MEMORY;
    for (size_t i = 0; i < count; i++) {
        const wp_step_rec *s = &items->steps[order[i]];
        wp_field st = {WP_FIELD_STEP_TITLE, s->id, 0};
        steps[i].step = s->id;
        steps[i].ticked = s->done;
        e = input_make(c, st, &steps[i].title);
        if (e != WP_ERR_OK)
            return e;
    }
    out->steps = steps;
    out->step_count = count;
    return WP_ERR_OK;
}

wp_err wp_screen_build(const wp_screen_in *in, wp_arena *arena, wp_screen *out)
{
    sctx c = {in, arena, {0}};
    wp_buf_init(&c.scratch);
    memset(out, 0, sizeof *out);
    out->view = in->ui->view;
    out->banner = in->store->unavailable ? WP_LABEL_UNAVAILABLE : NULL;
    out->can_edit = !in->store->unavailable;
    out->next_change = INT64_MAX;
    wp_err e = WP_ERR_OK;
    if (in->ui->view == WP_VIEW_DAY)
        e = day_make(&c, out);
    else if (in->ui->view == WP_VIEW_TODO)
        e = todo_make(&c, out);
    else
        e = settings_make(&c, out);
    if (e == WP_ERR_OK && in->ui->task_open)
        e = task_view_make(&c, out);
    wp_buf_free(&c.scratch);
    return e;
}
