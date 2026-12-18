/* core/src/screen.c: the wp_screen built from the state (10.2, 10.6, 10.7, 4.4, 1.14). */
#include "screen.h"

#include <string.h>

#include "fmt.h"
#include "title.h"
#include "hlc.h"
#include "effective.h"
#include "entries.h"
#include "json.h"
#include "labels.h"
#include "lists.h"
#include "notes.h"
#include "offers.h"
#include "ownrun.h"
#include "timertext.h"
#include "undoline.h"
#include "views.h"

typedef struct sctx {
    const wp_screen_in *in;
    wp_arena *arena;
    wp_buf scratch;
    bool running; /* this install's run (2.4) ... */
    const uint8_t *run_task;
    size_t run_len;
    int64_t run_start;
    size_t running_card; /* 10.3: the index of its task while that is visible
                            and not done, else SIZE_MAX */
    size_t next;         /* 10.10: the index of the next task, else SIZE_MAX */
} sctx;

static wp_undo_offer undo_offer(const wp_undoline *u)
{
    wp_undo_offer o = {0};
    if (u->shown) {
        o.text = u->text;
        o.task = u->task;
        o.field = u->field;
        o.stamp = u->stamp;
    }
    return o;
}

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

/* 4.3: the visible steps of tasks[index] on its card. */
static wp_err card_steps_list(sctx *c, size_t index, wp_card *card)
{
    const wp_items *items = c->in->items;
    const size_t *order = NULL;
    size_t count = 0;
    wp_err e = wp_lists_steps(items->steps, items->step_count, wp_items_step_owner(items, index),
                              c->arena, &order, &count);
    if (e != WP_ERR_OK)
        return e;
    wp_card_step *steps = wp_arena_alloc(c->arena, count * sizeof *steps);
    if (!steps)
        return WP_ERR_NO_MEMORY;
    for (size_t i = 0; i < count; i++) {
        const wp_step_rec *s = &items->steps[order[i]];
        steps[i].step = s->id;
        steps[i].ticked = wp_items_step_ticked(items, index, order[i]);
        steps[i].icon = s->icon;
        e = copy_text(c, s->title, s->title_len, &steps[i].title);
        if (e != WP_ERR_OK)
            return e;
    }
    card->steps = steps;
    card->step_count = count;
    return WP_ERR_OK;
}

/* 10.7: the fold control of a card in the view, and its steps while unfolded. */
static wp_err card_steps_make(sctx *c, size_t index, wp_card *card)
{
    const wp_task_rec *t = &c->in->items->tasks[index];
    if (t->steps_visible == 0)
        return WP_ERR_OK;
    if (!wp_folds_unfolded(c->in->folds, &t->id)) {
        card->fold = WP_FOLD_FOLDED;
        return WP_ERR_OK;
    }
    card->fold = WP_FOLD_UNFOLDED;
    return card_steps_list(c, index, card);
}

/* 10.7 text 3: the note of 8.4, not on the running card (10.4). */
static wp_err card_note(sctx *c, size_t index, wp_text *out, size_t *count)
{
    const wp_items *items = c->in->items;
    const wp_task_rec *t = &items->tasks[index];
    const bool running = c->running && wp_notes_running(t, c->run_task, c->run_len);
    int usual = 0;
    wp_usually_note_kind kind =
        wp_notes_card(items->tasks, items->task_count, index, running, &usual);
    if (kind == WP_USUALLY_NOTE_NONE)
        return WP_ERR_OK;
    wp_buf_clear(&c->scratch);
    wp_err e = wp_usually_note_text(&c->scratch, kind, usual);
    if (e == WP_ERR_OK)
        e = scratch_text(c, &out->text);
    if (e != WP_ERR_OK)
        return e;
    out->colour = kind == WP_USUALLY_NOTE_AMBER ? WP_COLOUR_AMBER : WP_COLOUR_GREY;
    out->tappable = kind != WP_USUALLY_NOTE_GUESS;
    (*count)++;
    return WP_ERR_OK;
}

/* Where a card is shown (10.7, 10.8). */
typedef enum card_where {
    CARD_VIEW,      /* the days shown or the To-do list: fold control and steps */
    CARD_TASK_VIEW, /* the task view's: no fold control, no steps, no text 5 */
    CARD_GLANCE     /* the glance's: no fold control; glance_card_make adds the steps */
} card_where;

/* 6.6: tasks[index] is untimed today. */
static bool card_untimed(const sctx *c, size_t index)
{
    return wp_notes_untimed(&c->in->items->tasks[index], c->in->today_start,
                            c->running ? c->run_task : NULL, c->run_len);
}

static wp_err card_make(sctx *c, size_t index, card_where where, wp_card *card)
{
    const wp_task_rec *t = &c->in->items->tasks[index];
    memset(card, 0, sizeof *card);
    card->task = t->id;
    card->icon = t->icon;
    card->ticked = t->done;
    card->priority = wp_labels_priority(t->prio);
    card->repeat = t->repeat_shown; /* 3.13 */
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
    /* Text 2: 10.4 on the running card, 10.5 on a done card with measured
       time, else the length. */
    const bool running = index == c->running_card;
    if (running || t->len > 0 || (t->done && t->measured >= 1)) {
        bool amber = false;
        wp_buf_clear(&c->scratch);
        if (running)
            e = wp_timertext_now(&c->scratch, t->len,
                                 wp_timertext_elapsed(c->in->now, c->run_start), &amber);
        else if (t->done && t->measured >= 1)
            e = wp_timertext_took(&c->scratch, t->len, t->measured);
        else
            e = wp_fmt_minutes(&c->scratch, t->len);
        e = plain_text(c, e, &card->texts[card->text_count]);
        if (e != WP_ERR_OK)
            return e;
        if (amber)
            card->texts[card->text_count].colour = WP_COLOUR_AMBER;
        card->text_count++;
    }
    /* 10.3, 10.4: the timer control, and the large display on the running card. */
    card->timer = t->done ? WP_TIMER_NONE : (running ? WP_TIMER_STOP : WP_TIMER_START);
    if (running) {
        wp_buf_clear(&c->scratch);
        e = wp_timertext_display(&c->scratch, t->len, c->in->now, c->run_start);
        if (e == WP_ERR_OK)
            e = scratch_text(c, &card->timer_display);
        if (e != WP_ERR_OK)
            return e;
    }
    e = card_note(c, index, &card->texts[card->text_count], &card->text_count);
    if (e != WP_ERR_OK)
        return e;
    if (t->steps_visible > 0) {
        wp_buf_clear(&c->scratch);
        e = plain_text(c, wp_labels_steps(&c->scratch, t->steps_done, t->steps_visible),
                       &card->texts[card->text_count]);
        if (e != WP_ERR_OK)
            return e;
        card->text_count++;
    }
    /* Text 5: "how long?" on the card of a task that is untimed today (6.6); not in the task
       view, which shows the field of 6.6 instead.  With no note (the task is done), at most
       four texts. */
    if (where != CARD_TASK_VIEW && card_untimed(c, index)) {
        WP_ASSERT(card->text_count < sizeof card->texts / sizeof card->texts[0]);
        card->texts[card->text_count] = (wp_text){WP_LABEL_HOW_LONG, WP_COLOUR_GREY, false};
        card->text_count++;
    }
    wp_undoline u;
    e = wp_undoline_length(c->in->undo, c->in->store->cache, c->in->items, index, c->arena, &u);
    if (e != WP_ERR_OK)
        return e;
    card->length_undo = undo_offer(&u);
    e = wp_undoline_typed(c->in->undo, c->in->store->cache, c->in->items, index, c->arena, &u);
    if (e != WP_ERR_OK)
        return e;
    card->typed_undo = undo_offer(&u); /* 7.5: "Saved N · Undo" */
    return where == CARD_VIEW ? card_steps_make(c, index, card) : WP_ERR_OK;
}

/* The cards of the tasks `index[0..count)`, in one array (MEM-1). */
static wp_err cards_make(sctx *c, const size_t *index, size_t count, const wp_card **out)
{
    wp_card *cards = wp_arena_alloc(c->arena, count * sizeof *cards);
    if (!cards)
        return WP_ERR_NO_MEMORY;
    for (size_t i = 0; i < count; i++) {
        wp_err e = card_make(c, index[i], CARD_VIEW, &cards[i]);
        if (e != WP_ERR_OK)
            return e;
    }
    *out = cards;
    return WP_ERR_OK;
}

/* 5.3: the open panel, the offers of ui->panel_day. */
static wp_err panel_make(sctx *c, wp_screen *out)
{
    const wp_items *items = c->in->items;
    const wp_ui *ui = c->in->ui;
    const wp_offers_offer *list = NULL;
    size_t count = 0;
    wp_err e =
        wp_offers_list(items->tasks, items->task_count, items->budget, ui->panel_day, c->in->today,
                       c->running ? c->run_task : NULL, c->run_len, c->arena, &list, &count);
    if (e != WP_ERR_OK)
        return e;
    WP_ASSERT(count > 0);
    const wp_task_rec *tasks = items->tasks;
    wp_offer *offers = wp_arena_alloc(c->arena, count * sizeof *offers);
    if (!offers)
        return WP_ERR_NO_MEMORY;
    for (size_t i = 0; i < count; i++) {
        const wp_task_rec *t = &tasks[list[i].task];
        wp_offer *o = &offers[i];
        memset(o, 0, sizeof *o);
        o->task = t->id;
        o->primary = list[i].blue;
        e = copy_text(c, t->title, t->title_len, &o->title);
        if (e != WP_ERR_OK)
            return e;
        wp_buf_clear(&c->scratch);
        e = wp_fmt_minutes(&c->scratch, t->len);
        if (e == WP_ERR_OK)
            e = scratch_text(c, &o->length);
        if (e != WP_ERR_OK)
            return e;
        o->lines[0].text = list[i].first;
        o->lines[0].colour = list[i].first_amber ? WP_COLOUR_AMBER : WP_COLOUR_PLAIN;
        o->line_count = 1;
        if (list[i].second) {
            o->lines[1].text = list[i].second;
            o->lines[1].colour = WP_COLOUR_AMBER;
            o->line_count = 2;
        }
    }
    out->panel_open = true;
    wp_day_format(ui->panel_day, out->panel_day.text);
    out->offers = offers;
    out->offer_count = count;
    return WP_ERR_OK;
}

/* 10.2, 5.2: the day's text, weekday, date and day line (not tappable). */
static wp_err day_head(sctx *c, wp_date date, wp_day *day, const char **weekday,
                       const char **long_date, wp_text *line)
{
    wp_day_format(date, day->text);
    *weekday = wp_day_weekday_name(wp_day_weekday(date));
    wp_buf_clear(&c->scratch);
    wp_err e = wp_day_long_text(&c->scratch, date);
    if (e == WP_ERR_OK)
        e = scratch_text(c, long_date);
    if (e != WP_ERR_OK)
        return e;
    const wp_items *items = c->in->items;
    wp_buf_clear(&c->scratch);
    bool amber = false;
    e = wp_fit_day_line(
        &c->scratch, wp_offers_free(items->tasks, items->task_count, items->budget, date), &amber);
    if (e == WP_ERR_OK)
        e = scratch_text(c, &line->text);
    line->colour = amber ? WP_COLOUR_AMBER : WP_COLOUR_PLAIN;
    line->tappable = false;
    return e;
}

/* 10.10: the line of the next task on today. */
static wp_err next_make(sctx *c, wp_shown_day *out)
{
    const wp_task_rec *t = &c->in->items->tasks[c->next];
    out->has_next = true;
    out->next = t->id;
    wp_buf_clear(&c->scratch);
    wp_err e = wp_buf_append_str(&c->scratch, "Next: ");
    if (e == WP_ERR_OK)
        e = wp_buf_append(&c->scratch, t->title, t->title_len);
    return e == WP_ERR_OK ? scratch_text(c, &out->next_text) : e;
}

/* The day `date` in place `place` (0 the first) of the days shown (10.2). */
static wp_err day_make(sctx *c, wp_date date, int place, wp_shown_day *out)
{
    wp_err e = day_head(c, date, &out->day, &out->weekday, &out->date, &out->day_line);
    if (e == WP_ERR_OK && c->next != SIZE_MAX && wp_day_compare(date, c->in->today) == 0)
        e = next_make(c, out);
    if (e != WP_ERR_OK)
        return e;
    const wp_items *items = c->in->items;
    const wp_offers_offer *list = NULL;
    size_t count = 0;
    e = wp_offers_list(items->tasks, items->task_count, items->budget, date, c->in->today,
                       c->running ? c->run_task : NULL, c->run_len, c->arena, &list, &count);
    if (e != WP_ERR_OK)
        return e;
    out->day_line.tappable = count > 0;
    wp_undoline moved;
    e = wp_undoline_moved(c->in->undo, c->in->store->cache, items, true, date, c->arena, &moved);
    if (e != WP_ERR_OK)
        return e;
    out->move_undo = undo_offer(&moved);
    wp_lists_part parts[WP_PART_COUNT];
    e = wp_lists_day(items->tasks, items->task_count, date, c->arena, parts);
    for (int p = 0; e == WP_ERR_OK && p < WP_PART_COUNT; p++) {
        out->parts[p].heading = wp_labels_part(p);
        wp_field create = {WP_FIELD_CREATE_TASK, {{0}}, place * WP_PART_COUNT + p};
        e = cards_make(c, parts[p].task, parts[p].count, &out->parts[p].cards);
        if (e == WP_ERR_OK) {
            out->parts[p].card_count = parts[p].count;
            e = input_make(c, create, &out->parts[p].create);
        }
    }
    return e;
}

/* 10.2: the days shown. */
static wp_err days_make(sctx *c, wp_screen *out)
{
    wp_date days[WP_DAYS_MAX] = {{0}};
    const size_t n = wp_views_days(c->in->ui, days);
    wp_err e = WP_ERR_OK;
    for (size_t i = 0; e == WP_ERR_OK && i < n; i++)
        e = day_make(c, days[i], (int)i, &out->days[i]);
    out->day_count = n;
    return e;
}

/* 10.8: the card of tasks[index] on the glance: no fold control, every visible step. */
static wp_err glance_card_make(sctx *c, size_t index, wp_card *card)
{
    wp_err e = card_make(c, index, CARD_GLANCE, card);
    if (e != WP_ERR_OK || c->in->items->tasks[index].steps_visible == 0)
        return e; /* no steps: skip the scan of every step (PERF-2) */
    return card_steps_list(c, index, card);
}

/* 10.8: a day of the glance. */
static wp_err glance_day_make(sctx *c, wp_date date, wp_glance_day *out)
{
    wp_err e = day_head(c, date, &out->day, &out->weekday, &out->date, &out->day_line);
    const wp_items *items = c->in->items;
    wp_lists_part parts[WP_PART_COUNT];
    if (e == WP_ERR_OK)
        e = wp_lists_day(items->tasks, items->task_count, date, c->arena, parts);
    if (e != WP_ERR_OK)
        return e;
    size_t count = 0;
    for (int p = 0; p < WP_PART_COUNT; p++)
        count += parts[p].count;
    wp_glance_card *cards = wp_arena_alloc(c->arena, count * sizeof *cards);
    if (!cards)
        return WP_ERR_NO_MEMORY;
    size_t n = 0;
    for (int p = 0; p < WP_PART_COUNT; p++) {
        for (size_t i = 0; i < parts[p].count; i++, n++) {
            const wp_task_rec *t = &items->tasks[parts[p].task[i]];
            cards[n].part = p;
            cards[n].start = t->place.start;
            cards[n].len = t->len;
            e = glance_card_make(c, parts[p].task[i], &cards[n].card);
            if (e != WP_ERR_OK)
                return e;
        }
    }
    out->cards = cards;
    out->card_count = count;
    return WP_ERR_OK;
}

/* 10.8: the glance, its running card and the next task (10.10). */
static wp_err glance_make(sctx *c, wp_screen *out)
{
    wp_date days[2] = {{0}};
    out->glance_count = wp_views_glance_days(c->in->today, days);
    wp_err e = WP_ERR_OK;
    for (size_t i = 0; e == WP_ERR_OK && i < out->glance_count; i++)
        e = glance_day_make(c, days[i], &out->glance[i]);
    if (e == WP_ERR_OK && c->running_card != SIZE_MAX) {
        wp_card *card = wp_arena_alloc(c->arena, sizeof *card);
        e = card ? glance_card_make(c, c->running_card, card) : WP_ERR_NO_MEMORY;
        out->running = card;
        out->run_start = c->run_start;
    }
    if (c->next != SIZE_MAX) {
        out->has_next = true;
        out->next = c->in->items->tasks[c->next].id;
    }
    return e;
}

/* 10.10, while there is no running card: the first visible task on today with `done` null,
   through parts 0 to 3 (4.2), whose `start` is null or not after the current time of day;
   when there is none, the first with `done` null.  And the first moment (as the clock is
   read) a later `start` of such a task is reached, in next_change (the next task can change
   then), unless today was replaced (its time of day stays). */
static wp_err next_find(sctx *c, wp_screen *out)
{
    const wp_items *items = c->in->items;
    wp_lists_part parts[WP_PART_COUNT];
    if (c->running_card != SIZE_MAX)
        return WP_ERR_OK;
    const int now = c->in->time_of_day;
    size_t first = SIZE_MAX;
    int later = 1440; /* the least start after now */
    wp_err e = wp_lists_day(items->tasks, items->task_count, c->in->today, c->arena, parts);
    for (int p = 0; e == WP_ERR_OK && p < WP_PART_COUNT; p++) {
        for (size_t i = 0; i < parts[p].count; i++) {
            const wp_task_rec *t = &items->tasks[parts[p].task[i]];
            if (t->done)
                continue;
            if (first == SIZE_MAX)
                first = parts[p].task[i];
            if (t->place.start <= now && c->next == SIZE_MAX)
                c->next = parts[p].task[i]; /* -1, no start, is not after now either */
            else if (t->place.start > now && t->place.start < later)
                later = t->place.start;
        }
    }
    if (c->next == SIZE_MAX)
        c->next = first;
    if (later < 1440 && !c->in->today_replaced && c->in->clock_in_range) {
        /* The first time put in next_change: the others are added after it. */
        WP_ASSERT(out->next_change == INT64_MAX);
        out->next_change = c->in->today_start + (int64_t)later * 60000;
    }
    return e;
}

/* 4.5: the suggestions of the page shown. */
static wp_err suggestions_make(sctx *c, wp_screen *out)
{
    const wp_items *items = c->in->items;
    const wp_suggest_state *st = c->in->suggest;
    const wp_suggest_item *list = NULL;
    size_t count = 0;
    wp_err e = wp_suggest_list(items->tasks, items->task_count, items->steps, items->step_count,
                               c->in->today, c->in->today_start, st->added, st->added_count,
                               c->arena, &list, &count);
    if (e != WP_ERR_OK)
        return e;
    const size_t first = WP_SUGGESTED_PAGE * st->page < count ? WP_SUGGESTED_PAGE * st->page : 0;
    const size_t shown = count - first < WP_SUGGESTED_PAGE ? count - first : WP_SUGGESTED_PAGE;
    wp_suggestion *s = wp_arena_alloc(c->arena, shown * sizeof *s);
    if (s == NULL)
        return WP_ERR_NO_MEMORY;
    for (size_t i = 0; i < shown; i++) {
        const wp_suggest_item *it = &list[first + i];
        s[i].icon = it->icon;
        s[i].reason = it->reason;
        s[i].added = it->added;
        e = copy_text(c, it->title, it->title_len, &s[i].title);
        if (e != WP_ERR_OK)
            return e;
    }
    out->suggestions = shown == 0 ? NULL : s;
    out->suggestion_count = shown;
    return WP_ERR_OK;
}

static wp_err todo_make(sctx *c, wp_screen *out)
{
    wp_lists_group groups[WP_LISTS_TODO_GROUPS];
    wp_err e = wp_lists_todo(c->in->items->tasks, c->in->items->task_count, c->in->today_start,
                             c->arena, groups);
    if (e != WP_ERR_OK)
        return e;
    /* 4.1: the priority groups always, "Done" (prio -1) when it has a task. */
    size_t shown = 0;
    for (int g = 0; g < WP_LISTS_TODO_GROUPS; g++)
        shown += groups[g].prio >= 0 || groups[g].count > 0;
    wp_group *list = wp_arena_alloc(c->arena, shown * sizeof *list);
    if (!list)
        return WP_ERR_NO_MEMORY;
    size_t n = 0;
    for (int g = 0; g < WP_LISTS_TODO_GROUPS; g++) {
        if (groups[g].prio < 0 && groups[g].count == 0)
            continue;
        if (groups[g].prio >= 0) {
            wp_field create = {WP_FIELD_CREATE_TODO, {{0}}, groups[g].prio};
            e = input_make(c, create, &list[n].create);
            if (e != WP_ERR_OK)
                return e;
        } else {
            list[n].create = (wp_input){"", false};
        }
        list[n].prio = groups[g].prio;
        list[n].heading =
            groups[g].prio < 0 ? wp_labels_done_group() : wp_labels_group(groups[g].prio);
        e = cards_make(c, groups[g].task, groups[g].count, &list[n].cards);
        if (e != WP_ERR_OK)
            return e;
        list[n].card_count = groups[g].count;
        n++;
    }
    out->groups = list;
    out->group_count = n;
    wp_undoline moved;
    wp_date none = {0};
    e = wp_undoline_moved(c->in->undo, c->in->store->cache, c->in->items, false, none, c->arena,
                          &moved);
    if (e != WP_ERR_OK)
        return e;
    out->move_undo = undo_offer(&moved);
    return suggestions_make(c, out);
}

/* 1.15: append to c->scratch the effective `name` of the device item of install `id`, or the
   first 8 characters of the id when it is "".  The value is allowed (a title) or the default
   "", so it parses as a string. */
static wp_err device_name_put(sctx *c, const char id[17])
{
    uint8_t item[17];
    item[0] = 'd';
    memcpy(item + 1, id, 16);
    const uint8_t *json = NULL;
    size_t json_len = 0;
    wp_err e = wp_effective_value(c->in->store->cache, item, sizeof item, (const uint8_t *)"name",
                                  4, c->arena, &json, &json_len);
    if (e != WP_ERR_OK)
        return e;
    bool valid = false;
    wp_json_doc doc;
    e = wp_json_parse(json, json_len, c->arena, &valid, &doc);
    if (e != WP_ERR_OK)
        return e;
    WP_ASSERT(valid && doc.nodes[0].kind == WP_JSON_STRING);
    const wp_span name = doc.nodes[0].text;
    return name.len == 0 ? wp_buf_append(&c->scratch, id, 8)
                         : wp_buf_append(&c->scratch, doc.strings + name.off, name.len);
}

/* 1.15: "This device: <name>", a line per other device, and the conflict copies. */
static wp_err devices_make(sctx *c, wp_screen *out)
{
    wp_store *store = c->in->store;
    wp_buf_clear(&c->scratch);
    wp_err e = wp_buf_append_str(&c->scratch, "This device: ");
    if (e == WP_ERR_OK)
        e = device_name_put(c, store->install_id);
    if (e == WP_ERR_OK)
        e = scratch_text(c, &out->this_device);
    wp_buf rows;
    wp_buf_init(&rows);
    if (e == WP_ERR_OK)
        e = wp_entries_devices(store->cache, store->install_id, &rows);
    const size_t n = rows.len / sizeof(wp_entries_device);
    wp_device_line *lines = wp_arena_alloc(c->arena, n * sizeof *lines);
    if (e == WP_ERR_OK && lines == NULL)
        e = WP_ERR_NO_MEMORY;
    for (size_t i = 0; e == WP_ERR_OK && i < n; i++) {
        wp_entries_device row;
        memcpy(&row, rows.data + i * sizeof row, sizeof row);
        wp_buf_clear(&c->scratch);
        e = device_name_put(c, row.d);
        if (e == WP_ERR_OK)
            e = wp_buf_append_str(&c->scratch, " \xc2\xb7 ");
        if (e == WP_ERR_OK)
            e = wp_fmt_last_change(&c->scratch, row.last, c->in->today_start);
        if (e == WP_ERR_OK)
            e = scratch_text(c, &lines[i].text);
    }
    wp_buf_free(&rows);
    if (e != WP_ERR_OK)
        return e;
    out->devices = n > 0 ? lines : NULL;
    out->device_count = n;
    if (store->conflict_copies == 0)
        return WP_ERR_OK;
    wp_buf_clear(&c->scratch);
    e = wp_fmt_conflicts(&c->scratch, store->conflict_copies);
    return e == WP_ERR_OK ? scratch_text(c, &out->conflict_copies) : e;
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
        if (c->in->clock_in_range && big_l - 600000 < out->next_change)
            out->next_change = big_l - 600000; /* the least of the times (10.10 may be earlier) */
    }
    if (store->folder_error)
        out->folder_error = WP_LABEL_FOLDER_ERROR;
    return devices_make(c, out);
}

/* 8.5, 8.6: the opened note. */
static wp_err note_make(sctx *c, wp_screen *out)
{
    const wp_items *items = c->in->items;
    const wp_ui *ui = c->in->ui;
    size_t x =
        wp_items_task(items, (const uint8_t *)ui->note_task.text, strlen(ui->note_task.text));
    WP_ASSERT(x != SIZE_MAX);
    const wp_task_rec *t = &items->tasks[x];
    out->note_task = t->id;
    out->note_minutes = ui->note_minutes;
    wp_buf_clear(&c->scratch);
    wp_err e = wp_buf_append_str(&c->scratch, "Use ");
    if (e == WP_ERR_OK)
        e = wp_fmt_minutes(&c->scratch, ui->note_minutes);
    if (e == WP_ERR_OK)
        e = scratch_text(c, &out->note_use);
    wp_buf_clear(&c->scratch);
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(&c->scratch, "Keep ");
    /* 8.5: "Keep no length" when `len` is 0. */
    if (e == WP_ERR_OK)
        e = t->len > 0 ? wp_fmt_minutes(&c->scratch, t->len)
                       : wp_buf_append_str(&c->scratch, "no length");
    if (e == WP_ERR_OK)
        e = scratch_text(c, &out->note_keep);
    wp_buf_clear(&c->scratch);
    if (e == WP_ERR_OK)
        e = plain_text(c, wp_notes_last(&c->scratch, items->tasks, items->task_count, x),
                       &out->note_lines[0]);
    if (e != WP_ERR_OK)
        return e;
    out->note_lines[0].colour = WP_COLOUR_GREY;
    out->note_line_count = 1;
    if (!t->place.on_day)
        return WP_ERR_OK;
    bool amber = false;
    wp_buf_clear(&c->scratch);
    e = plain_text(c,
                   wp_notes_after(&c->scratch, items->tasks, items->task_count, items->budget, x,
                                  ui->note_minutes, &amber),
                   &out->note_lines[1]);
    if (e != WP_ERR_OK)
        return e;
    out->note_lines[1].colour = amber ? WP_COLOUR_AMBER : WP_COLOUR_GREY;
    out->note_line_count = 2;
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
    wp_err e = card_make(c, index, CARD_TASK_VIEW, card);
    if (e != WP_ERR_OK)
        return e;
    out->task = card;
    if (card_untimed(c, index)) { /* 6.6 */
        const wp_field typed = {WP_FIELD_TYPED_MINUTES, {{0}}, 0};
        out->typed_label = WP_LABEL_HOW_LONG_FIELD;
        out->typed_done = t->done_at;
        e = input_make(c, typed, &out->typed_minutes);
        if (e != WP_ERR_OK)
            return e;
    }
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
    /* 3.13: for a task on a day and for an occurrence. */
    out->task_has_repeat_control = t->place.on_day || t->occurrence;
    out->task_repeat = t->repeat_shown;
    const size_t *order;
    size_t count;
    e = wp_lists_steps(items->steps, items->step_count, wp_items_step_owner(items, index), c->arena,
                       &order, &count);
    if (e != WP_ERR_OK)
        return e;
    wp_step *steps = wp_arena_alloc(c->arena, count * sizeof *steps);
    if (!steps)
        return WP_ERR_NO_MEMORY;
    for (size_t i = 0; i < count; i++) {
        const wp_step_rec *s = &items->steps[order[i]];
        wp_field st = {WP_FIELD_STEP_TITLE, s->id, 0};
        steps[i].step = s->id;
        steps[i].ticked = wp_items_step_ticked(items, index, order[i]);
        steps[i].icon = s->icon;
        e = input_make(c, st, &steps[i].title);
        if (e != WP_ERR_OK)
            return e;
    }
    out->steps = steps;
    out->step_count = count;
    return WP_ERR_OK;
}

/* 6.5: the question and its field, or the time it comes in next_change. */
static wp_err question_make(sctx *c, wp_screen *out)
{
    const wp_screen_in *in = c->in;
    if (!c->running || in->store->unavailable)
        return WP_ERR_OK;
    const size_t t = wp_items_task(in->items, c->run_task, c->run_len);
    const int len = t == SIZE_MAX ? 0 : in->items->tasks[t].len;
    if (wp_timer_question(c->run_start, len, in->snooze, in->now)) {
        const wp_field field = {WP_FIELD_MINUTES_SPENT, {{0}}, 0};
        out->question = WP_LABEL_QUESTION;
        return input_make(c, field, &out->minutes_spent);
    }
    const int64_t limit = wp_timer_limit(c->run_start, len, in->snooze);
    if (in->clock_in_range && limit <= (INT64_MAX - c->run_start) / 60000) {
        const int64_t due = c->run_start + limit * 60000;
        if (due > in->now && due < out->next_change)
            out->next_change = due;
    }
    return WP_ERR_OK;
}

/* 10.9: the chips of `date`, every visible task on it in the order of the parts and 4.2. */
static wp_err chips_make(sctx *c, wp_date date, wp_month_day *out)
{
    const wp_items *items = c->in->items;
    wp_lists_part parts[WP_PART_COUNT];
    wp_err e = wp_lists_day(items->tasks, items->task_count, date, c->arena, parts);
    if (e != WP_ERR_OK)
        return e;
    size_t n = 0;
    for (int p = 0; p < WP_PART_COUNT; p++)
        n += parts[p].count;
    wp_chip *chips = wp_arena_alloc(c->arena, n * sizeof *chips);
    if (!chips)
        return WP_ERR_NO_MEMORY;
    size_t k = 0;
    for (int p = 0; e == WP_ERR_OK && p < WP_PART_COUNT; p++) {
        for (size_t i = 0; e == WP_ERR_OK && i < parts[p].count; i++) {
            const wp_task_rec *t = &items->tasks[parts[p].task[i]];
            wp_chip *chip = &chips[k++];
            chip->task = t->id;
            chip->icon = t->icon;
            chip->ticked = t->done;
            chip->part = p;
            e = copy_text(c, t->title, t->title_len, &chip->title);
        }
    }
    out->chips = n == 0 ? NULL : chips;
    out->chip_count = n;
    return e;
}

/* 10.9: the Month view. */
static wp_err month_make(sctx *c, wp_screen *out)
{
    const wp_date month = c->in->ui->month;
    wp_date grid[42];
    const size_t n = wp_views_month_grid(month, grid);
    wp_month_day *days = wp_arena_alloc(c->arena, n * sizeof *days);
    if (!days)
        return WP_ERR_NO_MEMORY;
    wp_day_format(month, out->month.text);
    wp_buf_clear(&c->scratch);
    wp_err e = wp_day_long_text(&c->scratch, month); /* "1 December 2026": drop "1 " */
    if (e == WP_ERR_OK)
        e = copy_text(c, c->scratch.data + 2, c->scratch.len - 2, &out->month_title);
    for (size_t i = 0; e == WP_ERR_OK && i < n; i++) {
        wp_month_day *d = &days[i];
        memset(d, 0, sizeof *d);
        d->in_month = grid[i].year == month.year && grid[i].month == month.month;
        if (!wp_views_in_range(grid[i]))
            continue;
        wp_day_format(grid[i], d->day.text);
        d->today = wp_day_compare(grid[i], c->in->today) == 0;
        char number[3] = {0};
        number[0] = (char)(grid[i].day >= 10 ? '0' + grid[i].day / 10 : '0' + grid[i].day);
        number[1] = (char)(grid[i].day >= 10 ? '0' + grid[i].day % 10 : '\0');
        e = copy_text(c, number, strlen(number), &d->number);
        if (e == WP_ERR_OK)
            e = chips_make(c, grid[i], d);
    }
    out->month_days = days;
    out->month_day_count = n;
    return e;
}

/* 3.12: the open add sheet. */
static wp_err add_make(sctx *c, wp_screen *out)
{
    const wp_addsheet *d = c->in->add;
    wp_add_sheet *a = wp_arena_alloc(c->arena, sizeof *a);
    wp_add_step *steps = wp_arena_alloc(c->arena, d->step_count * sizeof *steps);
    if (!a || !steps)
        return WP_ERR_NO_MEMORY;
    memset(a, 0, sizeof *a);
    a->icon = d->icon;
    a->prio = d->prio;
    a->on_day = d->on_day;
    a->part = d->part;
    a->start = d->start;
    const wp_field title = {WP_FIELD_ADD_TITLE, {{0}}, 0};
    const wp_field length = {WP_FIELD_ADD_LENGTH, {{0}}, 0};
    const wp_field step = {WP_FIELD_ADD_STEP, {{0}}, 0};
    wp_err e = input_make(c, title, &a->title);
    if (e == WP_ERR_OK) { /* "Save" would write: the title cleaned is not empty */
        wp_buf clean;
        wp_buf_init(&clean);
        e = wp_title_clean(&clean, (const uint8_t *)a->title.content, strlen(a->title.content));
        a->can_save = e == WP_ERR_OK && clean.len > 0 && !c->in->store->unavailable;
        wp_buf_free(&clean);
    }
    if (e == WP_ERR_OK)
        e = input_make(c, length, &a->length);
    if (e == WP_ERR_OK)
        e = input_make(c, step, &a->create_step);
    if (e == WP_ERR_OK && d->on_day) {
        wp_day_format(d->day, a->day.text);
        wp_buf_clear(&c->scratch);
        e = wp_day_long_text(&c->scratch, d->day);
        if (e == WP_ERR_OK)
            e = scratch_text(c, &a->date);
    }
    for (size_t i = 0; e == WP_ERR_OK && i < d->step_count; i++) {
        steps[i].key = d->steps[i].key;
        e = copy_text(c, d->steps[i].title.data, d->steps[i].title.len, &steps[i].title);
    }
    a->steps = d->step_count == 0 ? NULL : steps;
    a->step_count = d->step_count;
    out->add = a;
    return e;
}

wp_err wp_screen_build(const wp_screen_in *in, wp_arena *arena, wp_screen *out)
{
    sctx c = {in, arena, {0}, false, NULL, 0, 0, SIZE_MAX, SIZE_MAX};
    wp_buf_init(&c.scratch);
    memset(out, 0, sizeof *out);
    out->view = in->ui->view;
    out->banner = in->store->unavailable ? WP_LABEL_UNAVAILABLE : NULL;
    out->can_edit = !in->store->unavailable;
    out->next_change = INT64_MAX;
    wp_err e = wp_ownrun_get(in->store, arena, &c.running, &c.run_task, &c.run_len, &c.run_start);
    if (e != WP_ERR_OK) {
        wp_buf_free(&c.scratch);
        return e;
    }
    if (c.running) {
        const size_t t = wp_items_task(in->items, c.run_task, c.run_len);
        if (t != SIZE_MAX && in->items->tasks[t].visible && !in->items->tasks[t].done)
            c.running_card = t;
    }
    e = next_find(&c, out);
    if (e == WP_ERR_OK && in->ui->view == WP_VIEW_DAY)
        e = days_make(&c, out);
    if (e == WP_ERR_OK && in->ui->view == WP_VIEW_MONTH)
        e = month_make(&c, out);
    if (e == WP_ERR_OK && in->ui->view == WP_VIEW_SETTINGS)
        e = settings_make(&c, out);
    else if (e == WP_ERR_OK) /* 10.2: beside the days in the Day view */
        e = todo_make(&c, out);
    if (e == WP_ERR_OK && in->ui->panel)
        e = panel_make(&c, out);
    if (e == WP_ERR_OK && in->ui->task_open)
        e = task_view_make(&c, out);
    if (e == WP_ERR_OK && in->ui->note_open)
        e = note_make(&c, out);
    if (e == WP_ERR_OK && in->ui->add_open)
        e = add_make(&c, out);
    if (e == WP_ERR_OK) {
        wp_undoline deleted;
        e = wp_undoline_deleted(in->undo, in->store->cache, in->items, arena, &deleted);
        if (e == WP_ERR_OK)
            out->delete_undo = undo_offer(&deleted);
    }
    if (e == WP_ERR_OK && in->clock_in_range) { /* 7.4: the next undo slot to go */
        int64_t expiry = wp_undo_next_expiry(in->undo);
        if (expiry < out->next_change)
            out->next_change = expiry;
    }
    if (e == WP_ERR_OK)
        e = question_make(&c, out);
    if (e == WP_ERR_OK)
        e = glance_make(&c, out);
    wp_buf_free(&c.scratch);
    return e;
}
