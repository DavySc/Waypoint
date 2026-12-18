/*
 * The wp_screen of waypoint.h as canonical JSON, the M3 projection of docs/PLAN.md H13b (item 3 of
 * "Harness items": screen_json.h).  Not part of the core.  Written by the test author for
 * screen_test.c (WO-3.10); WO-3.12 and later checks may include it.
 *
 * The text is what harness/vectors/gen.py _canon writes for the reference's screen() after
 * _project:
 *   - keys sorted, no spaces; a string escaped only for '"', '\\' and the control characters
 *     (as \u00xx), anything else as its bytes; a text is cut at its first NUL (H13b d), because
 *     the shell sees a C string;
 *   - the parts the later milestones own are not in it: day_line, move_undo, delete_undo, the
 *     panel, the note, the question, and in every card the timer, timer_display and length_undo
 *     (H13b c).  screen_unset says whether those, and everything of a view that is not shown,
 *     are zero as waypoint.h says (the projection must not hide a stray value); from M5 on the
 *     timer parts and the question are set, and screen_unset holds them to what 10.3 and 6.5
 *     allow together;
 *   - "next_change" is null for INT64_MAX;
 *   - "task" is null when the task view is closed, "start" null for task_start -1.
 *   M4 (WO-4.07, docs/PLAN.md H13c; screen_json_m4 and screen_unset_mode 2): the M4 projection keeps
 *   what M3's left out of M4's: day.line, day.moved, todo.moved, deleted, panel, and in every card
 *   len_undo and len_undo_stamp, and "note":null|{"keep","lines":[text],"minutes","task","use"}
 *   (8.5, 8.6); from M5 on (D-M5-10) also, in every card, "timer":"start"|"stop"|null and
 *   "timer_display":S|null, and at the top level "question":null|{"minutes_spent":input,"text"}.
   Edge batch 2 (docs/PLAN.md D-L-6): in M4, a card gains "typed_undo":undo line|null (its "task"
   the segment's id) and the task view "typed":null|{"done":N,"minutes":input,"text"} (6.6).
 *   undo line {"stamp":[l,c,"d"],"task","text"}, text {"colour","tappable","text"}, panel offer
 *   {"length","lines":[text],"primary","task","title"}; a card gains "len_undo":S|null and
 *   "len_undo_stamp":[l,c,"d"]|null; day gains "line":text and "moved":undo line|null; todo gains
 *   "moved"; the top level gains "deleted":undo line|null and "panel":[offer]|null.
 *   {"banner":S|null,"can_edit":B,"day":null|{"date","day","parts":[{"cards","create",
 *   "heading"}],"weekday"},"next_change":N|null,"settings":null|{"budgets":[input],
 *   "clock_warning","conflict_copies","damaged","devices":[S],"folder","folder_error",
 *   "this_device"},"task":null|{"card","create_step",
 *   "has_start_control","length","start","steps":[{"step","ticked","title"}],"title"},
 *   "todo":null|{"create","groups":[{"cards","heading"}]},"view":"day"|"todo"|"settings"}
 *   card {"icon","priority","task","texts":[{"colour","tappable","text"}],"ticked","title"}
 *   Steps on cards (docs/PLAN.md D-S-2): a card gains "fold":null|"folded"|"unfolded" and
 *   "steps":[{"step","ticked","title"}] (empty unless unfolded), in every projection.
 *   Step icons (docs/PLAN.md D-I-4): each step of a card and of the task view gains "icon".
 *   input {"content","enabled"}
 *   Design views (docs/PLAN.md D-V-1 to D-V-4): "day" is the first day shown (days[0]); the top
 *   level gains "next_days": null outside the Day view, else [day] of days[1..day_count); "todo"
 *   is also set in the Day view (the To-do list beside the days); M4 gains "panel_day":S|null.
 */
#ifndef WP_TEST_SCREEN_JSON_H
#define WP_TEST_SCREEN_JSON_H

#include "buf.h"
#include "vec.h"
#include "waypoint.h"

static inline void sj_put(wp_buf *b, const char *s)
{
    if (wp_buf_append_str(b, s) != WP_ERR_OK)
        vec_die("out of memory in screen_json (the allocation hook must be off)");
}

static inline void sj_string(wp_buf *b, const char *s)
{
    if (!s) {
        sj_put(b, "null");
        return;
    }
    sj_put(b, "\"");
    for (; *s; s++) {
        unsigned char ch = (unsigned char)*s;
        if (ch == '"')
            sj_put(b, "\\\"");
        else if (ch == '\\')
            sj_put(b, "\\\\");
        else if (ch < 0x20) {
            char esc[8];
            snprintf(esc, sizeof esc, "\\u%04x", (unsigned)ch);
            sj_put(b, esc);
        } else {
            if (wp_buf_append_byte(b, ch) != WP_ERR_OK)
                vec_die("out of memory in screen_json");
        }
    }
    sj_put(b, "\"");
}

static inline void sj_bool(wp_buf *b, bool v)
{
    sj_put(b, v ? "true" : "false");
}

static inline void sj_int(wp_buf *b, long long v)
{
    char text[32];
    snprintf(text, sizeof text, "%lld", v);
    sj_put(b, text);
}

static inline void sj_input(wp_buf *b, const wp_input *in)
{
    sj_put(b, "{\"content\":");
    sj_string(b, in->content);
    sj_put(b, ",\"enabled\":");
    sj_bool(b, in->enabled);
    sj_put(b, "}");
}

/* 1 while screen_json_m4 writes: the cards carry the undo line of their length. */
static int sj_m4;
/* 4.5: the To-do list also holds "suggested" (screen_json_sug). */
static int sj_sug;
/* 10.9, 3.12: the top level also holds "month" and "add" (screen_json_ma). */
static int sj_ma;

/* 10.9: "month":null|{"days":[{"chips":[{"icon","part","task","ticked","title"}],"day":S|null,
   "in_month","number":S|null,"today"}],"month":"YYYY-MM","title"} */
static inline void sj_month(wp_buf *b, const wp_screen *s)
{
    if (s->view != WP_VIEW_MONTH) {
        sj_put(b, "null");
        return;
    }
    sj_put(b, "{\"days\":[");
    for (size_t i = 0; i < s->month_day_count; i++) {
        const wp_month_day *d = &s->month_days[i];
        sj_put(b, i ? ",{\"chips\":[" : "{\"chips\":[");
        for (size_t k = 0; k < d->chip_count; k++) {
            const wp_chip *c = &d->chips[k];
            sj_put(b, k ? ",{\"icon\":" : "{\"icon\":");
            sj_string(b, c->icon);
            sj_put(b, ",\"part\":");
            sj_int(b, c->part);
            sj_put(b, ",\"task\":");
            sj_string(b, c->task.text);
            sj_put(b, ",\"ticked\":");
            sj_bool(b, c->ticked);
            sj_put(b, ",\"title\":");
            sj_string(b, c->title);
            sj_put(b, "}");
        }
        sj_put(b, "],\"day\":");
        sj_string(b, d->day.text[0] ? d->day.text : NULL);
        sj_put(b, ",\"in_month\":");
        sj_bool(b, d->in_month);
        sj_put(b, ",\"number\":");
        sj_string(b, d->number);
        sj_put(b, ",\"today\":");
        sj_bool(b, d->today);
        sj_put(b, "}");
    }
    char month[11];
    memcpy(month, s->month.text, sizeof month);
    month[7] = '\0';
    sj_put(b, "],\"month\":");
    sj_string(b, month);
    sj_put(b, ",\"title\":");
    sj_string(b, s->month_title);
    sj_put(b, "}");
}

/* 3.12: "add":null|{"can_save","create_step","date","day","icon","length","part","prio",
   "start","steps":[{"key","title"}],"title"} */
static inline void sj_add(wp_buf *b, const wp_add_sheet *a)
{
    if (!a) {
        sj_put(b, "null");
        return;
    }
    sj_put(b, "{\"can_save\":");
    sj_bool(b, a->can_save);
    sj_put(b, ",\"create_step\":");
    sj_input(b, &a->create_step);
    sj_put(b, ",\"date\":");
    sj_string(b, a->date);
    sj_put(b, ",\"day\":");
    sj_string(b, a->on_day ? a->day.text : NULL);
    sj_put(b, ",\"icon\":");
    sj_string(b, a->icon);
    sj_put(b, ",\"length\":");
    sj_input(b, &a->length);
    sj_put(b, ",\"part\":");
    if (a->on_day)
        sj_int(b, a->part);
    else
        sj_put(b, "null");
    sj_put(b, ",\"prio\":");
    sj_int(b, a->prio);
    sj_put(b, ",\"start\":");
    if (a->start < 0)
        sj_put(b, "null");
    else
        sj_int(b, a->start);
    sj_put(b, ",\"steps\":[");
    for (size_t i = 0; i < a->step_count; i++) {
        sj_put(b, i ? ",{\"key\":" : "{\"key\":");
        sj_int(b, a->steps[i].key);
        sj_put(b, ",\"title\":");
        sj_string(b, a->steps[i].title);
        sj_put(b, "}");
    }
    sj_put(b, "],\"title\":");
    sj_input(b, &a->title);
    sj_put(b, "}");
}

static inline void sj_stamp(wp_buf *b, const wp_stamp *s)
{
    sj_put(b, "[");
    sj_int(b, (long long)s->l);
    sj_put(b, ",");
    sj_int(b, (long long)s->c);
    sj_put(b, ",");
    sj_string(b, s->d);
    sj_put(b, "]");
}

/* null when there is no offer. */
static inline void sj_undo_line(wp_buf *b, const wp_undo_offer *u)
{
    if (!u->text) {
        sj_put(b, "null");
        return;
    }
    sj_put(b, "{\"stamp\":");
    sj_stamp(b, &u->stamp);
    sj_put(b, ",\"task\":");
    sj_string(b, u->task.text);
    sj_put(b, ",\"text\":");
    sj_string(b, u->text);
    sj_put(b, "}");
}

static inline void sj_text(wp_buf *b, const wp_text *t)
{
    static const char *colour[] = {"plain", "amber", "grey"};
    sj_put(b, "{\"colour\":");
    sj_string(b, (unsigned)t->colour < 3 ? colour[t->colour] : "?");
    sj_put(b, ",\"tappable\":");
    sj_bool(b, t->tappable);
    sj_put(b, ",\"text\":");
    sj_string(b, t->text);
    sj_put(b, "}");
}

/* 3.13: the `every` of 2.1 a wp_repeat stands for, NULL for WP_REPEAT_NEVER. */
static inline const char *sj_repeat(wp_repeat r)
{
    static const char *every[] = {NULL, "day", "weekday", "week", "month"};
    return (unsigned)r < 5 ? every[r] : "?";
}

static inline void sj_card(wp_buf *b, const wp_card *c)
{
    static const char *colour[] = {"plain", "amber", "grey"};
    static const char *fold[] = {NULL, "folded", "unfolded"};
    sj_put(b, "{\"fold\":");
    sj_string(b, (unsigned)c->fold < 3 ? fold[c->fold] : "?");
    sj_put(b, ",\"icon\":");
    sj_string(b, c->icon);
    if (sj_m4) {
        sj_put(b, ",\"len_undo\":");
        sj_string(b, c->length_undo.text);
        sj_put(b, ",\"len_undo_stamp\":");
        if (c->length_undo.text)
            sj_stamp(b, &c->length_undo.stamp);
        else
            sj_put(b, "null");
    }
    sj_put(b, ",\"priority\":");
    sj_string(b, c->priority);
    sj_put(b, ",\"repeat\":");
    sj_string(b, sj_repeat(c->repeat));
    sj_put(b, ",\"steps\":[");
    for (size_t i = 0; i < c->step_count; i++) {
        if (i)
            sj_put(b, ",");
        sj_put(b, "{\"icon\":");
        sj_string(b, c->steps[i].icon);
        sj_put(b, ",\"step\":");
        sj_string(b, c->steps[i].step.text);
        sj_put(b, ",\"ticked\":");
        sj_bool(b, c->steps[i].ticked);
        sj_put(b, ",\"title\":");
        sj_string(b, c->steps[i].title);
        sj_put(b, "}");
    }
    sj_put(b, "]");
    sj_put(b, ",\"task\":");
    sj_string(b, c->task.text);
    sj_put(b, ",\"texts\":[");
    for (size_t i = 0; i < c->text_count && i < 4; i++) {
        if (i)
            sj_put(b, ",");
        sj_put(b, "{\"colour\":");
        sj_string(b, (unsigned)c->texts[i].colour < 3 ? colour[c->texts[i].colour] : "?");
        sj_put(b, ",\"tappable\":");
        sj_bool(b, c->texts[i].tappable);
        sj_put(b, ",\"text\":");
        sj_string(b, c->texts[i].text);
        sj_put(b, "}");
    }
    sj_put(b, "],\"ticked\":");
    sj_bool(b, c->ticked);
    if (sj_m4) { /* 10.3, 10.4 (docs/PLAN.md D-M5-10) */
        static const char *timer[] = {NULL, "start", "stop"};
        sj_put(b, ",\"timer\":");
        if ((unsigned)c->timer < 3)
            sj_string(b, timer[c->timer]);
        else
            sj_put(b, "\"?\"");
        sj_put(b, ",\"timer_display\":");
        sj_string(b, c->timer_display);
    }
    sj_put(b, ",\"title\":");
    sj_string(b, c->title);
    if (sj_m4) {
        sj_put(b, ",\"typed_undo\":"); /* 6.6, 7.5 (docs/PLAN.md D-L-6) */
        sj_undo_line(b, &c->typed_undo);
    }
    sj_put(b, "}");
}

static inline void sj_cards(wp_buf *b, const wp_card *cards, size_t n)
{
    sj_put(b, "[");
    for (size_t i = 0; i < n; i++) {
        if (i)
            sj_put(b, ",");
        sj_card(b, &cards[i]);
    }
    sj_put(b, "]");
}

/* A day of the Day view: {"date","day",("line","moved" in M4),"parts","weekday"}. */
static inline void sj_day(wp_buf *out, const wp_shown_day *d)
{
    sj_put(out, "{\"date\":");
    sj_string(out, d->date);
    sj_put(out, ",\"day\":");
    sj_string(out, d->day.text);
    if (sj_m4) {
        sj_put(out, ",\"line\":");
        sj_text(out, &d->day_line);
        sj_put(out, ",\"moved\":");
        sj_undo_line(out, &d->move_undo);
        sj_put(out, ",\"next\":"); /* 10.10 */
        if (d->has_next) {
            sj_put(out, "{\"task\":");
            sj_string(out, d->next.text);
            sj_put(out, ",\"text\":");
            sj_string(out, d->next_text);
            sj_put(out, "}");
        } else {
            sj_put(out, "null");
        }
    }
    sj_put(out, ",\"parts\":[");
    for (int p = 0; p < WP_PART_COUNT; p++) {
        if (p)
            sj_put(out, ",");
        sj_put(out, "{\"cards\":");
        sj_cards(out, d->parts[p].cards, d->parts[p].card_count);
        sj_put(out, ",\"create\":");
        sj_input(out, &d->parts[p].create);
        sj_put(out, ",\"heading\":");
        sj_string(out, d->parts[p].heading);
        sj_put(out, "}");
    }
    sj_put(out, "],\"weekday\":");
    sj_string(out, d->weekday);
    sj_put(out, "}");
}

/* 10.8, 10.10: the glance (M4 projection). */
static inline void sj_glance(wp_buf *out, const wp_screen *s)
{
    sj_put(out, "{\"days\":[");
    for (size_t k = 0; k < s->glance_count && k < 2; k++) {
        const wp_glance_day *d = &s->glance[k];
        sj_put(out, k ? ",{\"cards\":[" : "{\"cards\":[");
        for (size_t i = 0; i < d->card_count; i++) {
            sj_put(out, i ? ",{\"card\":" : "{\"card\":");
            sj_card(out, &d->cards[i].card);
            sj_put(out, ",\"len\":");
            sj_int(out, d->cards[i].len);
            sj_put(out, ",\"part\":");
            sj_int(out, d->cards[i].part);
            sj_put(out, ",\"start\":");
            if (d->cards[i].start < 0)
                sj_put(out, "null");
            else
                sj_int(out, d->cards[i].start);
            sj_put(out, "}");
        }
        sj_put(out, "],\"date\":");
        sj_string(out, d->date);
        sj_put(out, ",\"day\":");
        sj_string(out, d->day.text);
        sj_put(out, ",\"line\":");
        sj_text(out, &d->day_line);
        sj_put(out, ",\"weekday\":");
        sj_string(out, d->weekday);
        sj_put(out, "}");
    }
    sj_put(out, "],\"next\":");
    sj_string(out, s->has_next ? s->next.text : NULL);
    sj_put(out, ",\"run_start\":");
    if (s->running)
        sj_int(out, (long long)s->run_start);
    else
        sj_put(out, "null");
    sj_put(out, ",\"running\":");
    if (s->running)
        sj_card(out, s->running);
    else
        sj_put(out, "null");
    sj_put(out, "}");
}

/* Append the canonical JSON of `s` (NUL-terminated) to `out`.  Not for use while
   wp_buf_fail_after is armed. */
/* 8.5, 8.6: the opened note, or null. */
static inline void sj_note(wp_buf *b, const wp_screen *s)
{
    if (s->note_use == NULL) {
        sj_put(b, "null");
        return;
    }
    sj_put(b, "{\"keep\":");
    sj_string(b, s->note_keep);
    sj_put(b, ",\"lines\":[");
    for (size_t k = 0; k < s->note_line_count && k < 2; k++) {
        if (k)
            sj_put(b, ",");
        sj_text(b, &s->note_lines[k]);
    }
    sj_put(b, "],\"minutes\":");
    sj_int(b, s->note_minutes);
    sj_put(b, ",\"task\":");
    sj_string(b, s->note_task.text);
    sj_put(b, ",\"use\":");
    sj_string(b, s->note_use);
    sj_put(b, "}");
}

static inline void screen_json(wp_buf *out, const wp_screen *s)
{
    static const char *view[] = {"day", "todo", "settings", "month"};
    if (sj_ma) {
        sj_put(out, "{\"add\":");
        sj_add(out, s->add);
        sj_put(out, ",\"banner\":");
    } else {
        sj_put(out, "{\"banner\":");
    }
    sj_string(out, s->banner);
    sj_put(out, ",\"can_edit\":");
    sj_bool(out, s->can_edit);
    sj_put(out, ",\"day\":");
    if (s->view == WP_VIEW_DAY && s->day_count > 0)
        sj_day(out, &s->days[0]);
    else
        sj_put(out, "null");
    if (sj_m4) {
        sj_put(out, ",\"deleted\":");
        sj_undo_line(out, &s->delete_undo);
        sj_put(out, ",\"glance\":");
        sj_glance(out, s);
    }
    if (sj_ma) {
        sj_put(out, ",\"month\":");
        sj_month(out, s);
    }
    sj_put(out, ",\"next_change\":");
    if (s->next_change == INT64_MAX)
        sj_put(out, "null");
    else
        sj_int(out, (long long)s->next_change);
    sj_put(out, ",\"next_days\":");
    if (s->view == WP_VIEW_DAY) {
        sj_put(out, "[");
        for (size_t i = 1; i < s->day_count && i < WP_DAYS_MAX; i++) {
            if (i > 1)
                sj_put(out, ",");
            sj_day(out, &s->days[i]);
        }
        sj_put(out, "]");
    } else {
        sj_put(out, "null");
    }
    if (sj_m4) {
        sj_put(out, ",\"note\":");
        sj_note(out, s);
        sj_put(out, ",\"panel\":");
        if (!s->panel_open) {
            sj_put(out, "null");
        } else {
            sj_put(out, "[");
            for (size_t i = 0; i < s->offer_count; i++) {
                const wp_offer *o = &s->offers[i];
                if (i)
                    sj_put(out, ",");
                sj_put(out, "{\"length\":");
                sj_string(out, o->length);
                sj_put(out, ",\"lines\":[");
                for (size_t k = 0; k < o->line_count && k < 2; k++) {
                    if (k)
                        sj_put(out, ",");
                    sj_text(out, &o->lines[k]);
                }
                sj_put(out, "],\"primary\":");
                sj_bool(out, o->primary);
                sj_put(out, ",\"task\":");
                sj_string(out, o->task.text);
                sj_put(out, ",\"title\":");
                sj_string(out, o->title);
                sj_put(out, "}");
            }
            sj_put(out, "]");
        }
        sj_put(out, ",\"panel_day\":");
        sj_string(out, s->panel_open ? s->panel_day.text : NULL);
        sj_put(out, ",\"question\":"); /* 6.5 */
        if (s->question) {
            sj_put(out, "{\"minutes_spent\":");
            sj_input(out, &s->minutes_spent);
            sj_put(out, ",\"text\":");
            sj_string(out, s->question);
            sj_put(out, "}");
        } else {
            sj_put(out, "null");
        }
    }
    sj_put(out, ",\"settings\":");
    if (s->view == WP_VIEW_SETTINGS) {
        sj_put(out, "{\"budgets\":[");
        for (int i = 0; i < 7; i++) {
            if (i)
                sj_put(out, ",");
            sj_input(out, &s->budgets[i]);
        }
        sj_put(out, "],\"clock_warning\":");
        sj_string(out, s->clock_warning);
        sj_put(out, ",\"conflict_copies\":");
        sj_string(out, s->conflict_copies);
        sj_put(out, ",\"damaged\":");
        sj_string(out, s->damaged_lines);
        sj_put(out, ",\"devices\":[");
        for (size_t i = 0; i < s->device_count; i++) {
            if (i)
                sj_put(out, ",");
            sj_string(out, s->devices[i].text);
        }
        sj_put(out, "],\"folder\":");
        sj_string(out, s->folder);
        sj_put(out, ",\"folder_error\":");
        sj_string(out, s->folder_error);
        sj_put(out, ",\"this_device\":");
        sj_string(out, s->this_device);
        sj_put(out, "}");
    } else {
        sj_put(out, "null");
    }
    sj_put(out, ",\"task\":");
    if (s->task) {
        sj_put(out, "{\"card\":");
        sj_card(out, s->task);
        sj_put(out, ",\"create_step\":");
        sj_input(out, &s->create_step);
        sj_put(out, ",\"has_repeat_control\":");
        sj_bool(out, s->task_has_repeat_control);
        sj_put(out, ",\"has_start_control\":");
        sj_bool(out, s->task_has_start_control);
        sj_put(out, ",\"length\":");
        sj_input(out, &s->task_length);
        sj_put(out, ",\"repeat\":");
        sj_string(out, sj_repeat(s->task_repeat));
        sj_put(out, ",\"start\":");
        if (s->task_start < 0)
            sj_put(out, "null");
        else
            sj_int(out, s->task_start);
        sj_put(out, ",\"steps\":[");
        for (size_t i = 0; i < s->step_count; i++) {
            if (i)
                sj_put(out, ",");
            sj_put(out, "{\"icon\":");
            sj_string(out, s->steps[i].icon);
            sj_put(out, ",\"step\":");
            sj_string(out, s->steps[i].step.text);
            sj_put(out, ",\"ticked\":");
            sj_bool(out, s->steps[i].ticked);
            sj_put(out, ",\"title\":");
            sj_input(out, &s->steps[i].title);
            sj_put(out, "}");
        }
        sj_put(out, "],\"title\":");
        sj_input(out, &s->task_title);
        if (sj_m4) { /* 6.6 */
            sj_put(out, ",\"typed\":");
            if (s->typed_label) {
                sj_put(out, "{\"done\":");
                sj_int(out, (long long)s->typed_done);
                sj_put(out, ",\"minutes\":");
                sj_input(out, &s->typed_minutes);
                sj_put(out, ",\"text\":");
                sj_string(out, s->typed_label);
                sj_put(out, "}");
            } else {
                sj_put(out, "null");
            }
        }
        sj_put(out, "}");
    } else {
        sj_put(out, "null");
    }
    sj_put(out, ",\"todo\":");
    if (s->view == WP_VIEW_TODO || s->view == WP_VIEW_DAY ||
        s->view == WP_VIEW_MONTH) { /* 10.2: beside the days and the month */
        sj_put(out, "{\"groups\":[");
        for (size_t g = 0; g < s->group_count; g++) {
            if (g)
                sj_put(out, ",");
            sj_put(out, "{\"cards\":");
            sj_cards(out, s->groups[g].cards, s->groups[g].card_count);
            sj_put(out, ",\"create\":");
            if (s->groups[g].prio >= 0)
                sj_input(out, &s->groups[g].create);
            else
                sj_put(out, "null");
            sj_put(out, ",\"heading\":");
            sj_string(out, s->groups[g].heading);
            sj_put(out, "}");
        }
        sj_put(out, "]");
        if (sj_m4) {
            sj_put(out, ",\"moved\":");
            sj_undo_line(out, &s->move_undo);
        }
        if (sj_sug) {
            sj_put(out, ",\"suggested\":[");
            for (size_t i = 0; i < s->suggestion_count; i++) {
                const wp_suggestion *g = &s->suggestions[i];
                sj_put(out, i ? ",{\"added\":" : "{\"added\":");
                sj_put(out, g->added ? "true" : "false");
                sj_put(out, ",\"icon\":");
                sj_string(out, g->icon);
                sj_put(out, ",\"reason\":");
                sj_string(out, g->reason);
                sj_put(out, ",\"title\":");
                sj_string(out, g->title);
                sj_put(out, "}");
            }
            sj_put(out, "]");
        }
        sj_put(out, "}");
    } else {
        sj_put(out, "null");
    }
    sj_put(out, ",\"view\":");
    sj_string(out, (unsigned)s->view < 4 ? view[s->view] : "?");
    sj_put(out, "}");
    if (wp_buf_terminate(out) != WP_ERR_OK)
        vec_die("out of memory in screen_json");
}

/* The M4 projection (see the top): the same, with the M4 parts. */
static inline void screen_json_m4(wp_buf *out, const wp_screen *s)
{
    sj_m4 = 1;
    screen_json(out, s);
    sj_m4 = 0;
}

/* The M4 projection with the suggested tasks of 4.5 (api_ui_sug.tsv). */
static inline void screen_json_sug(wp_buf *out, const wp_screen *s)
{
    sj_sug = 1;
    screen_json_m4(out, s);
    sj_sug = 0;
}

/* The projection of api_ui_ma.tsv (10.9, 3.12): screen_json_sug with "month" and "add". */
static inline void screen_json_ma(wp_buf *out, const wp_screen *s)
{
    sj_ma = 1;
    screen_json_sug(out, s);
    sj_ma = 0;
}

/* ---- What the projection leaves out must still be zero ----------------------------------- */

static inline bool sj_zero_bytes(const char *p, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (p[i])
            return false;
    return true;
}

static inline bool sj_zero_input(const wp_input *in)
{
    return in->content == NULL && !in->enabled;
}

static inline bool sj_zero_undo(const wp_undo_offer *u)
{
    return u->text == NULL && sj_zero_bytes(u->task.text, sizeof u->task.text) && u->field == 0 &&
           u->stamp.l == 0 && u->stamp.c == 0 && sj_zero_bytes(u->stamp.d, sizeof u->stamp.d);
}

/* mode 0: the cards' length undo is zero (M3); 1: the M4 parts are not looked at
   (the M3 rows on a core that has M4); 2: the M4 parts are shown and the card's undo is looked at
   only as a whole (text, task, field and stamp set together or all zero).  In every mode the
   timer parts are looked at as a whole (10.3, 10.4): the display exactly on the card with Stop,
   no control on a ticked card. */
static inline bool sj_card_later_zero(const wp_card *c, int mode)
{
    if ((unsigned)c->timer > (unsigned)WP_TIMER_STOP ||
        (c->timer_display != NULL) != (c->timer == WP_TIMER_STOP) ||
        (c->ticked && c->timer != WP_TIMER_NONE))
        return false;
    if (mode == 0)
        return sj_zero_undo(&c->length_undo) && sj_zero_undo(&c->typed_undo);
    if (mode == 2 && c->length_undo.text == NULL && !sj_zero_undo(&c->length_undo))
        return false;
    if (mode == 2 && c->typed_undo.text == NULL)
        return sj_zero_undo(&c->typed_undo);
    return true;
}

/* NULL when every member that must be zero is, else a name of the first that is not.  `mode` as
   above: 0 the M3 projection (nothing of M4 is shown), 1 the M3 projection on a core that shows
   the M4 parts (they are not looked at, except that the panel is closed), 2 the M4 projection
   (what M5 and M6 own is zero; the panel is open only in the Day view with an offer; an undo line
   outside its view is zero). */
static inline const char *screen_unset_mode(const wp_screen *s, int mode)
{
    bool day = s->view == WP_VIEW_DAY, todo = s->view == WP_VIEW_TODO,
         settings = s->view == WP_VIEW_SETTINGS, month = s->view == WP_VIEW_MONTH;
    if (!day && !todo && !settings && !month)
        return "view out of range";
    if (month ? (s->month_title == NULL || s->month_day_count < 28 || s->month_day_count > 42 ||
                 s->month_day_count % 7 != 0)
              : (!sj_zero_bytes(s->month.text, sizeof s->month.text) || s->month_title ||
                 s->month_days || s->month_day_count))
        return "the Month view members (10.9)";
    if (settings && s->add)
        return "the add sheet in Settings (10.2)";
    if (mode == 0 && (!sj_zero_undo(&s->move_undo) || !sj_zero_undo(&s->delete_undo)))
        return "move_undo or delete_undo";
    if (mode == 2) {
        if (settings && !sj_zero_undo(&s->move_undo))
            return "move_undo in Settings";
        if (s->move_undo.text == NULL && !sj_zero_undo(&s->move_undo))
            return "move_undo without a text";
        if (s->delete_undo.text == NULL && !sj_zero_undo(&s->delete_undo))
            return "delete_undo without a text";
        if (s->panel_open ? (!day || s->offers == NULL || s->offer_count == 0)
                          : (s->offers != NULL || s->offer_count != 0 ||
                             !sj_zero_bytes(s->panel_day.text, sizeof s->panel_day.text)))
            return "panel";
    } else if (s->panel_open || s->offers != NULL || s->offer_count != 0 ||
               !sj_zero_bytes(s->panel_day.text, sizeof s->panel_day.text)) {
        return "panel";
    }
    /* The notes of 8.4-8.6 are on under every projection; the M4 projection shows the opened
       note.  Closed, every member of it is zero; open, it has one or two lines. */
    if (s->note_use == NULL
            ? (s->note_keep || !sj_zero_bytes(s->note_task.text, sizeof s->note_task.text) ||
               s->note_minutes != 0 || s->note_line_count != 0 || s->note_lines[0].text ||
               s->note_lines[1].text)
            : (s->note_keep == NULL || s->note_line_count < 1 || s->note_line_count > 2 ||
               (s->note_line_count == 1 && s->note_lines[1].text)))
        return "note";
    if (s->question == NULL ? !sj_zero_input(&s->minutes_spent) : s->minutes_spent.content == NULL)
        return "question";
    if (day && (s->day_count < 1 || s->day_count > WP_DAYS_MAX))
        return "day_count in the Day view (must be 1 to WP_DAYS_MAX)";
    for (size_t k = 0; k < WP_DAYS_MAX; k++) {
        const wp_shown_day *d = &s->days[k];
        if (day && k < s->day_count) {
            if (mode == 0 && (d->day_line.text == NULL || d->day_line.text[0] != '\0' ||
                              d->day_line.colour != WP_COLOUR_PLAIN || d->day_line.tappable))
                return "day_line in the Day view (must be \"\", plain, not tappable)";
            if (mode != 0 && (d->day_line.text == NULL || d->day_line.text[0] == '\0'))
                return "day_line in the Day view (must not be empty)";
            if (mode == 0 && !sj_zero_undo(&d->move_undo))
                return "a day's move_undo";
            if (mode == 2 && d->move_undo.text == NULL && !sj_zero_undo(&d->move_undo))
                return "a day's move_undo without a text";
            for (int p = 0; p < WP_PART_COUNT; p++)
                for (size_t i = 0; i < d->parts[p].card_count; i++)
                    if (!sj_card_later_zero(&d->parts[p].cards[i], mode))
                        return "a card's timer or undo";
            continue;
        }
        if (!sj_zero_bytes(d->day.text, sizeof d->day.text) || d->weekday || d->date ||
            d->day_line.text || d->day_line.colour != WP_COLOUR_PLAIN || d->day_line.tappable ||
            !sj_zero_undo(&d->move_undo))
            return "the members of a day that is not shown";
        for (int p = 0; p < WP_PART_COUNT; p++)
            if (d->parts[p].heading || d->parts[p].cards || d->parts[p].card_count ||
                !sj_zero_input(&d->parts[p].create))
                return "a part of a day that is not shown";
    }
    if (!day && s->day_count != 0)
        return "day_count outside the Day view";
    /* 10.10: the next line, on today only, all set or all zero. */
    for (size_t k = 0; k < WP_DAYS_MAX; k++) {
        const wp_shown_day *d = &s->days[k];
        if (d->has_next ? (!day || k >= s->day_count || d->next_text == NULL || !s->has_next ||
                           strcmp(d->next.text, s->next.text) != 0)
                        : (d->next_text || !sj_zero_bytes(d->next.text, sizeof d->next.text)))
            return "a day's next line";
    }
    /* 10.8: the glance, in every view. */
    if (s->glance_count < 1 || s->glance_count > 2)
        return "glance_count (must be 1 or 2)";
    for (size_t k = 0; k < 2; k++) {
        const wp_glance_day *g = &s->glance[k];
        if (k < s->glance_count) {
            if (g->weekday == NULL || g->date == NULL || g->day_line.text == NULL ||
                g->day_line.tappable || (g->card_count > 0 && g->cards == NULL))
                return "a day of the glance";
            for (size_t i = 0; i < g->card_count; i++)
                if (g->cards[i].card.fold != WP_FOLD_NONE ||
                    !sj_card_later_zero(&g->cards[i].card, mode == 0 ? 1 : mode))
                    return "a card of the glance";
        } else if (!sj_zero_bytes((const char *)g, sizeof *g)) {
            return "the glance's day after 9999-12-31";
        }
    }
    if (s->running ? s->running->timer != WP_TIMER_STOP || s->running->fold != WP_FOLD_NONE
                   : s->run_start != 0)
        return "the glance's running card";
    if (!s->has_next && !sj_zero_bytes(s->next.text, sizeof s->next.text))
        return "the next task without one";
    if (todo || day || month) {
        for (size_t g = 0; g < s->group_count; g++)
            for (size_t i = 0; i < s->groups[g].card_count; i++)
                if (!sj_card_later_zero(&s->groups[g].cards[i], mode))
                    return "a card's timer or undo";
    } else if (s->groups || s->group_count) {
        return "the To-do members outside the Day and To-do views";
    }
    if (!settings) {
        for (int i = 0; i < 7; i++)
            if (!sj_zero_input(&s->budgets[i]))
                return "budgets outside Settings";
        if (s->folder || s->damaged_lines || s->clock_warning || s->folder_error ||
            s->this_device || s->devices || s->device_count || s->conflict_copies)
            return "the Settings lines outside Settings";
    }
    if (s->task) {
        if (!sj_card_later_zero(s->task, mode))
            return "the task card's timer or undo";
        if (s->typed_label == NULL && (!sj_zero_input(&s->typed_minutes) || s->typed_done != 0))
            return "the typed field without its label (6.6)";
        if (s->typed_label != NULL && s->typed_minutes.content == NULL)
            return "the typed field's content (6.6)";
    } else if (s->typed_label || !sj_zero_input(&s->typed_minutes) || s->typed_done != 0) {
        return "the typed field while the task view is closed (6.6)";
    } else if (!sj_zero_input(&s->task_title) || !sj_zero_input(&s->task_length) ||
               !sj_zero_input(&s->create_step) || s->task_has_start_control || s->task_start != 0 ||
               s->steps || s->step_count) {
        return "the task view members while it is closed";
    }
    return NULL;
}

/* The M3 projection: a core that shows the M4 parts is held to what M3 showed only where the two
   agree (mode 1). */
#ifdef WP_HAS_M4_SCREEN
#define SJ_M3_MODE 1
#else
#define SJ_M3_MODE 0
#endif
static inline const char *screen_unset(const wp_screen *s)
{
    return screen_unset_mode(s, SJ_M3_MODE);
}

#endif
