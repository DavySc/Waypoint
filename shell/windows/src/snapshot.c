#include "snapshot.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* One walk over the screen, run twice: first to measure, then to copy.
   Arrays go first in the block, each at an aligned offset; texts follow. */
typedef struct cursor {
    char *base;    /* NULL while measuring */
    size_t arrays; /* next free offset of the array area */
    size_t texts;  /* next free offset of the text area */
} cursor;

/* Every array starts at a multiple of 16 bytes: enough for any type the
   screen holds, on every target (MSVC's C has no max_align_t). */
#define ALIGN ((size_t)16)

static size_t round_up(size_t n)
{
    return (n + ALIGN - 1) / ALIGN * ALIGN;
}

static const char *text(cursor *c, const char *s)
{
    if (s == NULL) {
        return NULL;
    }
    size_t n = strlen(s) + 1;
    size_t at = c->texts;
    c->texts += n;
    if (c->base == NULL) {
        return NULL;
    }
    memcpy(c->base + at, s, n);
    return c->base + at;
}

static void *array(cursor *c, const void *src, size_t count, size_t size)
{
    if (src == NULL || count == 0) {
        return NULL;
    }
    size_t at = c->arrays;
    c->arrays += round_up(count * size);
    if (c->base == NULL) {
        return NULL;
    }
    memcpy(c->base + at, src, count * size);
    return c->base + at;
}

static void wtext(cursor *c, wp_text *t)
{
    t->text = text(c, t->text);
}

static void winput(cursor *c, wp_input *in)
{
    in->content = text(c, in->content);
}

static void offer(cursor *c, wp_undo_offer *u)
{
    u->text = text(c, u->text);
}

static void card(cursor *c, wp_card *k)
{
    k->icon = text(c, k->icon);
    k->title = text(c, k->title);
    k->priority = text(c, k->priority);
    for (size_t i = 0; i < k->text_count && i < 4; i++) {
        wtext(c, &k->texts[i]);
    }
    k->timer_display = text(c, k->timer_display);
    offer(c, &k->length_undo);
    offer(c, &k->typed_undo); /* 6.6: "Saved N · Undo" */
    /* 10.7: the steps of an unfolded card. */
    const wp_card_step *steps = k->steps;
    wp_card_step *sdst = array(c, steps, k->step_count, sizeof *steps);
    for (size_t i = 0; i < k->step_count; i++) {
        const char *title = text(c, steps[i].title);
        const char *icon = text(c, steps[i].icon);
        if (sdst != NULL) {
            sdst[i].title = title;
            sdst[i].icon = icon;
        }
    }
    k->steps = sdst;
}

/* Copies `count` cards and what they point to; returns the copy. */
static const wp_card *cards(cursor *c, const wp_card *src, size_t count)
{
    wp_card *dst = array(c, src, count, sizeof *src);
    for (size_t i = 0; i < count; i++) {
        wp_card k = src[i];
        card(c, &k);
        if (dst != NULL) {
            dst[i] = k;
        }
    }
    return dst;
}

/* `s` is a copy of the screen; its pointers still point into the core's.
   The walk replaces each with a pointer into the block. */
static void walk(cursor *c, wp_screen *s)
{
    s->banner = text(c, s->banner);
    /* All WP_DAYS_MAX: the core leaves the ones past day_count zero. */
    for (size_t d = 0; d < WP_DAYS_MAX; d++) {
        wp_shown_day *sd = &s->days[d];
        sd->weekday = text(c, sd->weekday);
        sd->date = text(c, sd->date);
        wtext(c, &sd->day_line);
        for (size_t p = 0; p < WP_PART_COUNT; p++) {
            wp_part *part = &sd->parts[p];
            part->heading = text(c, part->heading);
            part->cards = cards(c, part->cards, part->card_count);
            winput(c, &part->create);
        }
        offer(c, &sd->move_undo);
        sd->next_text = text(c, sd->next_text); /* 10.9 */
    }

    /* 10.8: the glance, in every view. */
    for (size_t d = 0; d < 2; d++) {
        wp_glance_day *gd = &s->glance[d];
        gd->weekday = text(c, gd->weekday);
        gd->date = text(c, gd->date);
        wtext(c, &gd->day_line);
        const wp_glance_card *gsrc = gd->cards;
        wp_glance_card *gcdst = array(c, gsrc, gd->card_count, sizeof *gsrc);
        for (size_t i = 0; i < gd->card_count; i++) {
            wp_glance_card gc = gsrc[i];
            card(c, &gc.card);
            if (gcdst != NULL) {
                gcdst[i] = gc;
            }
        }
        gd->cards = gcdst;
    }
    s->running = cards(c, s->running, s->running != NULL ? 1 : 0);

    const wp_group *groups = s->groups;
    wp_group *gdst = array(c, groups, s->group_count, sizeof *groups);
    for (size_t g = 0; g < s->group_count; g++) {
        wp_group grp = groups[g];
        grp.heading = text(c, grp.heading);
        grp.cards = cards(c, grp.cards, grp.card_count);
        winput(c, &grp.create);
        if (gdst != NULL) {
            gdst[g] = grp;
        }
    }
    s->groups = gdst;
    offer(c, &s->move_undo);

    const wp_suggestion *sugs = s->suggestions;
    wp_suggestion *gsdst = array(c, sugs, s->suggestion_count, sizeof *sugs);
    for (size_t i = 0; i < s->suggestion_count; i++) {
        wp_suggestion sg = sugs[i];
        sg.title = text(c, sg.title);
        sg.icon = text(c, sg.icon);
        sg.reason = text(c, sg.reason);
        if (gsdst != NULL) {
            gsdst[i] = sg;
        }
    }
    s->suggestions = gsdst;

    for (size_t d = 0; d < 7; d++) {
        winput(c, &s->budgets[d]);
    }
    s->folder = text(c, s->folder);
    s->damaged_lines = text(c, s->damaged_lines);
    s->clock_warning = text(c, s->clock_warning);
    s->folder_error = text(c, s->folder_error);
    /* 1.15: this device, the other devices, the conflict copies. */
    s->this_device = text(c, s->this_device);
    const wp_device_line *devs = s->devices;
    wp_device_line *ddst = array(c, devs, s->device_count, sizeof *devs);
    for (size_t i = 0; i < s->device_count; i++) {
        const char *line = text(c, devs[i].text);
        if (ddst != NULL) {
            ddst[i].text = line;
        }
    }
    s->devices = ddst;
    s->conflict_copies = text(c, s->conflict_copies);
    offer(c, &s->delete_undo);

    s->task = cards(c, s->task, s->task != NULL ? 1 : 0);
    winput(c, &s->task_title);
    winput(c, &s->task_length);
    winput(c, &s->create_step);
    /* 6.6: "How long did it take?" (typed_done is copied with the screen). */
    s->typed_label = text(c, s->typed_label);
    winput(c, &s->typed_minutes);
    const wp_step *steps = s->steps;
    wp_step *sdst = array(c, steps, s->step_count, sizeof *steps);
    for (size_t i = 0; i < s->step_count; i++) {
        wp_step st = steps[i];
        winput(c, &st.title);
        st.icon = text(c, st.icon);
        if (sdst != NULL) {
            sdst[i] = st;
        }
    }
    s->steps = sdst;

    const wp_offer *offers = s->offers;
    wp_offer *odst = array(c, offers, s->offer_count, sizeof *offers);
    for (size_t i = 0; i < s->offer_count; i++) {
        wp_offer o = offers[i];
        o.title = text(c, o.title);
        o.length = text(c, o.length);
        for (size_t l = 0; l < o.line_count && l < 2; l++) {
            wtext(c, &o.lines[l]);
        }
        if (odst != NULL) {
            odst[i] = o;
        }
    }
    s->offers = odst;

    s->note_use = text(c, s->note_use);
    s->note_keep = text(c, s->note_keep);
    for (size_t l = 0; l < s->note_line_count && l < 2; l++) {
        wtext(c, &s->note_lines[l]);
    }
    s->question = text(c, s->question);
    winput(c, &s->minutes_spent);

    /* 10.9: the Month view. */
    s->month_title = text(c, s->month_title);
    const wp_month_day *mdays = s->month_days;
    wp_month_day *mdst = array(c, mdays, s->month_day_count, sizeof *mdays);
    for (size_t i = 0; i < s->month_day_count; i++) {
        wp_month_day md = mdays[i];
        md.number = text(c, md.number);
        const wp_chip *chips = md.chips;
        wp_chip *cdst = array(c, chips, md.chip_count, sizeof *chips);
        for (size_t k = 0; k < md.chip_count; k++) {
            wp_chip ch = chips[k];
            ch.icon = text(c, ch.icon);
            ch.title = text(c, ch.title);
            if (cdst != NULL) {
                cdst[k] = ch;
            }
        }
        md.chips = cdst;
        if (mdst != NULL) {
            mdst[i] = md;
        }
    }
    s->month_days = mdst;

    /* 3.12: the add sheet. */
    const wp_add_sheet *add = s->add;
    wp_add_sheet *adst = array(c, add, add != NULL ? 1 : 0, sizeof *add);
    if (add != NULL) {
        wp_add_sheet a = *add;
        winput(c, &a.title);
        a.icon = text(c, a.icon);
        a.date = text(c, a.date);
        winput(c, &a.length);
        winput(c, &a.create_step);
        const wp_add_step *asteps = a.steps;
        wp_add_step *astdst = array(c, asteps, a.step_count, sizeof *asteps);
        for (size_t i = 0; i < a.step_count; i++) {
            wp_add_step st = asteps[i];
            st.title = text(c, st.title);
            if (astdst != NULL) {
                astdst[i] = st;
            }
        }
        a.steps = astdst;
        if (adst != NULL) {
            *adst = a;
        }
    }
    s->add = adst;
}

wpw_snapshot *wpw_snapshot_copy(const wp_screen *screen, uint64_t seq)
{
    return wpw_snapshot_copy_watch(screen, seq, NULL);
}

wpw_snapshot *wpw_snapshot_copy_watch(const wp_screen *screen, uint64_t seq,
                                      const char *watch_folder)
{
    cursor m = {NULL, 0, 0};
    wp_screen measure = *screen;
    walk(&m, &measure);
    (void)text(&m, watch_folder);

    size_t head = round_up(sizeof(wpw_snapshot));
    size_t arrays = m.arrays;
    char *block = malloc(head + arrays + m.texts);
    if (block == NULL) {
        return NULL;
    }
    wpw_snapshot *snap = (wpw_snapshot *)(void *)block;
    snap->seq = seq;
    snap->status = WP_OK;
    snap->exit_message = NULL;
    snap->screen = *screen;
    cursor c = {block + head, 0, arrays};
    walk(&c, &snap->screen);
    snap->watch_folder = text(&c, watch_folder);
    snap->export_seq = 0;
    snap->export_ok = false;
    return snap;
}

wpw_snapshot *wpw_snapshot_exit(wp_status status, const char *message, uint64_t seq)
{
    size_t n = message != NULL ? strlen(message) + 1 : 0;
    size_t head = round_up(sizeof(wpw_snapshot));
    char *block = calloc(1, head + n);
    if (block == NULL) {
        return NULL;
    }
    wpw_snapshot *snap = (wpw_snapshot *)(void *)block;
    snap->seq = seq;
    snap->status = status;
    if (message != NULL) {
        memcpy(block + head, message, n);
        snap->exit_message = block + head;
    }
    return snap;
}

void wpw_snapshot_free(wpw_snapshot *snapshot)
{
    free(snapshot);
}
