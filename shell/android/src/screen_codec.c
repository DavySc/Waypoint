#include "screen_codec.h"

#include <stdlib.h>
#include <string.h>

typedef struct out {
    uint8_t *p;
    size_t len;
    size_t cap;
    bool failed;
} out;

static void put(out *o, const void *data, size_t n)
{
    if (o->failed) {
        return;
    }
    if (o->len + n > o->cap) {
        size_t cap = o->cap ? o->cap : 4096;
        while (cap < o->len + n) {
            cap *= 2;
        }
        uint8_t *p = realloc(o->p, cap);
        if (p == NULL) {
            o->failed = true;
            return;
        }
        o->p = p;
        o->cap = cap;
    }
    memcpy(o->p + o->len, data, n);
    o->len += n;
}

static void u8(out *o, uint8_t v)
{
    put(o, &v, 1);
}

static void i64(out *o, int64_t v)
{
    uint8_t b[8];
    uint64_t u = (uint64_t)v;
    for (int i = 0; i < 8; i++) {
        b[i] = (uint8_t)(u >> (8 * i));
    }
    put(o, b, 8);
}

static void i32(out *o, int64_t v)
{
    uint8_t b[4];
    uint32_t u = (uint32_t)(int32_t)v;
    for (int i = 0; i < 4; i++) {
        b[i] = (uint8_t)(u >> (8 * i));
    }
    put(o, b, 4);
}

static void boolean(out *o, bool v)
{
    u8(o, v ? 1 : 0);
}

static void str(out *o, const char *s)
{
    if (s == NULL) {
        i32(o, -1);
        return;
    }
    size_t n = strlen(s);
    if (n > INT32_MAX) {
        o->failed = true;
        return;
    }
    i32(o, (int64_t)n);
    put(o, s, n);
}

static void text(out *o, const wp_text *t)
{
    str(o, t->text);
    i32(o, t->colour);
    boolean(o, t->tappable);
}

static void input(out *o, const wp_input *in)
{
    str(o, in->content);
    boolean(o, in->enabled);
}

static void undo(out *o, const wp_undo_offer *u)
{
    str(o, u->text);
    str(o, u->task.text);
    i32(o, u->field);
    i64(o, u->stamp.l);
    i64(o, u->stamp.c);
    str(o, u->stamp.d);
}

static void card(out *o, const wp_card *c)
{
    str(o, c->task.text);
    str(o, c->icon);
    str(o, c->title);
    boolean(o, c->ticked);
    str(o, c->priority);
    size_t n = c->text_count < 4 ? c->text_count : 4;
    i32(o, (int64_t)n);
    for (size_t i = 0; i < n; i++) {
        text(o, &c->texts[i]);
    }
    i32(o, c->timer);
    str(o, c->timer_display);
    undo(o, &c->length_undo);
    i32(o, c->fold);
    size_t ns = c->fold == WP_FOLD_UNFOLDED ? c->step_count : 0;
    i32(o, (int64_t)ns);
    for (size_t i = 0; i < ns; i++) {
        str(o, c->steps[i].step.text);
        str(o, c->steps[i].title);
        boolean(o, c->steps[i].ticked);
        str(o, c->steps[i].icon);
    }
    undo(o, &c->typed_undo);
}

/* A card of the glance (10.8) or the running card: the card, then all its
   steps (no fold there). */
static void glance_card(out *o, const wp_card *c)
{
    card(o, c);
    i32(o, (int64_t)c->step_count);
    for (size_t i = 0; i < c->step_count; i++) {
        str(o, c->steps[i].step.text);
        str(o, c->steps[i].title);
        boolean(o, c->steps[i].ticked);
        str(o, c->steps[i].icon);
    }
}

static void cards(out *o, const wp_card *c, size_t n)
{
    i32(o, (int64_t)n);
    for (size_t i = 0; i < n; i++) {
        card(o, &c[i]);
    }
}

static void encode_screen(out *o, const wp_screen *s)
{
    i32(o, s->view);
    str(o, s->banner);
    boolean(o, s->can_edit);

    size_t days = s->day_count < WP_DAYS_MAX ? s->day_count : WP_DAYS_MAX;
    i32(o, (int64_t)days);
    for (size_t d = 0; d < days; d++) {
        const wp_shown_day *sd = &s->days[d];
        str(o, sd->day.text);
        str(o, sd->weekday);
        str(o, sd->date);
        text(o, &sd->day_line);
        for (size_t p = 0; p < WP_PART_COUNT; p++) {
            str(o, sd->parts[p].heading);
            cards(o, sd->parts[p].cards, sd->parts[p].card_count);
            input(o, &sd->parts[p].create);
        }
        undo(o, &sd->move_undo);
        boolean(o, sd->has_next);
        str(o, sd->has_next ? sd->next.text : NULL);
        str(o, sd->next_text);
    }

    i32(o, (int64_t)s->group_count);
    for (size_t g = 0; g < s->group_count; g++) {
        str(o, s->groups[g].heading);
        cards(o, s->groups[g].cards, s->groups[g].card_count);
        i32(o, s->groups[g].prio);
        input(o, &s->groups[g].create);
    }
    undo(o, &s->move_undo);
    i32(o, (int64_t)s->suggestion_count);
    for (size_t i = 0; i < s->suggestion_count; i++) {
        str(o, s->suggestions[i].title);
        str(o, s->suggestions[i].icon);
        str(o, s->suggestions[i].reason);
        boolean(o, s->suggestions[i].added);
    }

    for (size_t b = 0; b < 7; b++) {
        input(o, &s->budgets[b]);
    }
    str(o, s->folder);
    str(o, s->damaged_lines);
    str(o, s->clock_warning);
    str(o, s->folder_error);
    undo(o, &s->delete_undo);

    boolean(o, s->task != NULL);
    if (s->task != NULL) {
        card(o, s->task);
        input(o, &s->task_title);
        input(o, &s->task_length);
        input(o, &s->create_step);
        boolean(o, s->task_has_start_control);
        i32(o, s->task_start);
        str(o, s->typed_label);
        input(o, &s->typed_minutes);
        i64(o, s->typed_done);
        i32(o, (int64_t)s->step_count);
        for (size_t i = 0; i < s->step_count; i++) {
            str(o, s->steps[i].step.text);
            input(o, &s->steps[i].title);
            boolean(o, s->steps[i].ticked);
            str(o, s->steps[i].icon);
        }
    }

    boolean(o, s->panel_open);
    str(o, s->panel_open ? s->panel_day.text : NULL);
    i32(o, (int64_t)s->offer_count);
    for (size_t i = 0; i < s->offer_count; i++) {
        const wp_offer *f = &s->offers[i];
        str(o, f->task.text);
        str(o, f->title);
        str(o, f->length);
        size_t n = f->line_count < 2 ? f->line_count : 2;
        i32(o, (int64_t)n);
        for (size_t l = 0; l < n; l++) {
            text(o, &f->lines[l]);
        }
        boolean(o, f->primary);
    }

    str(o, s->note_use);
    str(o, s->note_keep);
    str(o, s->note_task.text);
    i32(o, s->note_minutes);
    size_t nl = s->note_line_count < 2 ? s->note_line_count : 2;
    i32(o, (int64_t)nl);
    for (size_t l = 0; l < nl; l++) {
        text(o, &s->note_lines[l]);
    }

    str(o, s->question);
    input(o, &s->minutes_spent);

    i64(o, s->next_change);

    /* 10.9: the Month view (no month and no place outside it). */
    str(o, s->month_title != NULL ? s->month.text : NULL);
    str(o, s->month_title);
    i32(o, (int64_t)s->month_day_count);
    for (size_t i = 0; i < s->month_day_count; i++) {
        const wp_month_day *d = &s->month_days[i];
        str(o, d->day.text[0] != '\0' ? d->day.text : NULL);
        str(o, d->number);
        boolean(o, d->in_month);
        boolean(o, d->today);
        i32(o, (int64_t)d->chip_count);
        for (size_t k = 0; k < d->chip_count; k++) {
            const wp_chip *c = &d->chips[k];
            str(o, c->task.text);
            str(o, c->icon);
            str(o, c->title);
            boolean(o, c->ticked);
            i32(o, c->part);
        }
    }

    /* 3.12: the add sheet, when it is open. */
    const wp_add_sheet *a = s->add;
    boolean(o, a != NULL);
    if (a != NULL) {
        input(o, &a->title);
        str(o, a->icon);
        i32(o, a->prio);
        boolean(o, a->on_day);
        str(o, a->on_day ? a->day.text : NULL);
        str(o, a->date);
        i32(o, a->part);
        i32(o, a->start);
        input(o, &a->length);
        i32(o, (int64_t)a->step_count);
        for (size_t i = 0; i < a->step_count; i++) {
            i32(o, a->steps[i].key);
            str(o, a->steps[i].title);
        }
        input(o, &a->create_step);
        boolean(o, a->can_save);
    }

    /* 10.8: the glance, the running card and the next task (10.10). */
    size_t gn = s->glance_count < 2 ? s->glance_count : 2;
    i32(o, (int64_t)gn);
    for (size_t d = 0; d < gn; d++) {
        const wp_glance_day *gd = &s->glance[d];
        str(o, gd->day.text);
        str(o, gd->weekday);
        str(o, gd->date);
        text(o, &gd->day_line);
        i32(o, (int64_t)gd->card_count);
        for (size_t i = 0; i < gd->card_count; i++) {
            glance_card(o, &gd->cards[i].card);
            i32(o, gd->cards[i].part);
            i32(o, gd->cards[i].start);
            i32(o, gd->cards[i].len);
        }
    }
    boolean(o, s->running != NULL);
    if (s->running != NULL) {
        glance_card(o, s->running);
    }
    i64(o, s->run_start);
    boolean(o, s->has_next);
    str(o, s->has_next ? s->next.text : NULL);

    /* 1.15: this device, the other devices, the conflict copies (v10). */
    str(o, s->this_device);
    i32(o, (int64_t)s->device_count);
    for (size_t i = 0; i < s->device_count; i++) {
        str(o, s->devices[i].text);
    }
    str(o, s->conflict_copies);
}

uint8_t *wpa_encode_snapshot(const wpw_snapshot *snapshot, size_t *len)
{
    out o = {0};
    u8(&o, WPA_CODEC_VERSION);
    i64(&o, (int64_t)snapshot->seq);
    i32(&o, snapshot->status);
    str(&o, snapshot->exit_message);
    if (snapshot->status == WP_OK) {
        encode_screen(&o, &snapshot->screen);
    }
    if (o.failed) {
        free(o.p);
        return NULL;
    }
    *len = o.len;
    return o.p;
}
