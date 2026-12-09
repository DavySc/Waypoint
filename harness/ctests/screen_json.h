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
 *     are zero as waypoint.h says (the projection must not hide a stray value);
 *   - "next_change" is null for INT64_MAX;
 *   - "task" is null when the task view is closed, "start" null for task_start -1.
 *   {"banner":S|null,"can_edit":B,"day":null|{"date","day","parts":[{"cards","create",
 *   "heading"}],"weekday"},"next_change":N|null,"settings":null|{"budgets":[input],
 *   "clock_warning","damaged","folder","folder_error"},"task":null|{"card","create_step",
 *   "has_start_control","length","start","steps":[{"step","ticked","title"}],"title"},
 *   "todo":null|{"create","groups":[{"cards","heading"}]},"view":"day"|"todo"|"settings"}
 *   card {"icon","priority","task","texts":[{"colour","tappable","text"}],"ticked","title"}
 *   input {"content","enabled"}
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

static inline void sj_card(wp_buf *b, const wp_card *c)
{
    static const char *colour[] = {"plain", "amber", "grey"};
    sj_put(b, "{\"icon\":");
    sj_string(b, c->icon);
    sj_put(b, ",\"priority\":");
    sj_string(b, c->priority);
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
    sj_put(b, ",\"title\":");
    sj_string(b, c->title);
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

/* Append the canonical JSON of `s` (NUL-terminated) to `out`.  Not for use while
   wp_buf_fail_after is armed. */
static inline void screen_json(wp_buf *out, const wp_screen *s)
{
    static const char *view[] = {"day", "todo", "settings"};
    sj_put(out, "{\"banner\":");
    sj_string(out, s->banner);
    sj_put(out, ",\"can_edit\":");
    sj_bool(out, s->can_edit);
    sj_put(out, ",\"day\":");
    if (s->view == WP_VIEW_DAY) {
        sj_put(out, "{\"date\":");
        sj_string(out, s->date);
        sj_put(out, ",\"day\":");
        sj_string(out, s->day.text);
        sj_put(out, ",\"parts\":[");
        for (int p = 0; p < WP_PART_COUNT; p++) {
            if (p)
                sj_put(out, ",");
            sj_put(out, "{\"cards\":");
            sj_cards(out, s->parts[p].cards, s->parts[p].card_count);
            sj_put(out, ",\"create\":");
            sj_input(out, &s->parts[p].create);
            sj_put(out, ",\"heading\":");
            sj_string(out, s->parts[p].heading);
            sj_put(out, "}");
        }
        sj_put(out, "],\"weekday\":");
        sj_string(out, s->weekday);
        sj_put(out, "}");
    } else {
        sj_put(out, "null");
    }
    sj_put(out, ",\"next_change\":");
    if (s->next_change == INT64_MAX)
        sj_put(out, "null");
    else
        sj_int(out, (long long)s->next_change);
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
        sj_put(out, ",\"damaged\":");
        sj_string(out, s->damaged_lines);
        sj_put(out, ",\"folder\":");
        sj_string(out, s->folder);
        sj_put(out, ",\"folder_error\":");
        sj_string(out, s->folder_error);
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
        sj_put(out, ",\"has_start_control\":");
        sj_bool(out, s->task_has_start_control);
        sj_put(out, ",\"length\":");
        sj_input(out, &s->task_length);
        sj_put(out, ",\"start\":");
        if (s->task_start < 0)
            sj_put(out, "null");
        else
            sj_int(out, s->task_start);
        sj_put(out, ",\"steps\":[");
        for (size_t i = 0; i < s->step_count; i++) {
            if (i)
                sj_put(out, ",");
            sj_put(out, "{\"step\":");
            sj_string(out, s->steps[i].step.text);
            sj_put(out, ",\"ticked\":");
            sj_bool(out, s->steps[i].ticked);
            sj_put(out, ",\"title\":");
            sj_input(out, &s->steps[i].title);
            sj_put(out, "}");
        }
        sj_put(out, "],\"title\":");
        sj_input(out, &s->task_title);
        sj_put(out, "}");
    } else {
        sj_put(out, "null");
    }
    sj_put(out, ",\"todo\":");
    if (s->view == WP_VIEW_TODO) {
        sj_put(out, "{\"create\":");
        sj_input(out, &s->create_todo);
        sj_put(out, ",\"groups\":[");
        for (size_t g = 0; g < s->group_count; g++) {
            if (g)
                sj_put(out, ",");
            sj_put(out, "{\"cards\":");
            sj_cards(out, s->groups[g].cards, s->groups[g].card_count);
            sj_put(out, ",\"heading\":");
            sj_string(out, s->groups[g].heading);
            sj_put(out, "}");
        }
        sj_put(out, "]}");
    } else {
        sj_put(out, "null");
    }
    sj_put(out, ",\"view\":");
    sj_string(out, (unsigned)s->view < 3 ? view[s->view] : "?");
    sj_put(out, "}");
    if (wp_buf_terminate(out) != WP_ERR_OK)
        vec_die("out of memory in screen_json");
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

static inline bool sj_card_later_zero(const wp_card *c)
{
    return c->timer == WP_TIMER_NONE && c->timer_display == NULL && sj_zero_undo(&c->length_undo);
}

/* NULL when every member that must be zero is, else a name of the first that is not. */
static inline const char *screen_unset(const wp_screen *s)
{
    bool day = s->view == WP_VIEW_DAY, todo = s->view == WP_VIEW_TODO,
         settings = s->view == WP_VIEW_SETTINGS;
    if (!day && !todo && !settings)
        return "view out of range";
    if (!sj_zero_undo(&s->move_undo))
        return "move_undo";
    if (!sj_zero_undo(&s->delete_undo))
        return "delete_undo";
    if (s->panel_open || s->offers != NULL || s->offer_count != 0)
        return "panel";
    if (s->note_use || s->note_keep ||
        !sj_zero_bytes(s->note_task.text, sizeof s->note_task.text) || s->note_minutes != 0)
        return "note";
    if (s->question != NULL || !sj_zero_input(&s->minutes_spent))
        return "question";
    if (day) {
        if (s->day_line.text == NULL || s->day_line.text[0] != '\0' ||
            s->day_line.colour != WP_COLOUR_PLAIN || s->day_line.tappable)
            return "day_line in the Day view (must be \"\", plain, not tappable)";
        for (int p = 0; p < WP_PART_COUNT; p++)
            for (size_t i = 0; i < s->parts[p].card_count; i++)
                if (!sj_card_later_zero(&s->parts[p].cards[i]))
                    return "a card's timer or undo";
    } else {
        if (!sj_zero_bytes(s->day.text, sizeof s->day.text) || s->weekday || s->date ||
            s->day_line.text || s->day_line.colour != WP_COLOUR_PLAIN || s->day_line.tappable)
            return "the Day members outside the Day view";
        for (int p = 0; p < WP_PART_COUNT; p++)
            if (s->parts[p].heading || s->parts[p].cards || s->parts[p].card_count ||
                !sj_zero_input(&s->parts[p].create))
                return "a part outside the Day view";
    }
    if (todo) {
        for (size_t g = 0; g < s->group_count; g++)
            for (size_t i = 0; i < s->groups[g].card_count; i++)
                if (!sj_card_later_zero(&s->groups[g].cards[i]))
                    return "a card's timer or undo";
    } else if (s->groups || s->group_count || !sj_zero_input(&s->create_todo)) {
        return "the To-do members outside the To-do view";
    }
    if (!settings) {
        for (int i = 0; i < 7; i++)
            if (!sj_zero_input(&s->budgets[i]))
                return "budgets outside Settings";
        if (s->folder || s->damaged_lines || s->clock_warning || s->folder_error)
            return "the Settings lines outside Settings";
    }
    if (s->task) {
        if (!sj_card_later_zero(s->task))
            return "the task card's timer or undo";
    } else if (!sj_zero_input(&s->task_title) || !sj_zero_input(&s->task_length) ||
               !sj_zero_input(&s->create_step) || s->task_has_start_control || s->task_start != 0 ||
               s->steps || s->step_count) {
        return "the task view members while it is closed";
    }
    return NULL;
}

#endif
