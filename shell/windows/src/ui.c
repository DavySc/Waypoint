#include "ui.h"

#include "drag.h"
#include "fit.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Names of controls the screen does not name.  Every other text drawn
   comes from the core (spec/STACK.md: "All text comes from the core"). */
static const char *const S_TODAY = "Today";
static const char *const S_VIEWS[3] = {"Day", "To-do", "Settings"};
static const char *const S_ADD_TASK = "Add a task";
/* The input of each To-do group (SPEC 4.1), as Davy's To-do look words
   it: "Add to-do" over a group's cards; in an empty group, by priority. */
static const char *const S_ADD_TODO = "Add to-do";
static const char *const S_ADD_EMPTY[WP_PRIO_COUNT] = {"Add it to your list", "No rush",
                                                       "Not urgent", "Add to-do"};
static const char *const S_ADD_STEP = "Add a step";
static const char *const S_BUDGETS = "Minutes per day";
static const char *const S_WEEKDAYS[7] = {"Monday", "Tuesday",  "Wednesday", "Thursday",
                                          "Friday", "Saturday", "Sunday"};
static const char *const S_FOLDER = "Folder";
static const char *const S_YOUR_DATA = "Your data";
/* 12.1; docs/PRIVACY.md says what the line says. */
static const char *const S_DATA_LINE =
    "Your plans are plain files in the folder above, on your devices only. Waypoint sends "
    "nothing about them anywhere.";
static const char *const S_EXPORT = "Export\xE2\x80\xA6";
static const char *const S_CHANGE = "Change";
static const char *const S_LENGTH = "Duration (min)";
static const char *const S_PART = "Time of day";
static const char *const S_DATE = "Date";
static const char *const S_REPEAT = "Repeat";
/* Davy's reference, in the order of wp_repeat. */
static const char *const S_REPEATS[5] = {"Never", "Every day", "Every weekday", "Every week",
                                         "Every month"};
static const char *const S_NO_DATE = "No date";
static const char *const S_MONTHS[12] = {"January",   "February", "March",    "April",
                                         "May",       "June",     "July",     "August",
                                         "September", "October",  "November", "December"};
static const char *const S_PRIORITY = "Priority";
static const char *const S_PRIOS[4] = {"No priority", "Low", "Medium", "High"};
static const char *const S_START = "Start time";
static const char *const S_TODO = "To-do";
static const char *const S_WITHOUT_DAY = "things without a day";
static const char *const S_WITHOUT_DAY_1 = "thing without a day";
static const char *const S_NOTHING = "Nothing planned";
static const char *const S_DAYS_VIEWS[WPW_DAYS_COUNT] = {"Day", "3 days", "Agenda"};
static const char *const S_PARTS[WP_PART_COUNT] = {"Anytime", "Morning", "Afternoon", "Evening"};
static const char *const S_STEPS = "Steps";
static const char *const S_DELETE = "Delete task";
static const char *const S_DONE = "Done";
static const char *const S_MOVE = "Move";
static const char *const S_ON_TODAY = "Today";
/* The Month view (10.9) and the add sheet (3.12). */
static const char *const S_MONTH_VIEW = "Month";
static const char *const S_NEW_TASK = "New task";
static const char *const S_SAVE_TASK = "Add task";
static const char *const S_CANCEL = "Cancel";
static const char *const S_TITLE_HINT = "What do you want to do?";
static const int QUICK_LENGTHS[4] = {15, 30, 45, 60};
/* spec 10.6, in its order. */
static const char *const ICONS[12] = {"task", "code",  "cards", "ask",  "run",    "home",
                                      "mail", "phone", "shop",  "book", "health", "people"};

/* ---- Building blocks ---------------------------------------------------- */

typedef struct ctx {
    wpw_layout *l;
    const wp_screen *s;
    const wpw_ui_state *st;
    const wpw_measure *m;
    wpw_rect clip; /* hits are cut to it */
    bool in_pane;
    float sidebar_bottom; /* the sidebar's foot, in content coordinates (4.5) */
    float card_body_h;    /* the last card()'s height without its note panel */
} ctx;

static bool grow(void **p, size_t *cap, size_t count, size_t size)
{
    if (count < *cap) {
        return true;
    }
    size_t n = *cap ? *cap * 2 : 64;
    void *q = realloc(*p, n * size);
    if (q == NULL) {
        return false;
    }
    *p = q;
    *cap = n;
    return true;
}

static wpw_op *op(ctx *c, wpw_op_kind kind, wpw_rect r, wpw_colour colour)
{
    wpw_layout *l = c->l;
    if (!grow((void **)&l->ops, &l->op_cap, l->op_count, sizeof *l->ops)) {
        l->failed = true;
        return NULL;
    }
    wpw_op *o = &l->ops[l->op_count++];
    memset(o, 0, sizeof *o);
    o->kind = kind;
    o->r = r;
    o->colour = colour;
    return o;
}

static size_t fill(ctx *c, wpw_rect r, wpw_colour colour, float radius)
{
    wpw_op *o = op(c, WPW_OP_FILL, r, colour);
    if (o != NULL) {
        o->radius = radius;
    }
    return c->l->op_count - 1;
}

static void stroke(ctx *c, wpw_rect r, wpw_colour colour, float radius, float width, bool dashed)
{
    wpw_op *o = op(c, WPW_OP_STROKE, r, colour);
    if (o != NULL) {
        o->radius = radius;
        o->width = width;
        o->dashed = dashed;
    }
}

static void text(ctx *c, wpw_rect r, const char *s, wpw_font font, wpw_colour colour,
                 unsigned flags)
{
    if (s == NULL || s[0] == '\0') {
        return;
    }
    wpw_op *o = op(c, WPW_OP_TEXT, r, colour);
    if (o != NULL) {
        o->text = s;
        o->font = font;
        o->flags = flags;
    }
}

static void icon(ctx *c, wpw_rect r, const char *name, wpw_colour colour)
{
    wpw_op *o = op(c, WPW_OP_ICON, r, colour);
    if (o != NULL) {
        o->text = name;
        o->width = 2.0f;
    }
}

static void line(ctx *c, float x, float y, float w, float h, wpw_colour colour)
{
    wpw_op *o = op(c, WPW_OP_LINE, (wpw_rect){x, y, w, h}, colour);
    if (o != NULL) {
        o->width = 1.0f;
    }
}

static void clip(ctx *c, wpw_rect r)
{
    op(c, WPW_OP_CLIP, r, WPW_C_BG);
    c->clip = r;
}

static void unclip(ctx *c, float w, float h)
{
    op(c, WPW_OP_UNCLIP, (wpw_rect){0, 0, 0, 0}, WPW_C_BG);
    c->clip = (wpw_rect){0, 0, w, h};
}

static bool cut(wpw_rect *r, wpw_rect by)
{
    float x0 = r->x > by.x ? r->x : by.x;
    float y0 = r->y > by.y ? r->y : by.y;
    float x1 = r->x + r->w < by.x + by.w ? r->x + r->w : by.x + by.w;
    float y1 = r->y + r->h < by.y + by.h ? r->y + r->h : by.y + by.h;
    if (x1 <= x0 || y1 <= y0) {
        return false;
    }
    *r = (wpw_rect){x0, y0, x1 - x0, y1 - y0};
    return true;
}

/* A hit area, cut to the clip; NULL when none of it shows. */
static wpw_hit *hit(ctx *c, wpw_hit_kind kind, wpw_rect r)
{
    if (!cut(&r, c->clip)) {
        return NULL;
    }
    wpw_layout *l = c->l;
    if (!grow((void **)&l->hits, &l->hit_cap, l->hit_count, sizeof *l->hits)) {
        l->failed = true;
        return NULL;
    }
    wpw_hit *h = &l->hits[l->hit_count++];
    memset(h, 0, sizeof *h);
    h->kind = kind;
    h->r = r;
    h->pane = c->in_pane;
    return h;
}

static wpw_hit *act(ctx *c, wpw_rect r, wpw_action_kind kind)
{
    wpw_hit *h = hit(c, WPW_HIT_ACTION, r);
    if (h != NULL) {
        h->action.kind = kind;
    }
    return h;
}

static void act_id(ctx *c, wpw_rect r, wpw_action_kind kind, wp_id id)
{
    wpw_hit *h = act(c, r, kind);
    if (h != NULL) {
        h->action.id = id;
    }
}

static const char *keep(ctx *c, char *s)
{
    wpw_layout *l = c->l;
    if (s == NULL || !grow((void **)&l->texts, &l->text_cap, l->text_count, sizeof *l->texts)) {
        free(s);
        l->failed = true;
        return "";
    }
    l->texts[l->text_count++] = s;
    return s;
}

static const char *copy_text(ctx *c, const char *s, size_t n)
{
    char *t = malloc(n + 1);
    if (t != NULL) {
        memcpy(t, s, n);
        t[n] = '\0';
    }
    return keep(c, t);
}

static float height(ctx *c, wpw_font f, const char *s, float w)
{
    if (s == NULL || s[0] == '\0') {
        return WPW_FONTS[f].line;
    }
    float h = c->m->height(c->m->ctx, f, s, w);
    return h < WPW_FONTS[f].line ? WPW_FONTS[f].line : h;
}

static float width(ctx *c, wpw_font f, const char *s)
{
    return s == NULL ? 0.0f : c->m->width(c->m->ctx, f, s);
}

static bool same_id(wp_id a, wp_id b)
{
    return strcmp(a.text, b.text) == 0;
}

/* ---- Controls ----------------------------------------------------------- */

/* A round button with an icon. */
static void round_button(ctx *c, float x, float y, const char *name, wpw_action_kind kind)
{
    wpw_rect r = {x, y, WPW_BUTTON, WPW_BUTTON};
    fill(c, r, WPW_C_CARD, WPW_BUTTON / 2.0f);
    stroke(c, r, WPW_C_EDGE, WPW_BUTTON / 2.0f, 1.0f, false);
    icon(c, (wpw_rect){x + 11, y + 11, 18, 18}, name, WPW_C_TEXT);
    act(c, r, kind);
}

/* A pill with a label; returns its width.  `on`: filled with the accent. */
static float pill(ctx *c, float x, float y, float h, const char *label, bool on, bool primary)
{
    float w = width(c, WPW_F_BODY_BOLD, label) + 32.0f;
    wpw_rect r = {x, y, w, h};
    if (primary) {
        fill(c, r, WPW_C_ACCENT, h / 2);
        text(c, r, label, WPW_F_BODY_BOLD, WPW_C_ONACC, WPW_TEXT_CENTER);
    } else {
        fill(c, r, on ? WPW_C_RAISED : WPW_C_CARD, h / 2);
        stroke(c, r, on ? WPW_C_ACCENT : WPW_C_EDGE, h / 2, on ? 1.5f : 1.0f, false);
        text(c, r, label, WPW_F_BODY_BOLD, on ? WPW_C_ACCENT : WPW_C_TEXT, WPW_TEXT_CENTER);
    }
    return w;
}

/* The field `f` is the one being typed in (wpw_ui_state.typing). */
static bool typing_in(const ctx *c, wp_field f)
{
    const wpw_ui_state *st = c->st;
    return st->typing && st->typing_field.kind == f.kind && st->typing_field.index == f.index &&
           strcmp(st->typing_field.item.text, f.item.text) == 0;
}

/* The design's focus ring (Desktop.dc.html input:focus-visible: 2px of
   the accent, 2px outside the field). */
static void focus_ring(ctx *c, wpw_rect r, float radius)
{
    stroke(c, (wpw_rect){r.x - 3, r.y - 3, r.w + 6, r.h + 6}, WPW_C_ACCENT, radius + 3, 2.0f,
           false);
}

/* A field of the core; while it is typed in, the edit control shows its
   text, so only the box and the focus ring are drawn. */
static void field(ctx *c, wpw_rect r, wp_field f, wp_input in, const char *placeholder,
                  wpw_font font, bool dashed, bool number)
{
    bool typing = typing_in(c, f);
    float radius = dashed ? r.h / 2 : 10.0f;
    if (!dashed) {
        fill(c, r, WPW_C_CARD, radius);
    }
    stroke(c, r, dashed ? WPW_C_LINE : WPW_C_EDGE, radius, dashed ? 1.5f : 1.0f, dashed);
    wpw_rect t = {r.x + 14, r.y, r.w - 28, r.h};
    if (dashed) {
        t.x += 4;
        t.w -= 30;
        icon(c, (wpw_rect){r.x + r.w - 30, r.y + (r.h - 18) / 2, 18, 18}, "plus", WPW_C_MUTED);
    }
    if (typing) {
        focus_ring(c, r, radius);
    } else if (in.content != NULL && in.content[0] != '\0') {
        text(c, t, in.content, font, in.enabled ? WPW_C_TEXT : WPW_C_MUTED, 0);
    } else if (placeholder != NULL) {
        text(c, t, placeholder, font, WPW_C_MUTED, 0);
    }
    wpw_hit *h = hit(c, WPW_HIT_FIELD, r);
    if (h != NULL) {
        h->field = f;
        h->content = in.content != NULL ? in.content : "";
        h->enabled = in.enabled && c->s->can_edit;
        h->number = number;
        h->font = font;
        h->bg = dashed ? WPW_C_BG : WPW_C_CARD;
    }
}

/* A field drawn as a row with a plus (the design shows no box): the
   input of a part of the day.  While it is typed in, the row gets the
   focus ring and the edit control (main.c, 12 DIPs inside the hit area)
   lies where its text is; the placeholder goes. */
static void quiet_field(ctx *c, wpw_rect r, wp_field f, wp_input in, const char *placeholder)
{
    icon(c, (wpw_rect){r.x + 17, r.y + (r.h - 16) / 2, 16, 16}, "plus", WPW_C_MUTED);
    wpw_rect t = {r.x + 50, r.y, r.w - 60, r.h};
    if (typing_in(c, f)) {
        focus_ring(c, (wpw_rect){r.x + 6, r.y + 4, r.w - 12, r.h - 8}, 8.0f);
    } else if (in.content != NULL && in.content[0] != '\0') {
        text(c, t, in.content, WPW_F_SMALL, in.enabled ? WPW_C_TEXT : WPW_C_MUTED, 0);
    } else {
        text(c, t, placeholder, WPW_F_SMALL, WPW_C_MUTED, 0);
    }
    wpw_hit *h = hit(c, WPW_HIT_FIELD, (wpw_rect){t.x - 12, t.y, t.w + 12, t.h});
    if (h != NULL) {
        h->field = f;
        h->content = in.content != NULL ? in.content : "";
        h->enabled = in.enabled && c->s->can_edit;
        h->font = WPW_F_SMALL;
        h->bg = WPW_C_CARD;
    }
}

/* A field with no box of its own (the task view's cards draw it): its
   text or placeholder, the focus ring while it is typed in, and its hit. */
static void bare_field(ctx *c, wpw_rect r, wp_field f, wp_input in, const char *placeholder,
                       wpw_font font, bool number, wpw_colour bg)
{
    wpw_rect t = {r.x + 12, r.y, r.w - 24, r.h};
    if (typing_in(c, f)) {
        focus_ring(c, r, r.h / 2 < 14 ? r.h / 2 : 14);
    } else if (in.content != NULL && in.content[0] != '\0') {
        text(c, t, in.content, font, in.enabled ? WPW_C_TEXT : WPW_C_MUTED, 0);
    } else if (placeholder != NULL) {
        text(c, t, placeholder, font, WPW_C_MUTED, 0);
    }
    wpw_hit *h = hit(c, WPW_HIT_FIELD, r);
    if (h != NULL) {
        h->field = f;
        h->content = in.content != NULL ? in.content : "";
        h->enabled = in.enabled && c->s->can_edit;
        h->number = number;
        h->font = font;
        h->bg = bg;
    }
}

/* The tick control (3.4): a ring, filled when ticked. */
static void tick(ctx *c, float x, float y, bool ticked, wp_id task, bool step)
{
    wpw_rect ring = {x + 9, y + 9, WPW_TICK, WPW_TICK};
    if (ticked) {
        fill(c, ring, WPW_C_MUTED, WPW_TICK / 2.0f);
    } else {
        stroke(c, ring, WPW_C_TEXT, WPW_TICK / 2.0f, 2.0f, false);
    }
    wpw_action_kind kind = step ? (ticked ? WPW_ACT_UNTICK_STEP : WPW_ACT_TICK_STEP)
                                : (ticked ? WPW_ACT_UNTICK : WPW_ACT_TICK);
    if (c->s->can_edit) {
        wpw_hit *h = act(c, (wpw_rect){x, y, 36, 36}, kind);
        if (h != NULL) {
            h->action.id = task;
        }
    }
}

/* The tick of a step on a card of a repeating task: the step of that
   card's occurrence (wp_tick_step_of). */
static void step_tick_of(ctx *c, float x, float y, bool ticked, wp_id task, wp_id step)
{
    tick(c, x, y, ticked, step, true);
    if (c->l->hit_count > 0 && c->s->can_edit) {
        wpw_hit *h = &c->l->hits[c->l->hit_count - 1];
        if (h->kind == WPW_HIT_ACTION &&
            (h->action.kind == WPW_ACT_TICK_STEP || h->action.kind == WPW_ACT_UNTICK_STEP)) {
            h->action.kind = ticked ? WPW_ACT_UNTICK_STEP_OF : WPW_ACT_TICK_STEP_OF;
            h->action.id = task;
            h->action.id2 = step;
        }
    }
}

/* Family of an icon, for its tint (Desktop.dc.html: code 1, run 2,
   cards 3, the rest 4). */
int wpw_icon_family(const char *name)
{
    if (name == NULL) {
        return 4;
    }
    if (strcmp(name, "code") == 0 || strcmp(name, "mail") == 0 || strcmp(name, "book") == 0) {
        return 1;
    }
    if (strcmp(name, "run") == 0 || strcmp(name, "health") == 0) {
        return 2;
    }
    if (strcmp(name, "cards") == 0 || strcmp(name, "people") == 0) {
        return 3;
    }
    return 4;
}

static void icon_dot(ctx *c, float x, float y, const char *name, bool ticked)
{
    int f = wpw_icon_family(name);
    wpw_colour bg = (wpw_colour)(WPW_C_T1B + 2 * (f - 1));
    wpw_colour fg = (wpw_colour)(WPW_C_T1F + 2 * (f - 1));
    fill(c, (wpw_rect){x, y, WPW_ICON_DOT, WPW_ICON_DOT}, bg, WPW_ICON_DOT / 2.0f);
    icon(c, (wpw_rect){x + 7, y + 7, 16, 16}, ticked ? "check" : name, fg);
}

/* The design (Desktop.dc.html) draws every text under a card's title in
   --muted, "· guess", a kept "usually N" and the grey lines of an opened
   note too; amber is --warn. */
static wpw_colour text_colour(wp_colour colour)
{
    return colour == WP_COLOUR_AMBER ? WPW_C_WARN : WPW_C_MUTED;
}

/* The opened note (8.5) is the one of task `id`. */
static bool note_of(const wp_screen *s, wp_id id)
{
    return s->note_use != NULL && same_id(s->note_task, id);
}

/* The texts of a card in one line, joined by the separator (10.7).  A
   tappable note opens it (8.5). */
static void texts_line(ctx *c, float x, float y, float w, const wp_card *k, bool in_task_view,
                       size_t n)
{
    float at = x;
    bool first = true;
    if (k->priority != NULL) {
        float pw = width(c, WPW_F_SMALL, k->priority);
        text(c, (wpw_rect){at, y, w, 18}, k->priority, WPW_F_SMALL, WPW_C_TEXT, 0);
        at += pw;
        first = false;
    }
    for (size_t i = 0; i < n && i < k->text_count && i < 4 && at < x + w; i++) {
        const wp_text *t = &k->texts[i];
        if (t->text == NULL) {
            continue;
        }
        if (!first) {
            float sw = width(c, WPW_F_SMALL, WP_TEXT_SEPARATOR);
            text(c, (wpw_rect){at, y, x + w - at, 18}, WP_TEXT_SEPARATOR, WPW_F_SMALL, WPW_C_MUTED,
                 0);
            at += sw;
        }
        first = false;
        float tw = width(c, WPW_F_SMALL, t->text);
        float room = x + w - at;
        wpw_rect r = {at, y, tw < room ? tw : room, 18};
        text(c, r, t->text, WPW_F_SMALL, text_colour(t->colour),
             t->tappable ? WPW_TEXT_UNDERLINE : 0);
        if (t->tappable) {
            /* The design's note text opens the note and, tapped again, closes it. */
            bool open = note_of(c->s, k->task);
            wpw_hit *h = act(c, r, open ? WPW_ACT_CLOSE_NOTE : WPW_ACT_OPEN_NOTE);
            if (h != NULL) {
                h->action.id = k->task;
                h->action.flag = in_task_view;
            }
        }
        at += tw;
    }
}

/* A line "... · Undo" whose last word is the control (7.5). */
static float undo_line(ctx *c, float x, float y, float w, const wp_undo_offer *u, wpw_colour colour)
{
    if (u->text == NULL) {
        return 0;
    }
    const char *sep = NULL;
    for (const char *p = strstr(u->text, WP_TEXT_SEPARATOR); p != NULL;
         p = strstr(p + 1, WP_TEXT_SEPARATOR)) {
        sep = p;
    }
    const char *head = u->text;
    const char *control = NULL;
    if (sep != NULL) {
        head = copy_text(c, u->text, (size_t)(sep - u->text) + strlen(WP_TEXT_SEPARATOR));
        control = sep + strlen(WP_TEXT_SEPARATOR);
    }
    float hw = width(c, WPW_F_TINY, head);
    if (hw > w - 40) {
        hw = w - 40;
    }
    text(c, (wpw_rect){x, y, hw, 24}, head, WPW_F_TINY, colour, 0);
    if (control != NULL) {
        float cw = width(c, WPW_F_TINY, control) + 4;
        text(c, (wpw_rect){x + hw, y, cw, 24}, control, WPW_F_TINY, WPW_C_TEXT, WPW_TEXT_UNDERLINE);
    }
    if (c->s->can_edit) {
        wpw_hit *h = act(c, (wpw_rect){x, y, w, 24}, WPW_ACT_UNDO);
        if (h != NULL) {
            h->action.id = u->task;
            h->action.undo_field = u->field;
            h->action.stamp = u->stamp;
        }
    }
    return 24;
}

/* The step text of 10.7 ("k/n", always the last text): the design
   (Desktop.dc.html) draws it on a row of its own, after a bar that fills
   k of n.  False when the card has none. */
static bool step_text(const wp_card *k, unsigned *done, unsigned *all)
{
    if (k->text_count == 0 || k->text_count > 4) {
        return false;
    }
    const char *t = k->texts[k->text_count - 1].text;
    int used = 0;
    if (t == NULL || sscanf(t, "%u/%u%n", done, all, &used) != 2 || t[used] != '\0') {
        return false;
    }
    return *all > 0 && *done <= *all;
}

/* The design's step row: a bar and "k/n". */
static void step_bar(ctx *c, float x, float y, const wp_card *k, unsigned done, unsigned all)
{
    float bw = 56;
    fill(c, (wpw_rect){x, y + 6, bw, 5}, WPW_C_WELL, 2.5f);
    if (done > 0) {
        fill(c, (wpw_rect){x, y + 6, bw * (float)done / (float)all, 5}, WPW_C_ACCENT, 2.5f);
    }
    const char *t = k->texts[k->text_count - 1].text;
    text(c, (wpw_rect){x + bw + 8, y, width(c, WPW_F_TINY, t) + 2, 16}, t, WPW_F_TINY, WPW_C_MUTED,
         0);
}

/* 8.5, 8.6: the opened note, drawn under its card (or in the task view)
   as the design's panel: "Last three times: ...", the line of the day,
   then "Use N" (filled) and "Keep N'" (outlined).  Returns its height. */
static float note_panel(ctx *c, float x, float y, float w)
{
    const wp_screen *s = c->s;
    float top = y;
    for (size_t i = 0; i < s->note_line_count && i < 2; i++) {
        const wp_text *t = &s->note_lines[i];
        if (t->text == NULL) {
            continue;
        }
        wpw_font f = i == 0 ? WPW_F_SMALL : WPW_F_TINY_BOLD;
        float lh = height(c, f, t->text, w);
        text(c, (wpw_rect){x, y, w, lh}, t->text, f, text_colour(t->colour), WPW_TEXT_WRAP);
        y += lh + 6;
    }
    y += 2;
    float uw = pill(c, x, y, 36, s->note_use, false, true);
    if (s->can_edit) {
        wpw_hit *h = act(c, (wpw_rect){x, y, uw, 36}, WPW_ACT_USE_USUAL);
        if (h != NULL) {
            h->action.id = s->note_task;
            h->action.n = s->note_minutes;
        }
    }
    if (s->note_keep != NULL) {
        float kw = pill(c, x + uw + 8, y, 36, s->note_keep, false, false);
        if (s->can_edit) {
            act_id(c, (wpw_rect){x + uw + 8, y, kw, 36}, WPW_ACT_KEEP_LENGTH, s->note_task);
        }
    }
    return y + 36 + 10 - top;
}

/* A card (10.7) at (x, y), `w` wide; returns its height.  The whole card
   opens the task view; the tick (`ticks`) and the tappable note are controls of
   their own, so their hits come after (on top). */
static float card(ctx *c, float x, float y, float w, const wp_card *k, bool open, bool ticks)
{
    float tw = w - 10 - WPW_ICON_DOT - 10 - (ticks ? 40 : 12);
    tw = tw > 0 ? tw : 0;
    float th = height(c, WPW_F_BODY_BOLD, k->title, tw);
    unsigned done = 0, all = 0;
    bool steps = step_text(k, &done, &all);
    /* With a fold control (10.7) the bar and "k/n" go on the strip at the
       card's foot, beside the control (Davy's reference, 2026-12-10). */
    bool folds = steps && k->fold != WP_FOLD_NONE;
    size_t n = k->text_count - (steps ? 1 : 0);
    bool sub = k->priority != NULL || n > 0 || k->repeat;
    float body = th + (sub ? 18 : 0) + (steps && !folds ? 22 : 0);
    float h = 8 + body + 8;
    if (h < 50) {
        h = 50;
    }
    float rows = 0;
    if (k->fold == WP_FOLD_UNFOLDED) {
        rows = (float)k->step_count * WPW_CARD_STEP_H;
    }
    float whole = h + rows + (folds ? WPW_FOLD_H : 0);
    if (open) {
        fill(c, (wpw_rect){x, y, w, whole}, WPW_C_RAISED, 0);
    }
    act_id(c, (wpw_rect){x, y, w, whole}, WPW_ACT_OPEN_TASK, k->task);
    icon_dot(c, x + 10, y + (h - WPW_ICON_DOT) / 2, k->icon, k->ticked);
    float tx = x + 10 + WPW_ICON_DOT + 10;
    float ty = y + (h - body) / 2;
    text(c, (wpw_rect){tx, ty, tw, th}, k->title, WPW_F_BODY_BOLD,
         k->ticked ? WPW_C_MUTED : WPW_C_TEXT, WPW_TEXT_WRAP | (k->ticked ? WPW_TEXT_STRIKE : 0));
    if (sub) {
        /* A repeating task: the repeat glyph leads its texts line. */
        float rw = k->repeat ? 18.0f : 0.0f;
        if (k->repeat) {
            icon(c, (wpw_rect){tx, ty + th + 3, 12, 12}, "repeat", WPW_C_MUTED);
        }
        texts_line(c, tx + rw, ty + th, tw - rw, k, false, n);
    }
    if (steps && !folds) {
        step_bar(c, tx, ty + th + (sub ? 18 : 0) + 4, k, done, all);
    }
    if (ticks) {
        tick(c, x + w - 40, y + (h - 36) / 2, k->ticked, k->task, false);
    }
    /* The steps of an unfolded card: icon, title, tick (3.8). */
    float sy = y + h;
    for (size_t i = 0; i < k->step_count && k->fold == WP_FOLD_UNFOLDED; i++) {
        const wp_card_step *st = &k->steps[i];
        int f = wpw_icon_family(st->icon);
        icon(c,
             (wpw_rect){x + 10 + (WPW_ICON_DOT - 16) / 2.0f, sy + (WPW_CARD_STEP_H - 16) / 2, 16,
                        16},
             st->icon != NULL ? st->icon : "task", (wpw_colour)(WPW_C_T1F + 2 * (f - 1)));
        text(c, (wpw_rect){tx, sy, x + w - 44 - tx, WPW_CARD_STEP_H}, st->title, WPW_F_BODY_BOLD,
             st->ticked ? WPW_C_MUTED : WPW_C_TEXT, st->ticked ? WPW_TEXT_STRIKE : 0);
        if (k->repeat) {
            /* Occurrences share step ids: the step of this card's task. */
            step_tick_of(c, x + w - 40, sy + (WPW_CARD_STEP_H - 36) / 2, st->ticked, k->task,
                         st->step);
        } else {
            tick(c, x + w - 40, sy + (WPW_CARD_STEP_H - 36) / 2, st->ticked, st->step, true);
        }
        sy += WPW_CARD_STEP_H;
    }
    if (folds) {
        wpw_rect strip = {x, sy, w, WPW_FOLD_H};
        line(c, x + 10, sy, w - 20, 0, WPW_C_EDGE);
        step_bar(c, x + 14, sy + (WPW_FOLD_H - 16) / 2, k, done, all);
        bool unfolded = k->fold == WP_FOLD_UNFOLDED;
        icon(c, (wpw_rect){x + w - 31, sy + (WPW_FOLD_H - 18) / 2, 18, 18},
             unfolded ? "up" : "down", WPW_C_TEXT);
        act_id(c, strip, unfolded ? WPW_ACT_FOLD_STEPS : WPW_ACT_UNFOLD_STEPS, k->task);
        sy += WPW_FOLD_H;
    }
    h = sy - y;
    if (k->length_undo.text != NULL) {
        h += undo_line(c, tx, y + h - 6, tw, &k->length_undo, WPW_C_MUTED);
    }
    /* A note opened in the task view is drawn there (a note opened on a
       card closes the task view, 8.5). */
    bool in_view = c->s->task != NULL && same_id(c->s->task->task, k->task);
    c->card_body_h = h;
    if (note_of(c->s, k->task) && !in_view) {
        h += note_panel(c, tx, y + h, w - (tx - x) - 12);
    }
    return h;
}

static bool is_open(ctx *c, const wp_card *k)
{
    return c->s->task != NULL && same_id(c->s->task->task, k->task);
}

/* ---- Drag and drop (drag.h) ------------------------------------------------ */

/* Kept also when scrolled out of view (r empty: no press finds it), so a
   drop knows every card of its target and the dragged card is not lost
   when it scrolls away. */
static wpw_drag_source *add_source(ctx *c, wpw_rect r, wpw_rect whole)
{
    wpw_layout *l = c->l;
    if (!c->s->can_edit) {
        return NULL;
    }
    if (!cut(&r, c->clip)) {
        r = (wpw_rect){whole.x, whole.y, 0, 0};
    }
    if (!grow((void **)&l->sources, &l->source_cap, l->source_count, sizeof *l->sources)) {
        l->failed = true;
        return NULL;
    }
    wpw_drag_source *d = &l->sources[l->source_count++];
    memset(d, 0, sizeof *d);
    d->r = r;
    d->whole = whole;
    return d;
}

/* A card that can be dragged (3.6), `r` as laid out; where it is now:
   the To-do list, or part `part` of `day`. */
static void drag_card(ctx *c, wpw_rect r, const wp_card *k, bool on_todo, wp_day day, int part)
{
    wpw_drag_source *d = add_source(c, r, r);
    if (d != NULL) {
        d->id = k->task;
        d->title = k->title;
        d->icon = k->icon;
        d->prio = k->priority;
        d->ticked = k->ticked;
        d->on_todo = on_todo;
        d->day = day;
        d->part = part;
    }
}

static wpw_drop *add_drop(ctx *c, wpw_drop_kind kind, wpw_rect r)
{
    wpw_layout *l = c->l;
    if (!c->s->can_edit || !cut(&r, c->clip)) {
        return NULL;
    }
    if (!grow((void **)&l->drops, &l->drop_cap, l->drop_count, sizeof *l->drops)) {
        l->failed = true;
        return NULL;
    }
    wpw_drop *d = &l->drops[l->drop_count++];
    memset(d, 0, sizeof *d);
    d->kind = kind;
    d->r = r;
    return d;
}

/* A part of a day that takes a dragged card: the whole box of the part. */
static void drop_part(ctx *c, wpw_rect r, wp_day day, int part)
{
    wpw_drop *d = add_drop(c, WPW_DROP_PART, r);
    if (d != NULL) {
        d->day = day;
        d->part = part;
    }
}

/* The To-do list as a drop target (the sidebar beside the day, once the
   screen carries it): add_drop(c, WPW_DROP_TODO, r) over the whole list,
   in wpw_layout_build's sidebar block. */

/* ---- Views -------------------------------------------------------------- */

/* One day of the Day screen, as the views draw it: the screen's days
   (1, 3 for 3 days, 14 for Agenda), first the Day view's day. */
typedef struct day_col {
    int index; /* on the screen: its fields are index * 4 + part */
    const wp_shown_day *d;
} day_col;

int wpw_days_view_count(int view)
{
    return view == WPW_DAYS_AGENDA ? WPW_AGENDA_DAYS : view == WPW_DAYS_THREE ? WPW_THREE_DAYS : 1;
}

static size_t screen_days(const wp_screen *s, day_col *out)
{
    size_t n = s->day_count < WP_DAYS_MAX ? s->day_count : WP_DAYS_MAX;
    for (size_t i = 0; i < n; i++) {
        out[i] = (day_col){(int)i, &s->days[i]};
    }
    return n;
}

typedef enum head_style {
    HEAD_ROW,    /* Day: the chip, the day line beside it */
    HEAD_CENTRE, /* 3 days, Agenda: the chip, the day line under it */
} head_style;

/* The day's head (Desktop.dc.html): a chip with the weekday and the day
   of the month, boxed for the first day shown, and the day line (5.2),
   which opens the panel when tappable. */
static float day_head(ctx *c, float x, float y, float w, const day_col *d, head_style style)
{
    char dow[4] = "";
    if (d->d->weekday != NULL) {
        snprintf(dow, sizeof dow, "%.3s", d->d->weekday);
    }
    char num[4] = "";
    if (d->d->date != NULL) {
        int n = atoi(d->d->date);
        snprintf(num, sizeof num, "%02d", n < 0 ? 0 : n > 99 ? 99 : n);
    }
    float cx = style == HEAD_ROW ? x : x + (w - 56) / 2;
    wpw_rect chip = {cx, y, 56, 56};
    if (style == HEAD_ROW || d->index == 0) {
        fill(c, chip, WPW_C_CARD, 12);
        stroke(c, chip, WPW_C_EDGE, 12, 1.0f, false);
    }
    text(c, (wpw_rect){cx, y + 6, 56, 16}, copy_text(c, dow, strlen(dow)), WPW_F_CAPS, WPW_C_TEXT,
         WPW_TEXT_CENTER | WPW_TEXT_UPPER);
    text(c, (wpw_rect){cx, y + 22, 56, 28}, copy_text(c, num, strlen(num)), WPW_F_HEADING,
         WPW_C_TEXT, WPW_TEXT_CENTER);
    const wp_text *dl = &d->d->day_line;
    float h = 56;
    if (dl->text != NULL) {
        wpw_colour col = dl->colour == WP_COLOUR_AMBER ? WPW_C_WARN : WPW_C_MUTED;
        unsigned under = dl->tappable ? WPW_TEXT_UNDERLINE : 0;
        wpw_rect r;
        if (style == HEAD_ROW) {
            float dw = width(c, WPW_F_TINY_BOLD, dl->text) + 2;
            float room = w - 68;
            r = (wpw_rect){x + 68, y + 18, dw < room ? dw : room, 20};
            text(c, r, dl->text, WPW_F_TINY_BOLD, col, under);
        } else {
            float lh = height(c, WPW_F_TINY_BOLD, dl->text, w);
            r = (wpw_rect){x, y + 60, w, lh};
            text(c, r, dl->text, WPW_F_TINY_BOLD, col, WPW_TEXT_CENTER | WPW_TEXT_WRAP | under);
            h = 60 + lh;
        }
        if (dl->tappable) {
            wpw_hit *ph =
                act(c, (wpw_rect){r.x - 4, r.y - 8, r.w + 8, r.h + 16}, WPW_ACT_OPEN_PANEL);
            if (ph != NULL) {
                ph->action.day = d->d->day;
            }
        }
    }
    return h + 12;
}

/* A band over the line at `y` between two cards (or under the last),
   kept in the layout (wpw_layout_band); false when none of it shows. */
static bool push_band(ctx *c, float x, float y, float w)
{
    wpw_layout *l = c->l;
    wpw_rect band = {x, y - 8, w, 16};
    if (!cut(&band, c->clip)) {
        band = (wpw_rect){0, 0, 0, 0}; /* kept, so the bands of a part stay in step */
    }
    if (!grow((void **)&l->bands, &l->band_cap, l->band_count, sizeof *l->bands)) {
        l->failed = true;
        return false;
    }
    l->bands[l->band_count++] = band;
    return true;
}

/* On hover over band `b`, a "+" shows on its line, and a click on it adds
   a task there (Davy's reference, 2026-12-10: no "Add a task" row; the
   part's create field, 3.2, comes at that spot).  `before`: the card it
   goes before, or NULL at the end. */
static void show_band(ctx *c, size_t b, int index, const wp_card *before)
{
    const wpw_ui_state *st = c->st;
    const wpw_rect band = c->l->bands[b];
    if (!st->hover || st->hover_x < band.x || st->hover_x >= band.x + band.w ||
        st->hover_y < band.y || st->hover_y >= band.y + band.h) {
        return;
    }
    float cx = band.x + band.w / 2, cy = band.y + band.h / 2;
    wpw_rect dot = {cx - 10, cy - 10, 20, 20};
    fill(c, dot, WPW_C_WELL, 10);
    stroke(c, dot, WPW_C_EDGE, 10, 1.0f, false);
    icon(c, (wpw_rect){dot.x + 4, dot.y + 4, 12, 12}, "plus", WPW_C_TEXT);
    wpw_hit *h = hit(c, WPW_HIT_INSERT, (wpw_rect){cx - 24, band.y, 48, band.h});
    if (h != NULL) {
        h->action.n = index;
        h->action.flag = before != NULL;
        if (before != NULL) {
            h->action.id2 = before->task;
        }
    }
}

/* The part's create field (3.2) at the spot a "+" was clicked. */
static float insert_row(ctx *c, float x, float y, float w, int index, const wp_part *part)
{
    line(c, x, y, w, 0, WPW_C_EDGE);
    wp_field f = {WP_FIELD_CREATE_TASK, {{0}}, index};
    quiet_field(c, (wpw_rect){x, y + 1, w, 38}, f, part->create, S_ADD_TASK);
    return 40;
}

/* A part of a day (Desktop.dc.html): a band with its mark, name and
   count, its cards, and "Nothing planned" when it has none.  With `add`,
   a "+" on hover between the cards adds a task there (show_band); the
   design's Agenda has none. */
static float part_box(ctx *c, float x, float y, float w, const day_col *d, int p, bool add)
{
    static const wpw_colour bands[WP_PART_COUNT] = {WPW_C_PA, WPW_C_PM, WPW_C_PF, WPW_C_PE};
    static const char *const marks[WP_PART_COUNT] = {"clock", "sunrise", "sun", "moon"};
    const wp_part *part = &d->d->parts[p];
    const wpw_ui_state *st = c->st;
    int index = d->index * WP_PART_COUNT + p;
    /* The row of a clicked "+": before its card, or at the end when that
       card is no longer in this part. */
    bool inserting = add && st->inserting && st->insert_index == index;
    size_t insert_at = part->card_count;
    if (inserting && st->insert_has_before) {
        for (size_t i = 0; i < part->card_count; i++) {
            if (same_id(part->cards[i].task, st->insert_before)) {
                insert_at = i;
            }
        }
    }
    float top = y;
    size_t bg = fill(c, (wpw_rect){x, y, w, 0}, WPW_C_CARD, WPW_RADIUS);
    fill(c, (wpw_rect){x, y, w, WPW_PART_HEAD_H}, bands[p], WPW_RADIUS);
    fill(c, (wpw_rect){x, y + WPW_PART_HEAD_H / 2.0f, w, WPW_PART_HEAD_H / 2.0f}, bands[p], 0);
    icon(c, (wpw_rect){x + 12, y + 7, 16, 16}, marks[p], WPW_C_TEXT);
    char head[64];
    snprintf(head, sizeof head, "%s (%zu)", part->heading != NULL ? part->heading : "",
             part->card_count);
    text(c, (wpw_rect){x + 36, y + 5, w - 72, 20}, copy_text(c, head, strlen(head)), WPW_F_CAPS,
         WPW_C_TEXT, WPW_TEXT_UPPER);
    /* "Add task" of the part (3.12, 10.2): the add sheet on this day and part. */
    if (add && c->s->add == NULL) {
        wpw_rect pr = {x + w - 34, y + 1, 28, 28};
        icon(c, (wpw_rect){pr.x + 6, pr.y + 6, 16, 16}, "plus", WPW_C_TEXT);
        wpw_hit *ph = act(c, pr, WPW_ACT_OPEN_ADD);
        if (ph != NULL) {
            ph->action.flag = true;
            ph->action.day = d->d->day;
            ph->action.n = p;
        }
    }
    y += WPW_PART_HEAD_H;
    /* A band over the line above each card and one under the last; their
       "+" is drawn after the cards, so that it and its hit lie on top. */
    bool pluses = add && !inserting && c->s->can_edit;
    size_t b0 = c->l->band_count;
    for (size_t i = 0; i < part->card_count; i++) {
        if (inserting && insert_at == i) {
            y += insert_row(c, x, y, w, index, part);
        }
        line(c, x, y, w, 0, WPW_C_EDGE);
        if (pluses) {
            pluses = push_band(c, x, y, w);
        }
        float ch = card(c, x, y, w, &part->cards[i], is_open(c, &part->cards[i]), true);
        drag_card(c, (wpw_rect){x, y, w, ch}, &part->cards[i], false, d->d->day, p);
        y += ch;
    }
    if (inserting && insert_at == part->card_count) {
        y += insert_row(c, x, y, w, index, part);
    }
    if (part->card_count == 0 && !inserting) {
        line(c, x, y, w, 0, WPW_C_EDGE);
        text(c, (wpw_rect){x, y + 12, w, 20}, S_NOTHING, WPW_F_SMALL, WPW_C_MUTED, WPW_TEXT_CENTER);
        if (add && c->s->can_edit) {
            wpw_hit *h = hit(c, WPW_HIT_INSERT, (wpw_rect){x, y, w, 44});
            if (h != NULL) {
                h->action.n = index;
            }
        }
        y += 44;
    }
    if (pluses && push_band(c, x, y, w)) {
        for (size_t i = 0; i <= part->card_count; i++) {
            show_band(c, b0 + i, index, i < part->card_count ? &part->cards[i] : NULL);
        }
    }
    if (!c->l->failed) {
        c->l->ops[bg].r.h = y - top;
    }
    stroke(c, (wpw_rect){x, top, w, y - top}, WPW_C_EDGE, WPW_RADIUS, 1.0f, false);
    drop_part(c, (wpw_rect){x, top, w, y - top}, d->d->day, p);
    return y - top;
}

/* Day and 3 days: a column of the day's head and its four parts. */
static float day_column(ctx *c, float x, float y, float w, const day_col *d, head_style style)
{
    y += day_head(c, x, y, w, d, style);
    if (d->d->move_undo.text != NULL) {
        y += undo_line(c, x + 4, y, w - 8, &d->d->move_undo, WPW_C_MUTED) + 6;
    }
    for (int p = 0; p < WP_PART_COUNT; p++) {
        y += part_box(c, x, y, w, d, p, true) + WPW_GAP;
    }
    return y;
}

/* Agenda: a row per day, its head on the left and its four parts side
   by side (two by two, or one under the other, when four do not fit). */
static float agenda_row(ctx *c, float x, float y, float w, const day_col *d)
{
    float head = day_head(c, x, y, 56, d, HEAD_CENTRE);
    float px = x + 56 + 14;
    float pw = w - 56 - 14;
    float top = y;
    if (d->d->move_undo.text != NULL) {
        y += undo_line(c, px + 4, y, pw - 8, &d->d->move_undo, WPW_C_MUTED) + 6;
    }
    int across = (pw - 3 * WPW_GAP) / 4 >= WPW_AGENDA_PART_MIN_W ? 4
                 : (pw - WPW_GAP) / 2 >= WPW_AGENDA_PART_MIN_W   ? 2
                                                                 : 1;
    float cw = (pw - (float)(across - 1) * WPW_GAP) / (float)across;
    float row_h = 0;
    for (int p = 0; p < WP_PART_COUNT; p++) {
        int col = p % across;
        float h = part_box(c, px + (float)col * (cw + WPW_GAP), y, cw, d, p, false);
        row_h = h > row_h ? h : row_h;
        if (col == across - 1) {
            y += row_h + WPW_GAP;
            row_h = 0;
        }
    }
    float bottom = y - WPW_GAP;
    return (bottom > top + head ? bottom : top + head) - top + 18;
}

static float days_view(ctx *c, wpw_rect col, int shown)
{
    day_col days[WP_DAYS_MAX];
    size_t n = screen_days(c->s, days);
    float y0 = col.y;
    float bottom = y0;
    if (c->st->days_view == WPW_DAYS_AGENDA) {
        float y = y0;
        for (size_t i = 0; i < n; i++) {
            y += agenda_row(c, col.x, y, col.w, &days[i]);
        }
        return y;
    }
    if (n == 0) {
        return y0;
    }
    if (c->st->days_view == WPW_DAYS_ONE || n == 1) {
        return day_column(c, col.x, y0, col.w, &days[0], HEAD_ROW);
    }
    size_t m = (size_t)shown < n ? (size_t)shown : n;
    for (size_t i = 0; i < m; i++) {
        float y = day_column(c, col.x + (float)i * (col.w + WPW_COL_GAP), y0, col.w, &days[i],
                             HEAD_CENTRE);
        bottom = y > bottom ? y : bottom;
    }
    return bottom;
}

static wpw_colour group_colour(const char *heading)
{
    if (heading == NULL) {
        return WPW_C_PA;
    }
    if (strcmp(heading, "High") == 0) {
        return WPW_C_PM;
    }
    if (strcmp(heading, "Medium") == 0) {
        return WPW_C_PE;
    }
    if (strcmp(heading, "Low") == 0) {
        return WPW_C_PF;
    }
    return WPW_C_PA;
}

static const char *group_mark(const char *heading)
{
    if (heading == NULL) {
        return NULL;
    }
    return strcmp(heading, "High") == 0     ? "prio-high"
           : strcmp(heading, "Medium") == 0 ? "prio-medium"
           : strcmp(heading, "Low") == 0    ? "prio-low"
           : strcmp(heading, "Done") == 0   ? "check"
                                            : NULL;
}

unsigned wpw_todo_bit(const char *heading)
{
    static const char *const names[] = {"High", "Medium", "Low", "To-do", "Done"};
    for (unsigned i = 0; heading != NULL && i < sizeof names / sizeof names[0]; i++) {
        if (strcmp(heading, names[i]) == 0) {
            return 1u << i;
        }
    }
    return 0;
}

/* "Done" (4.1): the tasks ticked today, not counted as things to do. */
static bool is_done_group(const wp_group *g)
{
    return g->heading != NULL && strcmp(g->heading, "Done") == 0;
}

/* The quick controls of the To-do card under the mouse, over the right
   of the card, left of its tick: "Today" (the phone's To-do, Todo.dc.html,
   puts it on today's Anytime) and delete (3.5, Undo in the toast). */
static void todo_quick(ctx *c, float x, float y, float w, float h, const wp_card *k)
{
    if (!c->s->can_edit || !c->st->todo_hovering || !same_id(c->st->todo_hover, k->task) ||
        c->st->drag.phase == WPW_DRAG_DRAGGING) {
        return;
    }
    float bh = 30;
    float tw = width(c, WPW_F_SMALL, S_ON_TODAY) + 24;
    float right = x + w - 40; /* the tick's left edge */
    float dx = right - 30;    /* delete, 30 wide */
    float px = dx - 4 - tw;   /* "Today" */
    float by = y + (h - bh) / 2;
    /* A fade of the card's colour under them, so the title runs under. */
    fill(c, (wpw_rect){px - 10, y + 1, right - px + 10, h - 2},
         is_open(c, k) ? WPW_C_RAISED : WPW_C_CARD, 0);
    wpw_rect tr = {px, by, tw, bh};
    fill(c, tr, WPW_C_CARD, bh / 2);
    stroke(c, tr, WPW_C_TEXT, bh / 2, 1.0f, false);
    text(c, tr, S_ON_TODAY, WPW_F_SMALL, WPW_C_TEXT, WPW_TEXT_CENTER);
    act_id(c, tr, WPW_ACT_PUT_ON_TODAY, k->task);
    wpw_rect dr = {dx, by, 30, bh};
    icon(c, (wpw_rect){dx + 7, by + 7, 16, 16}, "trash", WPW_C_MUTED);
    act_id(c, dr, WPW_ACT_DELETE_TASK, k->task);
}

/* A To-do group's input (SPEC 3.2, 4.1), Davy's To-do look: over the
   group's cards a soft filled field; in an empty group a dashed one with
   its "+" and a placeholder by priority. */
static float todo_add(ctx *c, float x, float y, float w, const wp_group *grp)
{
    wp_field f = {WP_FIELD_CREATE_TODO, {{0}}, grp->prio};
    wpw_rect r = {x, y, w, 40};
    if (grp->card_count > 0) {
        fill(c, r, WPW_C_WELL, 12);
        bare_field(c, r, f, grp->create, S_ADD_TODO, WPW_F_BODY, false, WPW_C_WELL);
    } else {
        field(c, r, f, grp->create, S_ADD_EMPTY[grp->prio], WPW_F_BODY, true, false);
    }
    return r.h + 8;
}

/* The To-do list (4.1): its groups, each with its input.  Each card has
   its tick; the card under the mouse also "Today" and delete, so a task
   is handled from the list without opening it. */
static float todo_list(ctx *c, float x, float y, float w)
{
    const wp_screen *s = c->s;
    if (s->move_undo.text != NULL) {
        y += undo_line(c, x + 4, y, w - 8, &s->move_undo, WPW_C_MUTED) + 6;
    }
    for (size_t g = 0; g < s->group_count; g++) {
        const wp_group *grp = &s->groups[g];
        /* "▲ HIGH (1) ^" (Desktop.dc.html, and Davy's To-do look): the
           priority's mark, its count, and the chevron that folds it. */
        const char *mark = group_mark(grp->heading);
        char head[64];
        snprintf(head, sizeof head, "%s (%zu)", grp->heading != NULL ? grp->heading : "",
                 grp->card_count);
        const char *ht = copy_text(c, head, strlen(head));
        unsigned bit = wpw_todo_bit(grp->heading);
        bool folded = (c->st->todo_folded & bit) != 0;
        float mw = mark != NULL ? 18.0f : 0.0f;
        float hw = width(c, WPW_F_CAPS, ht) + 24 + mw + (bit != 0 ? 18.0f : 0.0f);
        wpw_rect pill_r = {x, y, hw, 24};
        fill(c, pill_r, group_colour(grp->heading), 12);
        if (mark != NULL) {
            icon(c, (wpw_rect){x + 10, y + 5, 14, 14}, mark, WPW_C_TEXT);
        }
        text(c, (wpw_rect){x + 12 + mw, y + 2, hw - 12 - mw, 20}, ht, WPW_F_CAPS, WPW_C_TEXT,
             WPW_TEXT_UPPER);
        if (bit != 0) {
            icon(c, (wpw_rect){x + hw - 24, y + 5, 14, 14}, folded ? "down" : "up", WPW_C_TEXT);
            wpw_hit *fh = hit(c, WPW_HIT_FOLD, pill_r);
            if (fh != NULL) {
                fh->delta = (int)bit;
            }
        }
        /* The "+" at the end of a priority group's heading: type in its input. */
        if (grp->prio >= 0) {
            wpw_rect pr = {x + w - 24, y + 2, 20, 20};
            fill(c, pr, WPW_C_WELL, 10);
            icon(c, (wpw_rect){pr.x + 3, pr.y + 3, 14, 14}, "plus", WPW_C_MUTED);
            wpw_hit *ah = hit(c, WPW_HIT_ADD_TODO, pr);
            if (ah != NULL) {
                ah->delta = grp->prio;
                ah->enabled = grp->create.enabled && c->s->can_edit;
            }
        }
        y += 24 + 8;
        if (!folded && grp->prio >= 0 && grp->prio < WP_PRIO_COUNT) {
            y += todo_add(c, x, y, w, grp);
        }
        for (size_t i = 0; !folded && i < grp->card_count; i++) {
            size_t bg = fill(c, (wpw_rect){x, y, w, 0}, WPW_C_CARD, WPW_RADIUS);
            /* The group's heading already names the priority, so the
               card leaves it out (Desktop.dc.html: "1 h", not "High · 1 h"). */
            wp_card k = grp->cards[i];
            if (grp->heading != NULL) {
                k.priority = NULL;
            }
            float h = card(c, x, y, w, &k, is_open(c, &grp->cards[i]), true);
            /* Beside the card itself, not over its note panel. */
            todo_quick(c, x, y, w, c->card_body_h, &grp->cards[i]);
            drag_card(c, (wpw_rect){x, y, w, h}, &grp->cards[i], true, (wp_day){{0}}, 0);
            if (!c->l->failed) {
                c->l->ops[bg].r.h = h;
            }
            stroke(c, (wpw_rect){x, y, w, h}, WPW_C_EDGE, WPW_RADIUS, 1.0f, false);
            y += h + 6;
        }
        /* A folded group's cards are still on the To-do list for a drop (drag.h): kept
           without a place, as cards scrolled out of view are. */
        for (size_t i = 0; folded && i < grp->card_count; i++) {
            drag_card(c, (wpw_rect){x, y, 0, 0}, &grp->cards[i], true, (wp_day){{0}}, 0);
        }
        y += 12;
    }
    return y;
}

/* 4.5, Desktop.dc.html "Suggested tasks": the heading, "From your own history" and the "Show
   other suggestions" button, then each suggestion of the page as a card: its icon, title, reason
   and a "+" that adds it to To-do, a check once added (a click takes it back, 3.11). */
static float suggestions_height(const wp_screen *s)
{
    return s->suggestion_count == 0 ? 0.0f : 40.0f + 8.0f + (float)s->suggestion_count * (46 + 6);
}

static float suggested(ctx *c, float x, float y, float w)
{
    const wp_screen *s = c->s;
    if (s->suggestion_count == 0) {
        return y;
    }
    text(c, (wpw_rect){x, y, w - 44, 20}, WP_SUGGESTED_HEADING, WPW_F_BODY_BOLD, WPW_C_TEXT, 0);
    text(c, (wpw_rect){x, y + 20, w - 44, 18}, WP_SUGGESTED_LINE, WPW_F_SMALL, WPW_C_MUTED, 0);
    wpw_rect rr = {x + w - 36, y + 2, 36, 36};
    icon(c, (wpw_rect){rr.x + 9, rr.y + 9, 18, 18}, "refresh", WPW_C_TEXT);
    act(c, rr, WPW_ACT_SHOW_OTHER_SUGGESTIONS);
    y += 40 + 8;
    for (size_t i = 0; i < s->suggestion_count; i++) {
        const wp_suggestion *g = &s->suggestions[i];
        wpw_rect r = {x, y, w, 46};
        fill(c, r, WPW_C_CARD, WPW_RADIUS);
        stroke(c, r, WPW_C_EDGE, WPW_RADIUS, 1.0f, false);
        icon_dot(c, x + 5, y + (r.h - WPW_ICON_DOT) / 2, g->icon, false);
        float tx = x + 5 + WPW_ICON_DOT + 10, tw = w - (tx - x) - 40;
        tw = tw > 0 ? tw : 0;
        text(c, (wpw_rect){tx, y + 4, tw, 20}, g->title, WPW_F_BODY_BOLD, WPW_C_TEXT, 0);
        text(c, (wpw_rect){tx, y + 24, tw, 18}, g->reason, WPW_F_SMALL, WPW_C_MUTED, 0);
        wpw_rect br = {x + w - 36, y + 7, 32, 32};
        icon(c, (wpw_rect){br.x + 8, br.y + 8, 16, 16}, g->added ? "check" : "plus", WPW_C_MUTED);
        if (s->can_edit) {
            wpw_hit *h =
                act(c, br, g->added ? WPW_ACT_TAKE_BACK_SUGGESTION : WPW_ACT_ADD_SUGGESTION);
            if (h != NULL) {
                h->arg = g->title;
                h->arg2 = g->reason;
            }
        }
        y += 46 + 6;
    }
    return y;
}

/* The To-do sidebar beside the day (Desktop.dc.html): its name, how many
   tasks have no day, then the list. */
static float todo_sidebar(ctx *c, float x, float y, float w)
{
    const wp_screen *s = c->s;
    text(c, (wpw_rect){x, y, w, 28}, S_TODO, WPW_F_HEADING, WPW_C_TEXT, 0);
    y += 28;
    size_t n = 0;
    for (size_t g = 0; g < s->group_count; g++) {
        n += is_done_group(&s->groups[g]) ? 0 : s->groups[g].card_count;
    }
    char count[64];
    snprintf(count, sizeof count, "%zu %s", n, n == 1 ? S_WITHOUT_DAY_1 : S_WITHOUT_DAY);
    text(c, (wpw_rect){x, y, w, 20}, copy_text(c, count, strlen(count)), WPW_F_BODY, WPW_C_MUTED,
         0);
    y += 20 + 14;
    y = todo_list(c, x, y, w);
    /* 4.5: at the foot of the sidebar when there is room (margin-top: auto), else after the list. */
    float sh = suggestions_height(s);
    if (sh > 0) {
        float bottom = c->sidebar_bottom - 20 - sh;
        return suggested(c, x, y > bottom ? y + 8 : bottom, w);
    }
    return y;
}

static float settings_view(ctx *c, float x, float y, float w)
{
    const wp_screen *s = c->s;
    text(c, (wpw_rect){x, y, w, 28}, S_BUDGETS, WPW_F_HEADING, WPW_C_TEXT, 0);
    y += 38;
    for (int d = 0; d < 7; d++) {
        text(c, (wpw_rect){x, y + 10, w - 130, 20}, S_WEEKDAYS[d], WPW_F_BODY, WPW_C_TEXT, 0);
        wp_field f = {WP_FIELD_BUDGET, {{0}}, d};
        field(c, (wpw_rect){x + w - 120, y, 120, WPW_FIELD_H}, f, s->budgets[d], NULL, WPW_F_BODY,
              false, true);
        y += WPW_FIELD_H + 8;
    }
    y += 16;
    text(c, (wpw_rect){x, y, w, 28}, S_FOLDER, WPW_F_HEADING, WPW_C_TEXT, 0);
    y += 38;
    if (s->folder != NULL) {
        float fh = height(c, WPW_F_BODY, s->folder, w);
        text(c, (wpw_rect){x, y, w, fh}, s->folder, WPW_F_BODY, WPW_C_TEXT, WPW_TEXT_WRAP);
        y += fh + 10;
    }
    float bw = pill(c, x, y, WPW_BUTTON, S_CHANGE, false, false);
    if (s->can_edit) {
        hit(c, WPW_HIT_PICK_FOLDER, (wpw_rect){x, y, bw, WPW_BUTTON});
    }
    y += WPW_BUTTON + 16;
    const char *lines[3] = {s->folder_error, s->damaged_lines, s->clock_warning};
    for (int i = 0; i < 3; i++) {
        if (lines[i] != NULL) {
            float lh = height(c, WPW_F_BODY, lines[i], w);
            text(c, (wpw_rect){x, y, w, lh}, lines[i], WPW_F_BODY,
                 i == 0 ? WPW_C_WARN : WPW_C_MUTED, WPW_TEXT_WRAP);
            y += lh + 8;
        }
    }
    /* 12.1: export works in "Folder unavailable" mode too (it reads the
       cache), so it is not tied to can_edit. */
    y += 16;
    text(c, (wpw_rect){x, y, w, 28}, S_YOUR_DATA, WPW_F_HEADING, WPW_C_TEXT, 0);
    y += 38;
    float dh = height(c, WPW_F_BODY, S_DATA_LINE, w);
    text(c, (wpw_rect){x, y, w, dh}, S_DATA_LINE, WPW_F_BODY, WPW_C_MUTED, WPW_TEXT_WRAP);
    y += dh + 10;
    float ew = pill(c, x, y, WPW_BUTTON, S_EXPORT, false, false);
    hit(c, WPW_HIT_EXPORT, (wpw_rect){x, y, ew, WPW_BUTTON});
    y += WPW_BUTTON + 8;
    if (c->st->export_note != NULL) {
        float nh = height(c, WPW_F_BODY, c->st->export_note, w);
        text(c, (wpw_rect){x, y, w, nh}, c->st->export_note, WPW_F_BODY, WPW_C_MUTED,
             WPW_TEXT_WRAP);
        y += nh + 8;
    }
    return y;
}

/* ---- The right-hand pane: task view (10.7) or panel (5.3) -------------- */

static void close_button(ctx *c, float x, float y, wpw_action_kind kind, const wp_id *id)
{
    wpw_rect r = {x, y, 36, 36};
    icon(c, (wpw_rect){x + 9, y + 9, 18, 18}, "x", WPW_C_MUTED);
    wpw_hit *h = act(c, r, kind);
    if (h != NULL && id != NULL) {
        h->action.id = *id;
    }
}

static long days_from_civil(int y, int m, int d);
static void civil_from_days(long z, int *y, int *m, int *d);
static bool day_parts(wp_day day, int *y, int *m, int *d);

/* Where the open task is: on a day shown (its day and part), on the
   To-do list (part -1), or where the task view last put it (ui.h); false
   when on a day that is not shown and was not put there from here. */
static bool task_place(ctx *c, wp_day *day, int *part)
{
    const wp_screen *s = c->s;
    const wp_id id = s->task->task;
    for (size_t d = 0; d < s->day_count && d < WP_DAYS_MAX; d++) {
        for (int p = 0; p < WP_PART_COUNT; p++) {
            const wp_part *pt = &s->days[d].parts[p];
            for (size_t i = 0; i < pt->card_count; i++) {
                if (same_id(pt->cards[i].task, id)) {
                    *day = s->days[d].day;
                    *part = p;
                    return true;
                }
            }
        }
    }
    if (!s->task_has_start_control) {
        *part = -1; /* 3.7: only a task on a day has a start time control */
        memset(day, 0, sizeof *day);
        return true;
    }
    const wpw_ui_state *st = c->st;
    if (same_id(st->placed_task, id) && st->placed_part >= 0) {
        *day = st->placed_day;
        *part = st->placed_part;
        return true;
    }
    return false;
}

/* "Fri, 11 Dec 2026" (the year only when not that of `ref`). */
static const char *day_label(ctx *c, wp_day day, wp_day ref)
{
    static const char *const dows[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    int y, m, d, ry, rm, rd;
    if (!day_parts(day, &y, &m, &d)) {
        return S_NO_DATE;
    }
    long z = days_from_civil(y, m, d);
    int dow = (int)(((z % 7) + 7 + 3) % 7); /* 1970-01-01 was a Thursday */
    char buf[32];
    if (day_parts(ref, &ry, &rm, &rd) && ry == y) {
        snprintf(buf, sizeof buf, "%s, %d %.3s", dows[dow], d, S_MONTHS[m - 1]);
    } else {
        snprintf(buf, sizeof buf, "%s, %d %.3s %d", dows[dow], d, S_MONTHS[m - 1], y);
    }
    return copy_text(c, buf, strlen(buf));
}

/* A soft pill on the right of a settings row, with a chevron when it
   opens a menu; returns its rect. */
static wpw_rect row_pill(ctx *c, float right, float y, float rh, const char *label, bool chevron,
                         bool open)
{
    float pw = width(c, WPW_F_BODY_BOLD, label) + (chevron ? 52 : 32);
    wpw_rect r = {right - pw, y + (rh - 36) / 2, pw, 36};
    fill(c, r, open ? WPW_C_RAISED : WPW_C_WELL, 18);
    if (open) {
        stroke(c, r, WPW_C_ACCENT, 18, 1.5f, false);
    }
    text(c, (wpw_rect){r.x + 16, r.y, pw - (chevron ? 44 : 32), 36}, label, WPW_F_BODY_BOLD,
         WPW_C_TEXT, chevron ? 0 : WPW_TEXT_CENTER);
    if (chevron) {
        icon(c, (wpw_rect){r.x + pw - 32, r.y + 9, 18, 18}, "down", WPW_C_TEXT);
    }
    return r;
}

/* A label on the left of a settings row. */
static void row_label(ctx *c, float x, float y, float rh, const char *s)
{
    text(c, (wpw_rect){x + 16, y, 150, rh}, s, WPW_F_BODY, WPW_C_TEXT, 0);
}

/* The hit of a control that opens menu `m`. */
static void menu_opener(ctx *c, wpw_rect r, int m)
{
    if (!c->s->can_edit) {
        return;
    }
    wpw_hit *h = hit(c, WPW_HIT_MENU, r);
    if (h != NULL) {
        h->delta = m;
    }
}

/* The box of an open menu, under `below`, `w` wide and `h` high; it
   takes the clicks that land on it between its options. */
static wpw_rect menu_box(ctx *c, wpw_rect below, float x, float right, float w, float h)
{
    float mx = below.x + below.w - w;
    mx = mx < x ? x : mx;
    mx = mx + w > right ? right - w : mx;
    wpw_rect r = {mx, below.y + below.h + 6, w, h};
    fill(c, (wpw_rect){r.x, r.y + 2, r.w, r.h}, WPW_C_EDGE, 14); /* a soft shadow */
    fill(c, r, WPW_C_CARD, 14);
    stroke(c, r, WPW_C_EDGE, 14, 1.0f, false);
    wpw_hit *hh = hit(c, WPW_HIT_MENU, r);
    if (hh != NULL) {
        hh->delta = -1;
        hh->in_menu = true;
    }
    return r;
}

/* An option of a list menu: its name, a check when chosen. */
static wpw_hit *menu_option(ctx *c, wpw_rect box, float *y, const char *name, bool on,
                            wpw_action_kind kind)
{
    wpw_rect r = {box.x + 6, *y, box.w - 12, 36};
    if (on) {
        fill(c, r, WPW_C_RAISED, 10);
    }
    text(c, (wpw_rect){r.x + 12, r.y, r.w - 44, 36}, name, WPW_F_BODY,
         on ? WPW_C_ACCENT : WPW_C_TEXT, 0);
    if (on) {
        icon(c, (wpw_rect){r.x + r.w - 30, r.y + 9, 18, 18}, "check", WPW_C_ACCENT);
    }
    *y += 36;
    wpw_hit *h = act(c, r, kind);
    if (h != NULL) {
        h->in_menu = true;
        if (c->s->task != NULL) {
            h->action.id = c->s->task->task;
        }
    }
    return h;
}

/* The date menu: a month of days, each a 3.6 "put on" that day, in the
   task's part (Anytime from the To-do list), and "No date" (To-do). */
static float date_menu(ctx *c, wpw_rect below, float x, float right, wp_day base, int part,
                       bool add)
{
    int y0, m0, d0;
    if (!day_parts(base, &y0, &m0, &d0)) {
        return 0;
    }
    int months = y0 * 12 + (m0 - 1) + c->st->menu_month;
    months = months < 1970 * 12 ? 1970 * 12 : months > 9999 * 12 + 11 ? 9999 * 12 + 11 : months;
    int my = months / 12, mm = months % 12 + 1;
    long first = days_from_civil(my, mm, 1);
    int lead = (int)(((first % 7) + 7 + 3) % 7); /* Monday first */
    long next = mm == 12 ? days_from_civil(my + 1, 1, 1) : days_from_civil(my, mm + 1, 1);
    int count = (int)(next - first);
    int rows = (lead + count + 6) / 7;
    float cell = 36;
    float w = 7 * cell + 16;
    float h = 44 + 20 + rows * cell + 8 + 44;
    wpw_rect box = menu_box(c, below, x, right, w, h);
    float bx = box.x + 8, by = box.y + 4;
    char title[32];
    snprintf(title, sizeof title, "%s %d", S_MONTHS[mm - 1], my);
    text(c, (wpw_rect){bx + 40, by, w - 96, 40}, copy_text(c, title, strlen(title)),
         WPW_F_BODY_BOLD, WPW_C_TEXT, WPW_TEXT_CENTER);
    for (int k = 0; k < 2; k++) {
        wpw_rect r = {k == 0 ? bx : bx + 7 * cell - 36, by + 2, 36, 36};
        icon(c, (wpw_rect){r.x + 9, r.y + 9, 18, 18}, k == 0 ? "left" : "right", WPW_C_TEXT);
        wpw_hit *hh = hit(c, WPW_HIT_MONTH, r);
        if (hh != NULL) {
            hh->delta = k == 0 ? -1 : 1;
            hh->in_menu = true;
        }
    }
    by += 44;
    static const char *const letters[7] = {"M", "T", "W", "T", "F", "S", "S"};
    for (int i = 0; i < 7; i++) {
        text(c, (wpw_rect){bx + i * cell, by, cell, 16}, letters[i], WPW_F_TINY, WPW_C_MUTED,
             WPW_TEXT_CENTER);
    }
    by += 20;
    for (int i = 0; i < count; i++) {
        int slot = lead + i;
        wpw_rect r = {bx + (float)(slot % 7) * cell + 2, by + (float)(slot / 7) * cell + 2,
                      cell - 4, cell - 4};
        bool on = part >= 0 && my == y0 && mm == m0 && i + 1 == d0 && c->st->menu_month == 0;
        if (on) {
            fill(c, r, WPW_C_ACCENT, r.w / 2);
        }
        char num[12];
        snprintf(num, sizeof num, "%d", i + 1);
        text(c, r, copy_text(c, num, strlen(num)), WPW_F_SMALL, on ? WPW_C_ONACC : WPW_C_TEXT,
             WPW_TEXT_CENTER);
        wpw_hit *hh = act(c, r, add ? WPW_ACT_ADD_PUT_ON_DAY : WPW_ACT_PUT_ON_DAY);
        if (hh != NULL) {
            hh->in_menu = true;
            if (!add) {
                hh->action.id = c->s->task->task;
            }
            char dt[40];
            snprintf(dt, sizeof dt, "%04d-%02d-%02d", my, mm, i + 1);
            snprintf(hh->action.day.text, sizeof hh->action.day.text, "%.10s", dt);
            hh->action.n = part >= 0 ? part : 0;
        }
    }
    by += (float)rows * cell + 8;
    line(c, box.x, by, box.w, 0, WPW_C_EDGE);
    float oy = by + 4;
    menu_option(c, box, &oy, S_NO_DATE, part < 0,
                add ? WPW_ACT_ADD_PUT_ON_TODO : WPW_ACT_PUT_ON_TODO);
    return box.y + box.h;
}

/* The task view (10.7), laid out as Davy's reference (2026-12-10): the
   title with its icon on a card; a card of rows for Time of day, Date,
   Duration, Start time and Priority, the choices in menus; the steps on a
   card of their own; Delete. */
static float task_pane(ctx *c, float x, float y, float w)
{
    const wp_screen *s = c->s;
    const wpw_ui_state *st = c->st;
    const wp_card *k = s->task;
    bool edit = s->can_edit;
    int menu = st->menu;
    wpw_rect opener = {0, 0, 0, 0}; /* the control of the open menu */

    /* Close, top right, as a round button. */
    {
        wpw_rect r = {x + w - 36, y - 6, 36, 36};
        fill(c, r, WPW_C_CARD, 18);
        icon(c, (wpw_rect){r.x + 9, r.y + 9, 18, 18}, "x", WPW_C_TEXT);
        act_id(c, r, WPW_ACT_CLOSE_TASK, k->task);
        y += 40;
    }

    /* The title card: the title, the icon (opens the icon menu). */
    {
        wpw_rect r = {x, y, w, 60};
        fill(c, r, WPW_C_CARD, 22);
        wp_field title = {WP_FIELD_TITLE, k->task, 0};
        wpw_rect ib = {x + w - 74, y + 12, 62, 36};
        bare_field(c, (wpw_rect){x + 4, y + 8, w - 84, 44}, title, s->task_title, NULL,
                   WPW_F_HEADING, false, WPW_C_CARD);
        icon_dot(c, ib.x + 3, ib.y + 3, k->icon, false);
        icon(c, (wpw_rect){ib.x + 40, ib.y + 9, 18, 18}, menu == WPW_MENU_ICON ? "down" : "right",
             WPW_C_TEXT);
        menu_opener(c, ib, WPW_MENU_ICON);
        if (menu == WPW_MENU_ICON) {
            opener = ib;
        }
        y += 60 + 10;
    }

    /* Done (3.4) and the card's texts (10.7). */
    tick(c, x - 1, y - 6, k->ticked, k->task, false);
    text(c, (wpw_rect){x + 36, y + 2, 60, 20}, S_DONE, WPW_F_BODY, WPW_C_TEXT, 0);
    {
        float dw = width(c, WPW_F_BODY, S_DONE) + 50;
        texts_line(c, x + dw, y + 3, w - dw, k, true, k->text_count);
    }
    y += 34;
    if (k->length_undo.text != NULL) {
        y += undo_line(c, x + 4, y, w - 8, &k->length_undo, WPW_C_MUTED) + 4;
    }
    if (note_of(s, k->task)) {
        y += note_panel(c, x + 4, y, w - 8);
    }

    /* The settings card. */
    wp_day day;
    int part = -1;
    bool placed = task_place(c, &day, &part);
    const float rh = 58;
    float top = y;
    size_t bg = fill(c, (wpw_rect){x, y, w, 0}, WPW_C_CARD, 20);
    float right = x + w - 12;

    row_label(c, x, y, rh, S_PART);
    {
        const char *now = !placed ? "" : part < 0 ? S_TODO : S_PARTS[part];
        wpw_rect r =
            row_pill(c, right, y, rh, now[0] ? now : S_PARTS[0], true, menu == WPW_MENU_PART);
        menu_opener(c, r, WPW_MENU_PART);
        if (menu == WPW_MENU_PART) {
            opener = r;
        }
    }
    y += rh;
    line(c, x + 16, y, w - 32, 0, WPW_C_EDGE);

    row_label(c, x, y, rh, S_DATE);
    {
        const char *now = placed && part >= 0 ? day_label(c, day, st->last_day) : S_NO_DATE;
        wpw_rect r = row_pill(c, right, y, rh, now, false, menu == WPW_MENU_DATE);
        menu_opener(c, r, WPW_MENU_DATE);
        if (menu == WPW_MENU_DATE) {
            opener = r;
        }
    }
    y += rh;
    line(c, x + 16, y, w - 32, 0, WPW_C_EDGE);

    /* Repeat (docs/PLAN.md "Repeating tasks"), while the core shows it. */
    if (s->task_has_repeat_control) {
        row_label(c, x, y, rh, S_REPEAT);
        int rv = (int)s->task_repeat;
        const char *now = S_REPEATS[rv >= 0 && rv < 5 ? rv : 0];
        wpw_rect r = row_pill(c, right, y, rh, now, true, menu == WPW_MENU_REPEAT);
        menu_opener(c, r, WPW_MENU_REPEAT);
        if (menu == WPW_MENU_REPEAT) {
            opener = r;
        }
        y += rh;
        line(c, x + 16, y, w - 32, 0, WPW_C_EDGE);
    }

    row_label(c, x, y, rh, S_LENGTH);
    {
        wp_field len = {WP_FIELD_LENGTH, k->task, 0};
        wpw_rect r = {right - 80, y + (rh - 36) / 2, 80, 36};
        fill(c, r, WPW_C_WELL, 18);
        bare_field(c, r, len, s->task_length, NULL, WPW_F_BODY_BOLD, true, WPW_C_WELL);
    }
    y += rh;

    if (s->task_has_start_control) {
        line(c, x + 16, y, w - 32, 0, WPW_C_EDGE);
        row_label(c, x, y, rh, S_START);
        const char *now = "";
        if (s->task_start >= 0) {
            char buf[8];
            snprintf(buf, sizeof buf, "%02d:%02d", s->task_start / 60 % 100, s->task_start % 60);
            now = copy_text(c, buf, strlen(buf));
        }
        float fr = right;
        if (s->task_start >= 0) {
            wpw_rect cr = {right - 36, y + (rh - 36) / 2, 36, 36};
            icon(c, (wpw_rect){cr.x + 9, cr.y + 9, 18, 18}, "x", WPW_C_MUTED);
            if (edit) {
                act_id(c, cr, WPW_ACT_CLEAR_START, k->task);
            }
            fr -= 40;
        }
        wpw_rect r = {fr - 80, y + (rh - 36) / 2, 80, 36};
        fill(c, r, WPW_C_WELL, 18);
        text(c, (wpw_rect){r.x + 14, r.y, r.w - 20, 36}, now[0] ? now : "--:--", WPW_F_BODY_BOLD,
             now[0] ? WPW_C_TEXT : WPW_C_MUTED, 0);
        wpw_hit *h = edit ? hit(c, WPW_HIT_START, r) : NULL;
        if (h != NULL) {
            h->action.id = k->task;
            h->content = now;
            h->enabled = true;
            h->font = WPW_F_BODY;
        }
        y += rh;
    }
    line(c, x + 16, y, w - 32, 0, WPW_C_EDGE);

    row_label(c, x, y, rh, S_PRIORITY);
    {
        const char *now = k->priority != NULL ? k->priority : S_PRIOS[0];
        wpw_rect r = row_pill(c, right, y, rh, now, true, menu == WPW_MENU_PRIO);
        menu_opener(c, r, WPW_MENU_PRIO);
        if (menu == WPW_MENU_PRIO) {
            opener = r;
        }
    }
    y += rh;
    if (!c->l->failed) {
        c->l->ops[bg].r.h = y - top;
    }
    y += 14;

    /* The steps card (4.3, 3.8): each step a row with its tick, its title
       to edit, a grip when there are two or more, and remove. */
    {
        float stop = y;
        size_t sbg = fill(c, (wpw_rect){x, y, w, 0}, WPW_C_CARD, 20);
        text(c, (wpw_rect){x + 16, y + 14, w - 32, 20}, S_STEPS, WPW_F_BODY_BOLD, WPW_C_TEXT, 0);
        y += 46;
        float sx = x + 12, sw = w - 24;
        bool grips = edit && s->step_count > 1;
        float steps_top = y;
        for (size_t i = 0; i < s->step_count; i++) {
            const wp_step *sp = &s->steps[i];
            wpw_rect row = {sx, y, sw, 44};
            stroke(c, row, WPW_C_EDGE, 14, 1.0f, false);
            tick(c, sx - 2, y + 4, sp->ticked, sp->step, true);
            /* The step's icon (3.8): opens the icon menu for it. */
            {
                wpw_rect ir = {sx + 34, y + 8, 28, 28};
                int fam = wpw_icon_family(sp->icon);
                bool open_here = menu == WPW_MENU_STEP_ICON && same_id(st->menu_step, sp->step);
                fill(c, ir, (wpw_colour)(WPW_C_T1B + 2 * (fam - 1)), 14);
                if (open_here) {
                    stroke(c, ir, WPW_C_ACCENT, 14, 1.5f, false);
                    opener = ir;
                }
                icon(c, (wpw_rect){ir.x + 6, ir.y + 6, 16, 16},
                     sp->icon != NULL ? sp->icon : "task", (wpw_colour)(WPW_C_T1F + 2 * (fam - 1)));
                if (edit) {
                    wpw_hit *mh = hit(c, WPW_HIT_MENU, ir);
                    if (mh != NULL) {
                        mh->delta = WPW_MENU_STEP_ICON;
                        mh->action.id = sp->step;
                    }
                }
            }
            float gw = grips ? 26.0f : 0.0f;
            wp_field f = {WP_FIELD_STEP_TITLE, sp->step, 0};
            bare_field(c, (wpw_rect){sx + 64, y + 2, sw - 64 - 40 - gw, 40}, f, sp->title, NULL,
                       WPW_F_BODY_BOLD, false, WPW_C_CARD);
            if (grips) {
                wpw_rect g = {sx + sw - 40 - gw, y, gw, 44};
                icon(c, (wpw_rect){g.x + 3, y + 12, 20, 20}, "grip", WPW_C_LINE);
                wpw_drag_source *d = add_source(c, g, row);
                if (d != NULL) {
                    d->step = true;
                    d->id = sp->step;
                    d->title = sp->title.content;
                    d->ticked = sp->ticked;
                }
            }
            if (edit) {
                wpw_rect xr = {sx + sw - 36, y + 9, 26, 26};
                fill(c, xr, WPW_C_WELL, 13);
                icon(c, (wpw_rect){xr.x + 7, xr.y + 7, 12, 12}, "x", WPW_C_TEXT);
                act_id(c, (wpw_rect){xr.x - 5, y + 4, 36, 36}, WPW_ACT_DELETE_STEP, sp->step);
            }
            y += 44 + 6;
        }
        if (grips) {
            add_drop(c, WPW_DROP_STEPS,
                     (wpw_rect){sx - 12, steps_top - 12, sw + 24, y - steps_top + 18});
        }
        wp_field add = {WP_FIELD_CREATE_STEP, k->task, 0};
        wpw_rect ar = {sx, y, sw, 44};
        stroke(c, ar, WPW_C_EDGE, 14, 1.0f, false);
        bare_field(c, (wpw_rect){sx + 2, y + 2, sw - 4, 40}, add, s->create_step, S_ADD_STEP,
                   WPW_F_BODY, false, WPW_C_CARD);
        y += 44 + 12;
        if (!c->l->failed) {
            c->l->ops[sbg].r.h = y - stop;
        }
        y += 16;
    }

    if (edit) {
        float dw = width(c, WPW_F_BODY_BOLD, S_DELETE) + 32;
        wpw_rect r = {x, y, dw, WPW_BUTTON};
        stroke(c, r, WPW_C_WARN, WPW_BUTTON / 2.0f, 1.0f, false);
        text(c, r, S_DELETE, WPW_F_BODY_BOLD, WPW_C_WARN, WPW_TEXT_CENTER);
        act_id(c, r, WPW_ACT_DELETE_TASK, k->task);
        y += WPW_BUTTON;
    }
    y += 24;

    /* The open menu, last, so that it lies on top. */
    float bottom = y;
    if (edit && opener.w > 0) {
        if (menu == WPW_MENU_ICON || menu == WPW_MENU_STEP_ICON) {
            /* The task's icon (3.3) or a step's (3.8): the icons of 10.6. */
            bool of_step = menu == WPW_MENU_STEP_ICON;
            const char *now = k->icon;
            for (size_t i = 0; of_step && i < s->step_count; i++) {
                if (same_id(s->steps[i].step, st->menu_step)) {
                    now = s->steps[i].icon;
                }
            }
            float cell = 44;
            wpw_rect box = menu_box(c, opener, x, x + w, 6 * cell + 16, 2 * cell + 16);
            for (int i = 0; i < 12; i++) {
                wpw_rect r = {box.x + 8 + (float)(i % 6) * cell + 3,
                              box.y + 8 + (float)(i / 6) * cell + 3, 38, 38};
                bool on = now != NULL && strcmp(now, ICONS[i]) == 0;
                fill(c, r, on ? WPW_C_RAISED : WPW_C_CARD, 19);
                stroke(c, r, on ? WPW_C_ACCENT : WPW_C_EDGE, 19, on ? 1.5f : 1.0f, false);
                icon(c, (wpw_rect){r.x + 10, r.y + 10, 18, 18}, ICONS[i],
                     on ? WPW_C_ACCENT : WPW_C_TEXT);
                wpw_hit *h = act(c, r, of_step ? WPW_ACT_SET_STEP_ICON : WPW_ACT_SET_ICON);
                if (h != NULL) {
                    h->in_menu = true;
                    h->action.id = of_step ? st->menu_step : k->task;
                    h->arg = ICONS[i];
                }
            }
            bottom = box.y + box.h + 12 > bottom ? box.y + box.h + 12 : bottom;
        } else if (menu == WPW_MENU_PART) {
            wpw_rect box = menu_box(c, opener, x, x + w, 200, 5 * 36 + 12);
            float oy = box.y + 6;
            menu_option(c, box, &oy, S_TODO, placed && part < 0, WPW_ACT_PUT_ON_TODO);
            wp_day on_day = placed && part >= 0 ? day : st->last_day;
            for (int p = 0; p < WP_PART_COUNT; p++) {
                wpw_hit *h =
                    menu_option(c, box, &oy, S_PARTS[p], placed && part == p, WPW_ACT_PUT_ON_DAY);
                if (h != NULL) {
                    h->action.day = on_day;
                    h->action.n = p;
                }
            }
            bottom = box.y + box.h + 12 > bottom ? box.y + box.h + 12 : bottom;
        } else if (menu == WPW_MENU_DATE) {
            wp_day base = placed && part >= 0 ? day : st->last_day;
            float mb = date_menu(c, opener, x, x + w, base, placed ? part : 0, false) + 12;
            bottom = mb > bottom ? mb : bottom;
        } else if (menu == WPW_MENU_REPEAT) {
            wpw_rect box = menu_box(c, opener, x, x + w, 200, 5 * 36 + 12);
            float oy = box.y + 6;
            for (int r = 0; r < 5; r++) {
                wpw_hit *h = menu_option(c, box, &oy, S_REPEATS[r], (int)s->task_repeat == r,
                                         WPW_ACT_SET_REPEAT);
                if (h != NULL) {
                    h->action.n = r;
                }
            }
            bottom = box.y + box.h + 12 > bottom ? box.y + box.h + 12 : bottom;
        } else if (menu == WPW_MENU_PRIO) {
            wpw_rect box = menu_box(c, opener, x, x + w, 200, 4 * 36 + 12);
            float oy = box.y + 6;
            for (int p = 3; p >= 0; p--) {
                const char *name = S_PRIOS[p];
                bool on = k->priority != NULL ? strcmp(k->priority, name) == 0 : p == 0;
                wpw_hit *h = menu_option(c, box, &oy, name, on, WPW_ACT_SET_PRIORITY);
                if (h != NULL) {
                    h->action.n = p;
                }
            }
            bottom = box.y + box.h + 12 > bottom ? box.y + box.h + 12 : bottom;
        }
    }
    return bottom;
}

static float panel_pane(ctx *c, float x, float y, float w)
{
    const wp_screen *s = c->s;
    close_button(c, x + w - 36, y - 6, WPW_ACT_CLOSE_PANEL, NULL);
    /* The panel's day line: of the day whose offers it lists. */
    const wp_text *dl = NULL;
    for (size_t d = 0; d < s->day_count && d < WP_DAYS_MAX; d++) {
        if (strcmp(s->days[d].day.text, s->panel_day.text) == 0) {
            dl = &s->days[d].day_line;
        }
    }
    if (dl != NULL && dl->text != NULL) {
        text(c, (wpw_rect){x, y, w - 44, 28}, dl->text, WPW_F_HEADING, text_colour(dl->colour), 0);
    }
    y += 44;
    for (size_t i = 0; i < s->offer_count; i++) {
        const wp_offer *o = &s->offers[i];
        float top = y;
        size_t bg = fill(c, (wpw_rect){x, y, w, 0}, WPW_C_CARD, WPW_RADIUS);
        float tw = w - 28;
        float th = height(c, WPW_F_BODY_BOLD, o->title, tw);
        text(c, (wpw_rect){x + 14, y + 12, tw, th}, o->title, WPW_F_BODY_BOLD, WPW_C_TEXT,
             WPW_TEXT_WRAP);
        y += 12 + th;
        text(c, (wpw_rect){x + 14, y, tw, 18}, o->length, WPW_F_SMALL, WPW_C_MUTED, 0);
        y += 22;
        for (size_t l = 0; l < o->line_count && l < 2; l++) {
            text(c, (wpw_rect){x + 14, y, tw, 18}, o->lines[l].text, WPW_F_SMALL,
                 text_colour(o->lines[l].colour), 0);
            y += 20;
        }
        y += 6;
        float bw = pill(c, x + 14, y, 36, S_MOVE, false, o->primary);
        if (s->can_edit) {
            act_id(c, (wpw_rect){x + 14, y, bw, 36}, WPW_ACT_MOVE_TO_NEXT_DAY, o->task);
        }
        y += 36 + 12;
        if (!c->l->failed) {
            c->l->ops[bg].r.h = y - top;
        }
        stroke(c, (wpw_rect){x, top, w, y - top}, o->primary ? WPW_C_ACCENT : WPW_C_EDGE,
               WPW_RADIUS, 1.0f, false);
        y += 10;
    }
    return y;
}

/* ---- The window --------------------------------------------------------- */

/* "9 December 2026" -> "December 2026", the design's title (the day
   itself is in the day's head). */
/* The add sheet (3.12), as the reference app's "Add task" (Tiimo on
   Mobbin): × and ✓ over a title card with the icon, a card of rows for
   Time of day, Date, Duration (with quick picks), Start time and Priority,
   the draft steps on a card of their own, then "Add task".  Nothing is
   written until Save; the choices are the draft's, held by the core. */
static float add_pane(ctx *c, float x, float y, float w)
{
    const wp_screen *s = c->s;
    const wpw_ui_state *st = c->st;
    const wp_add_sheet *a = s->add;
    int menu = st->menu;
    wpw_rect opener = {0, 0, 0, 0};
    bool save = a->can_save && s->can_edit;

    /* × on the left, the heading, ✓ on the right (enabled when Save writes). */
    {
        wpw_rect xr = {x, y - 6, 36, 36};
        fill(c, xr, WPW_C_CARD, 18);
        icon(c, (wpw_rect){xr.x + 9, xr.y + 9, 18, 18}, "x", WPW_C_TEXT);
        act(c, xr, WPW_ACT_ADD_CANCEL);
        text(c, (wpw_rect){x + 44, y - 6, w - 88, 36}, S_NEW_TASK, WPW_F_BODY_BOLD, WPW_C_TEXT,
             WPW_TEXT_CENTER);
        wpw_rect cr = {x + w - 36, y - 6, 36, 36};
        fill(c, cr, save ? WPW_C_ACCENT : WPW_C_WELL, 18);
        icon(c, (wpw_rect){cr.x + 9, cr.y + 9, 18, 18}, "check", save ? WPW_C_ONACC : WPW_C_MUTED);
        if (save) {
            act(c, cr, WPW_ACT_ADD_SAVE);
        }
        y += 40;
    }

    /* The title card: the title input (Enter is Save, 0.7), the icon. */
    {
        wpw_rect r = {x, y, w, 60};
        fill(c, r, WPW_C_CARD, 22);
        wp_field title = {WP_FIELD_ADD_TITLE, {{0}}, 0};
        wpw_rect ib = {x + w - 74, y + 12, 62, 36};
        bare_field(c, (wpw_rect){x + 4, y + 8, w - 84, 44}, title, a->title, S_TITLE_HINT,
                   WPW_F_HEADING, false, WPW_C_CARD);
        icon_dot(c, ib.x + 3, ib.y + 3, a->icon, false);
        icon(c, (wpw_rect){ib.x + 40, ib.y + 9, 18, 18}, menu == WPW_MENU_ICON ? "down" : "right",
             WPW_C_TEXT);
        menu_opener(c, ib, WPW_MENU_ICON);
        if (menu == WPW_MENU_ICON) {
            opener = ib;
        }
        y += 60 + 14;
    }

    /* The settings card. */
    const float rh = 58;
    float top = y;
    size_t bg = fill(c, (wpw_rect){x, y, w, 0}, WPW_C_CARD, 20);
    float right = x + w - 12;
    wp_day base = a->on_day ? a->day : st->last_day;

    row_label(c, x, y, rh, S_PART);
    {
        const char *now = a->on_day ? S_PARTS[a->part & 3] : S_TODO;
        wpw_rect r = row_pill(c, right, y, rh, now, true, menu == WPW_MENU_PART);
        menu_opener(c, r, WPW_MENU_PART);
        if (menu == WPW_MENU_PART) {
            opener = r;
        }
    }
    y += rh;
    line(c, x + 16, y, w - 32, 0, WPW_C_EDGE);

    row_label(c, x, y, rh, S_DATE);
    {
        const char *now = a->on_day ? day_label(c, a->day, st->last_day) : S_NO_DATE;
        wpw_rect r = row_pill(c, right, y, rh, now, false, menu == WPW_MENU_DATE);
        menu_opener(c, r, WPW_MENU_DATE);
        if (menu == WPW_MENU_DATE) {
            opener = r;
        }
    }
    y += rh;
    line(c, x + 16, y, w - 32, 0, WPW_C_EDGE);

    /* Duration: the number input, and quick picks that type into it. */
    row_label(c, x, y, rh, S_LENGTH);
    {
        wp_field len = {WP_FIELD_ADD_LENGTH, {{0}}, 0};
        wpw_rect r = {right - 80, y + (rh - 36) / 2, 80, 36};
        fill(c, r, WPW_C_WELL, 18);
        bare_field(c, r, len, a->length, "0", WPW_F_BODY_BOLD, true, WPW_C_WELL);
        y += rh - 8;
        float px = x + 16;
        for (int i = 0; i < 4; i++) {
            char label[8];
            snprintf(label, sizeof label, "%d", QUICK_LENGTHS[i]);
            const char *t = copy_text(c, label, strlen(label));
            bool on = a->length.content != NULL && strcmp(a->length.content, t) == 0;
            float pw = pill(c, px, y, 32, t, on, false);
            wpw_hit *h = act(c, (wpw_rect){px, y, pw, 32}, WPW_ACT_FIELD_CHANGED);
            if (h != NULL) {
                h->action.field = len;
                h->arg = t;
            }
            px += pw + 8;
        }
        y += 32 + 12;
    }

    if (a->on_day) {
        line(c, x + 16, y, w - 32, 0, WPW_C_EDGE);
        row_label(c, x, y, rh, S_START);
        const char *now = "";
        if (a->start >= 0) {
            char buf[8];
            snprintf(buf, sizeof buf, "%02d:%02d", a->start / 60 % 100, a->start % 60);
            now = copy_text(c, buf, strlen(buf));
        }
        float fr = right;
        if (a->start >= 0) {
            wpw_rect cr = {right - 36, y + (rh - 36) / 2, 36, 36};
            icon(c, (wpw_rect){cr.x + 9, cr.y + 9, 18, 18}, "x", WPW_C_MUTED);
            act(c, cr, WPW_ACT_ADD_CLEAR_START);
            fr -= 40;
        }
        wpw_rect r = {fr - 80, y + (rh - 36) / 2, 80, 36};
        fill(c, r, WPW_C_WELL, 18);
        text(c, (wpw_rect){r.x + 14, r.y, r.w - 20, 36}, now[0] ? now : "--:--", WPW_F_BODY_BOLD,
             now[0] ? WPW_C_TEXT : WPW_C_MUTED, 0);
        wpw_hit *h = hit(c, WPW_HIT_START, r);
        if (h != NULL) {
            h->action.kind = WPW_ACT_ADD_SET_START; /* the sheet's start, not a task's */
            h->content = now;
            h->enabled = true;
            h->font = WPW_F_BODY;
        }
        y += rh;
    }
    line(c, x + 16, y, w - 32, 0, WPW_C_EDGE);

    row_label(c, x, y, rh, S_PRIORITY);
    {
        wpw_rect r = row_pill(c, right, y, rh, S_PRIOS[a->prio & 3], true, menu == WPW_MENU_PRIO);
        menu_opener(c, r, WPW_MENU_PRIO);
        if (menu == WPW_MENU_PRIO) {
            opener = r;
        }
    }
    y += rh;
    if (!c->l->failed) {
        c->l->ops[bg].r.h = y - top;
    }
    y += 14;

    /* The draft steps: each with its delete; the step input adds one (Enter). */
    {
        float stop = y;
        size_t sbg = fill(c, (wpw_rect){x, y, w, 0}, WPW_C_CARD, 20);
        text(c, (wpw_rect){x + 16, y + 14, w - 32, 20}, S_STEPS, WPW_F_BODY_BOLD, WPW_C_TEXT, 0);
        y += 46;
        float sx = x + 12, sw = w - 24;
        for (size_t i = 0; i < a->step_count; i++) {
            wpw_rect row = {sx, y, sw, 44};
            stroke(c, row, WPW_C_EDGE, 14, 1.0f, false);
            text(c, (wpw_rect){sx + 14, y, sw - 60, 44}, a->steps[i].title, WPW_F_BODY_BOLD,
                 WPW_C_TEXT, 0);
            wpw_rect xr = {sx + sw - 36, y + 9, 26, 26};
            fill(c, xr, WPW_C_WELL, 13);
            icon(c, (wpw_rect){xr.x + 7, xr.y + 7, 12, 12}, "x", WPW_C_TEXT);
            wpw_hit *h = act(c, (wpw_rect){xr.x - 5, y + 4, 36, 36}, WPW_ACT_ADD_DELETE_STEP);
            if (h != NULL) {
                h->action.n = a->steps[i].key;
            }
            y += 44 + 6;
        }
        wp_field add = {WP_FIELD_ADD_STEP, {{0}}, 0};
        wpw_rect ar = {sx, y, sw, 44};
        stroke(c, ar, WPW_C_EDGE, 14, 1.0f, false);
        bare_field(c, (wpw_rect){sx + 2, y + 2, sw - 4, 40}, add, a->create_step, S_ADD_STEP,
                   WPW_F_BODY, false, WPW_C_CARD);
        y += 44 + 12;
        if (!c->l->failed) {
            c->l->ops[sbg].r.h = y - stop;
        }
        y += 16;
    }

    /* "Add task" (Save) and Cancel. */
    {
        float pw = width(c, WPW_F_BODY_BOLD, S_SAVE_TASK) + 32;
        wpw_rect r = {x, y, pw, WPW_BUTTON};
        fill(c, r, save ? WPW_C_ACCENT : WPW_C_WELL, WPW_BUTTON / 2.0f);
        text(c, r, S_SAVE_TASK, WPW_F_BODY_BOLD, save ? WPW_C_ONACC : WPW_C_MUTED, WPW_TEXT_CENTER);
        if (save) {
            act(c, r, WPW_ACT_ADD_SAVE);
        }
        float cw = pill(c, x + pw + 10, y, WPW_BUTTON, S_CANCEL, false, false);
        act(c, (wpw_rect){x + pw + 10, y, cw, WPW_BUTTON}, WPW_ACT_ADD_CANCEL);
        y += WPW_BUTTON + 24;
    }

    /* The open menu, last, so that it lies on top. */
    float bottom = y;
    if (s->can_edit && opener.w > 0) {
        if (menu == WPW_MENU_ICON) {
            float cell = 44;
            wpw_rect box = menu_box(c, opener, x, x + w, 6 * cell + 16, 2 * cell + 16);
            for (int i = 0; i < 12; i++) {
                wpw_rect r = {box.x + 8 + (float)(i % 6) * cell + 3,
                              box.y + 8 + (float)(i / 6) * cell + 3, 38, 38};
                bool on = a->icon != NULL && strcmp(a->icon, ICONS[i]) == 0;
                fill(c, r, on ? WPW_C_RAISED : WPW_C_CARD, 19);
                stroke(c, r, on ? WPW_C_ACCENT : WPW_C_EDGE, 19, on ? 1.5f : 1.0f, false);
                icon(c, (wpw_rect){r.x + 10, r.y + 10, 18, 18}, ICONS[i],
                     on ? WPW_C_ACCENT : WPW_C_TEXT);
                wpw_hit *h = act(c, r, WPW_ACT_ADD_SET_ICON);
                if (h != NULL) {
                    h->in_menu = true;
                    h->arg = ICONS[i];
                }
            }
            bottom = box.y + box.h + 12 > bottom ? box.y + box.h + 12 : bottom;
        } else if (menu == WPW_MENU_PART) {
            wpw_rect box = menu_box(c, opener, x, x + w, 200, 5 * 36 + 12);
            float oy = box.y + 6;
            menu_option(c, box, &oy, S_TODO, !a->on_day, WPW_ACT_ADD_PUT_ON_TODO);
            for (int p = 0; p < WP_PART_COUNT; p++) {
                wpw_hit *h = menu_option(c, box, &oy, S_PARTS[p], a->on_day && a->part == p,
                                         WPW_ACT_ADD_PUT_ON_DAY);
                if (h != NULL) {
                    h->action.day = base;
                    h->action.n = p;
                }
            }
            bottom = box.y + box.h + 12 > bottom ? box.y + box.h + 12 : bottom;
        } else if (menu == WPW_MENU_DATE) {
            float mb = date_menu(c, opener, x, x + w, base, a->on_day ? a->part : -1, true) + 12;
            bottom = mb > bottom ? mb : bottom;
        } else if (menu == WPW_MENU_PRIO) {
            wpw_rect box = menu_box(c, opener, x, x + w, 200, 4 * 36 + 12);
            float oy = box.y + 6;
            for (int p = 3; p >= 0; p--) {
                wpw_hit *h =
                    menu_option(c, box, &oy, S_PRIOS[p], a->prio == p, WPW_ACT_ADD_SET_PRIORITY);
                if (h != NULL) {
                    h->action.n = p;
                }
            }
            bottom = box.y + box.h + 12 > bottom ? box.y + box.h + 12 : bottom;
        }
    }
    return bottom;
}

/* ---- The Month view (10.9) ---------------------------------------------- */

/* The month's grid (Monday first): each place a day with its number and
   chips, "+N more" when they do not fit; a tap on a place shows the day,
   on a chip its task; a chip drags to another day (its own part) or to
   the To-do list, a To-do card onto a day (Anytime). */
static float month_view(ctx *c, wpw_rect col)
{
    static const char *const heads[7] = WP_MONTH_HEADINGS;
    const wp_screen *s = c->s;
    float cw = col.w / 7.0f;
    float y = col.y;
    for (int i = 0; i < 7; i++) {
        text(c, (wpw_rect){col.x + (float)i * cw, y, cw, 20}, heads[i], WPW_F_CAPS, WPW_C_MUTED,
             WPW_TEXT_CENTER | WPW_TEXT_UPPER);
    }
    y += 28;
    size_t rows = s->month_day_count / 7;
    if (rows == 0) {
        return y;
    }
    float avail = c->l->view_height - 60;
    float ch = avail / (float)rows;
    ch = ch < 104 ? 104 : ch;
    const float chip_h = 22;
    for (size_t i = 0; i < s->month_day_count; i++) {
        const wp_month_day *d = &s->month_days[i];
        wpw_rect r = {col.x + (float)(i % 7) * cw + 2, y + (float)(i / 7) * ch + 2, cw - 4, ch - 4};
        if (d->day.text[0] == '\0') {
            continue; /* before 1970-01-01 or after 9999-12-31: nothing */
        }
        fill(c, r, d->in_month ? WPW_C_CARD : WPW_C_BG, 12);
        stroke(c, r, d->today ? WPW_C_ACCENT : WPW_C_EDGE, 12, d->today ? 1.5f : 1.0f, false);
        wpw_hit *dh = act(c, r, WPW_ACT_SHOW_DAY);
        if (dh != NULL) {
            dh->action.day = d->day;
        }
        wpw_rect nr = {r.x + 6, r.y + 6, 26, 22};
        if (d->today) {
            fill(c, nr, WPW_C_ACCENT, 11);
        }
        text(c, nr, d->number, WPW_F_TINY_BOLD,
             d->today      ? WPW_C_ONACC
             : d->in_month ? WPW_C_TEXT
                           : WPW_C_MUTED,
             WPW_TEXT_CENTER);
        float cy = r.y + 32;
        size_t fit = (size_t)((r.h - 36) / (chip_h + 2));
        size_t shown = d->chip_count <= fit ? d->chip_count : fit > 0 ? fit - 1 : 0;
        for (size_t k = 0; k < shown; k++) {
            const wp_chip *chip = &d->chips[k];
            wpw_rect kr = {r.x + 4, cy, r.w - 8, chip_h};
            int f = wpw_icon_family(chip->icon);
            fill(c, kr, (wpw_colour)(WPW_C_T1B + 2 * (f - 1)), 8);
            icon(c, (wpw_rect){kr.x + 4, kr.y + 4, 14, 14}, chip->ticked ? "check" : chip->icon,
                 (wpw_colour)(WPW_C_T1F + 2 * (f - 1)));
            text(c, (wpw_rect){kr.x + 22, kr.y, kr.w - 26, chip_h}, chip->title, WPW_F_TINY,
                 chip->ticked ? WPW_C_MUTED : WPW_C_TEXT, chip->ticked ? WPW_TEXT_STRIKE : 0);
            act_id(c, kr, WPW_ACT_OPEN_TASK, chip->task);
            wpw_drag_source *src = add_source(c, kr, kr);
            if (src != NULL) {
                src->chip = true;
                src->id = chip->task;
                src->title = chip->title;
                src->icon = chip->icon;
                src->ticked = chip->ticked;
                src->day = d->day;
                src->part = chip->part;
            }
            cy += chip_h + 2;
        }
        if (shown < d->chip_count) {
            char more[32];
            snprintf(more, sizeof more, "+%zu more", d->chip_count - shown);
            text(c, (wpw_rect){r.x + 8, cy, r.w - 12, chip_h}, copy_text(c, more, strlen(more)),
                 WPW_F_TINY_BOLD, WPW_C_MUTED, 0);
        }
        wpw_drop *dp = add_drop(c, WPW_DROP_MONTH, r);
        if (dp != NULL) {
            dp->day = d->day;
        }
    }
    return y + (float)rows * ch;
}

static const char *month_title(ctx *c, const char *date)
{
    const char *sp = date != NULL ? strchr(date, ' ') : NULL;
    return sp != NULL ? copy_text(c, sp + 1, strlen(sp + 1)) : date != NULL ? date : S_VIEWS[0];
}

/* The bar over everything (Desktop.dc.html header): To-do, previous and
   next day, the title, Today; on the right the theme and Settings. */
/* The design's view switch: Day, 3 days, Agenda (the shell's own: the core
   gives the days, the shell chooses how to lay them out). */
/* Width of the view switch (Day, 3 days, Agenda). */
static float view_switch_w(ctx *c)
{
    float total = 8 + width(c, WPW_F_BODY, S_MONTH_VIEW) + 36;
    for (int i = 0; i < WPW_DAYS_COUNT; i++) {
        total += width(c, WPW_F_BODY, S_DAYS_VIEWS[i]) + 36;
    }
    return total;
}

/* The view switch with its right edge at `right`; returns its width. */
static float view_switch(ctx *c, float right, float y)
{
    /* Day, 3 days, Agenda (how the Day view lays out its days), then Month (10.9). */
    float ws[WPW_DAYS_COUNT + 1], total = view_switch_w(c);
    for (int i = 0; i <= WPW_DAYS_COUNT; i++) {
        ws[i] = width(c, WPW_F_BODY, i < WPW_DAYS_COUNT ? S_DAYS_VIEWS[i] : S_MONTH_VIEW) + 36;
    }
    float x = right - total;
    fill(c, (wpw_rect){x, y - 2, total, WPW_BUTTON + 4}, WPW_C_WELL, (WPW_BUTTON + 4) / 2.0f);
    float bx = x + 4;
    bool month = c->s->view == WP_VIEW_MONTH;
    for (int i = 0; i <= WPW_DAYS_COUNT; i++) {
        bool on = i == WPW_DAYS_COUNT ? month : !month && c->st->days_view == i;
        wpw_rect r = {bx, y + 2, ws[i], WPW_BUTTON - 4};
        if (on) {
            fill(c, r, WPW_C_CARD, r.h / 2);
        }
        text(c, r, i < WPW_DAYS_COUNT ? S_DAYS_VIEWS[i] : S_MONTH_VIEW,
             on ? WPW_F_BODY_BOLD : WPW_F_BODY, on ? WPW_C_TEXT : WPW_C_MUTED, WPW_TEXT_CENTER);
        if (i == WPW_DAYS_COUNT) {
            wpw_hit *h = act(c, r, WPW_ACT_SHOW_VIEW);
            if (h != NULL) {
                h->action.n = WP_VIEW_MONTH;
            }
        } else {
            wpw_hit *h = hit(c, WPW_HIT_DAYS, r);
            if (h != NULL) {
                h->delta = i;
            }
        }
        bx += ws[i];
    }
    return total;
}

static void square_button(ctx *c, wpw_rect r, const char *name, bool on)
{
    fill(c, r, on ? WPW_C_RAISED : WPW_C_CARD, WPW_BUTTON / 2.0f);
    stroke(c, r, on ? WPW_C_ACCENT : WPW_C_EDGE, WPW_BUTTON / 2.0f, 1.0f, false);
    icon(c, (wpw_rect){r.x + 11, r.y + 11, 18, 18}, name, on ? WPW_C_ACCENT : WPW_C_TEXT);
}

/*
 * The top bar, from x0 (right of a docked sidebar) to w; returns its
 * height.  As in the design while everything fits on one line: the
 * sidebar button, the day arrows, the month, Today; on the right the view
 * switch, the theme and Settings.  The design draws no narrower window,
 * so a narrow one (fit.h) keeps every control and moves the month and the
 * view switch to a second line under the buttons, with tighter gaps; the
 * month gives way (cut with an ellipsis) before any control does.
 */
/* The top bar needs two lines from x0 to w (see top_bar). */
static bool top_bar_two(ctx *c, float x0, float w)
{
    const wp_screen *s = c->s;
    if (s->view != WP_VIEW_DAY && s->view != WP_VIEW_MONTH) {
        return false;
    }
    const char *title = s->view == WP_VIEW_MONTH
                            ? (s->month_title != NULL ? s->month_title : S_MONTH_VIEW)
                            : month_title(c, s->day_count > 0 ? s->days[0].date : NULL);
    float need = WPW_PAD + WPW_BUTTON + 12 + 2 * WPW_BUTTON + 26 /* sidebar, arrows */
                 + width(c, WPW_F_TITLE, title) + 18             /* the month */
                 + width(c, WPW_F_BODY_BOLD, S_TODAY) + 32       /* Today */
                 + view_switch_w(c) + 12 + 3 * WPW_BUTTON + 20 + 12 +
                 WPW_PAD; /* right: add, theme, Settings */
    return need > w - x0;
}

static float top_bar(ctx *c, float x0, float w)
{
    const wp_screen *s = c->s;
    bool month = s->view == WP_VIEW_MONTH;
    bool day = s->view == WP_VIEW_DAY || month; /* the calendar's bar: arrows, Today, switch */
    bool settings = s->view == WP_VIEW_SETTINGS;
    const char *title = month ? (s->month_title != NULL ? s->month_title : S_MONTH_VIEW)
                        : day ? month_title(c, s->day_count > 0 ? s->days[0].date : NULL)
                              : S_VIEWS[s->view == WP_VIEW_TODO ? 1 : 2];
    float avail = w - x0;
    float tw = width(c, WPW_F_TITLE, title);
    float today_w = day ? width(c, WPW_F_BODY_BOLD, S_TODAY) + 32 : 0;
    float sw = day ? view_switch_w(c) : 0;
    bool two = top_bar_two(c, x0, w);
    float pad = two && avail < WPW_NARROW_W ? 12.0f : (float)WPW_PAD;
    float gap = pad < WPW_PAD ? 6.0f : 10.0f;
    float h = two ? (float)(WPW_TOPBAR_H + WPW_TOPBAR2_H) : (float)WPW_TOPBAR_H;
    line(c, x0, h, avail, 0, WPW_C_EDGE);
    float by = (WPW_TOPBAR_H - WPW_BUTTON) / 2.0f;
    float x = x0 + pad;

    /* Right: Settings, the theme (light and dark swap). */
    float rx = w - pad - WPW_BUTTON;
    wpw_rect gr = {rx, by, WPW_BUTTON, WPW_BUTTON};
    square_button(c, gr, "sliders", settings);
    wpw_hit *gh = act(c, gr, WPW_ACT_SHOW_VIEW);
    if (gh != NULL) {
        gh->action.n = settings ? WP_VIEW_DAY : WP_VIEW_SETTINGS;
    }
    rx -= WPW_BUTTON + gap;
    wpw_rect mr = {rx, by, WPW_BUTTON, WPW_BUTTON};
    square_button(c, mr, c->st->dark ? "moon" : "sun", false);
    hit(c, WPW_HIT_THEME, mr);
    rx -= 12;
    /* "Add task" (3.12, 10.2): the add sheet, on the first day shown, today in the Month view
       (the core thread fills it in), the To-do list in the To-do view. */
    if (!settings && s->add == NULL) {
        rx -= WPW_BUTTON - 2;
        wpw_rect ar = {rx, by, WPW_BUTTON, WPW_BUTTON};
        fill(c, ar, WPW_C_ACCENT, WPW_BUTTON / 2.0f);
        icon(c, (wpw_rect){ar.x + 11, ar.y + 11, 18, 18}, "plus", WPW_C_ONACC);
        wpw_hit *add = act(c, ar, WPW_ACT_OPEN_ADD);
        if (add != NULL) {
            add->action.flag = s->view != WP_VIEW_TODO;
            if (s->view == WP_VIEW_DAY && s->day_count > 0) {
                add->action.day = s->days[0].day;
            }
            add->action.n = WP_PART_ANYTIME;
        }
        rx -= 12;
    }

    if (!day) {
        x += 4;
        float room = rx - x;
        text(c, (wpw_rect){x, by - 2, (tw < room ? tw : room) + 4, WPW_BUTTON + 4}, title,
             WPW_F_TITLE, WPW_C_TEXT, 0);
        return h;
    }

    /* Left: the sidebar button (the To-do list beside the day), the days. */
    wpw_rect sr = {x, by, WPW_BUTTON, WPW_BUTTON};
    square_button(c, sr, "side", false);
    hit(c, WPW_HIT_SIDEBAR, sr);
    x += WPW_BUTTON + gap + 2;
    round_button(c, x, by, "left", month ? WPW_ACT_PREVIOUS_MONTH : WPW_ACT_PREVIOUS_DAY);
    x += WPW_BUTTON + gap;
    round_button(c, x, by, "right", month ? WPW_ACT_NEXT_MONTH : WPW_ACT_NEXT_DAY);
    x += WPW_BUTTON + gap + 6;
    wpw_action_kind today = month ? WPW_ACT_THIS_MONTH : WPW_ACT_TODAY;

    if (!two) {
        view_switch(c, rx, by);
        rx -= sw + 12;
        float room = rx - x - 18 - today_w;
        float t = tw < room ? tw : room > 60 ? room : 60;
        text(c, (wpw_rect){x, by - 2, t + 4, WPW_BUTTON + 4}, title, WPW_F_TITLE, WPW_C_TEXT, 0);
        x += t + 18;
        pill(c, x, by, WPW_BUTTON, S_TODAY, false, false);
        act(c, (wpw_rect){x, by, today_w, WPW_BUTTON}, today);
        return h;
    }

    /* Two lines: Today with the buttons; the month and the view switch
       under them (the switch on the right, the month cut if need be). */
    pill(c, x, by, WPW_BUTTON, S_TODAY, false, false);
    act(c, (wpw_rect){x, by, today_w, WPW_BUTTON}, today);
    float y2 = WPW_TOPBAR_H - 6 + (WPW_TOPBAR2_H - WPW_BUTTON) / 2.0f;
    float sx = w - pad;
    float room = sx - sw - 12 - (x0 + pad);
    /* The second line draws the month smaller; when even that does not
       fit, the month's short name ("Dec 2026") before any ellipsis. */
    tw = width(c, WPW_F_HEADING, title);
    if (tw > room) {
        const char *sp = strchr(title, ' ');
        if (sp != NULL && sp - title > 3) {
            char shortm[32];
            snprintf(shortm, sizeof shortm, "%.3s%s", title, sp);
            const char *st = copy_text(c, shortm, strlen(shortm));
            float stw = width(c, WPW_F_HEADING, st);
            if (stw <= room) {
                title = st;
                tw = stw;
            }
        }
    }
    if (room < 80) {
        /* Not even the month beside the switch: the switch alone, left. */
        sx = x0 + pad + sw;
        room = 0;
    }
    view_switch(c, sx, y2);
    if (room > 0) {
        float t = tw < room ? tw : room;
        text(c, (wpw_rect){x0 + pad, y2 - 2, t + 4, WPW_BUTTON + 4}, title, WPW_F_HEADING,
             WPW_C_TEXT, 0);
    }
    return h;
}

/* The "Deleted <title> · Undo" offer (7.5) at the bottom of the main
   column.  The design draws none; as desktop task apps show it (Asana,
   Fibery, ClickUp on Mobbin): a card in the app's colours, the whole text,
   and Undo as a button of its own beside it. */
/* A toast centred at the bottom of the main column, its foot at `foot`:
   `head`, then `n` (0 to 2) buttons, the first one the accent's when
   `primary`.  The buttons' places go to `out`; returns the toast's top. */
static float toast_box(ctx *c, float x0, float w, float foot, const char *head,
                       const char *const *controls, size_t n, bool primary, wpw_rect *out)
{
    const float pad = 18, bh = 34, th = 56, gap = 8;
    float cw[2] = {0, 0}, all = 0;
    for (size_t i = 0; i < n; i++) {
        cw[i] = width(c, WPW_F_BODY_BOLD, controls[i]) + 32.0f;
        all += (i == 0 ? 16 : gap) + cw[i];
    }
    float hw = width(c, WPW_F_BODY, head);
    float room = w - 48 - 2 * pad - all;
    if (room > 520) {
        room = 520;
    }
    if (hw > room) {
        hw = room > 0 ? room : 0;
    }
    float tw = pad + hw + all + pad - (n > 0 ? 6 : 0);
    float x = x0 + (w - tw) / 2;
    float y = foot - th;
    wpw_rect box = {x, y, tw, th};
    fill(c, (wpw_rect){x, y + 2, tw, th}, WPW_C_EDGE, 14); /* a soft edge below, as a shadow */
    fill(c, box, WPW_C_CARD, 14);
    stroke(c, box, WPW_C_EDGE, 14, 1.0f, false);
    text(c, (wpw_rect){x + pad, y, hw + 2, th}, head, WPW_F_BODY, WPW_C_TEXT, 0);
    float bx = x + pad + hw + 10;
    for (size_t i = 0; i < n; i++) {
        pill(c, bx, y + (th - bh) / 2, bh, controls[i], false, primary && i == 0);
        out[i] = (wpw_rect){bx, y + (th - bh) / 2, cw[i], bh};
        bx += cw[i] + gap;
    }
    return y;
}

/* "Deleted ... · Undo" (7.5): the head, and the control as a button. */
static float toast(ctx *c, float x0, float w, float foot, const wp_undo_offer *u)
{
    const char *sep = strstr(u->text, WP_TEXT_SEPARATOR);
    const char *head = sep != NULL ? copy_text(c, u->text, (size_t)(sep - u->text)) : u->text;
    const char *control = sep != NULL ? sep + strlen(WP_TEXT_SEPARATOR) : NULL;
    wpw_rect b;
    float top = toast_box(c, x0, w, foot, head, &control, control != NULL ? 1 : 0, false, &b);
    if (control != NULL && c->s->can_edit) {
        wpw_hit *hh = act(c, b, WPW_ACT_UNDO);
        if (hh != NULL) {
            hh->action.id = u->task;
            hh->action.undo_field = u->field;
            hh->action.stamp = u->stamp;
        }
    }
    return top;
}

/* A newer build is downloaded (updater.c): the shell's own toast. */
static void update_toast(ctx *c, float x0, float w, float foot)
{
    static const char *const controls[2] = {"Restart", "Later"};
    wpw_rect b[2];
    toast_box(c, x0, w, foot, "A new version of Waypoint is ready", controls, 2, true, b);
    hit(c, WPW_HIT_RESTART, b[0]);
    hit(c, WPW_HIT_LATER, b[1]);
}

void wpw_layout_init(wpw_layout *l)
{
    memset(l, 0, sizeof *l);
}

static void clear(wpw_layout *l)
{
    for (size_t i = 0; i < l->text_count; i++) {
        free(l->texts[i]);
    }
    l->text_count = 0;
    l->op_count = 0;
    l->hit_count = 0;
    l->band_count = 0;
    l->source_count = 0;
    l->drop_count = 0;
    l->base_ops = 0;
    l->drop_ok = false;
    l->drag_lost = false;
    l->failed = false;
}

void wpw_layout_free(wpw_layout *l)
{
    if (l == NULL) {
        return;
    }
    clear(l);
    free(l->ops);
    free(l->hits);
    free(l->texts);
    free(l->sources);
    free(l->drops);
    free(l->bands);
    memset(l, 0, sizeof *l);
}

void wpw_layout_build(wpw_layout *l, const wp_screen *s, const wpw_ui_state *st, float w, float h,
                      const wpw_measure *m)
{
    clear(l);
    ctx c = {l, s, st, m, {0, 0, w, h}, false, 0, 0};
    fill(&c, (wpw_rect){0, 0, w, h}, WPW_C_BG, 0);
    l->pane = (wpw_rect){0, 0, 0, 0};
    l->sidebar = (wpw_rect){0, 0, 0, 0};
    l->sidebar_docked = false;
    l->side_height = 0;
    l->pane_height = 0;
    if (s == NULL) {
        l->base_ops = l->op_count;
        return;
    }
    bool day = s->view == WP_VIEW_DAY;
    bool month = s->view == WP_VIEW_MONTH; /* 10.9: the To-do list beside it, as the Day's */
    float top = (float)WPW_TOPBAR_H + (s->banner != NULL ? 30.0f : 0.0f);
    wpw_fit_want want = {
        .w = w,
        .h = h,
        .sidebar = (day || month) && st->sidebar,
        .drawer = (day || month) && st->drawer,
        .pane = s->task != NULL || s->add != NULL || (s->panel_open && s->offer_count > 0),
        .days = day && st->days_view == WPW_DAYS_THREE ? 3 : 1,
    };
    wpw_fit f = wpw_fit_compute(&want, top);
    /* A narrow top bar takes a second line (top_bar): lay out below it. */
    float bar = WPW_TOPBAR_H;
    if (top_bar_two(&c, f.sidebar_mode == WPW_SIDE_DOCKED ? f.sidebar.w : 0, w)) {
        bar += WPW_TOPBAR2_H;
        top += WPW_TOPBAR2_H;
        f = wpw_fit_compute(&want, top);
    }
    /* Docked, the sidebar runs the window's height, beside the top bar. */
    float x0 = 0;
    if (f.sidebar_mode == WPW_SIDE_DOCKED) {
        f.sidebar.y = 0;
        f.sidebar.h = h;
        x0 = f.sidebar.w;
        l->sidebar_docked = true;
    }
    wpw_rect mainr = {f.main.x, top, f.main.w, h - top};

    top_bar(&c, x0, w);
    if (s->banner != NULL) {
        fill(&c, (wpw_rect){x0, bar, w - x0, 30}, WPW_C_WARN, 0);
        text(&c, (wpw_rect){x0 + WPW_PAD, bar, w - x0 - 2 * WPW_PAD, 30}, s->banner,
             WPW_F_BODY_BOLD, WPW_C_ONACC, 0);
    }

    /* Main column, scrolled. */
    l->view_height = mainr.h;
    clip(&c, mainr);
    float y0 = top + 16 - st->scroll;
    float y;
    if (day) {
        y = y0;
        wpw_rect col = {f.col_x, y, f.col_w, 0};
        if (st->days_view == WPW_DAYS_AGENDA) {
            col = (wpw_rect){mainr.x + WPW_PAD, y, mainr.w - 2 * WPW_PAD, 0};
        }
        y = days_view(&c, col, f.days);
    } else if (month) {
        y = month_view(&c, (wpw_rect){mainr.x + WPW_PAD, y0, mainr.w - 2 * WPW_PAD, 0});
    } else {
        float cw = mainr.w - 2 * WPW_PAD;
        cw = cw > WPW_DAY_MAX_W ? WPW_DAY_MAX_W : cw;
        float cx = mainr.x + (mainr.w - cw) / 2;
        y = y0;
        y = s->view == WP_VIEW_TODO ? todo_list(&c, cx, y, cw) : settings_view(&c, cx, y, cw);
        if (s->view == WP_VIEW_TODO) {
            y = suggested(&c, cx, y + 8, cw);   /* 4.5: under the list (Todo.dc.html) */
            add_drop(&c, WPW_DROP_TODO, mainr); /* a card moves by hand in its group (3.6) */
        }
    }
    l->content_height = y - y0 + 80; /* room for the Undo line at the bottom */
    unclip(&c, w, h);

    /* The To-do sidebar: docked on the left, or a drawer over the main
       column. */
    if (f.sidebar_mode != WPW_SIDE_HIDDEN) {
        l->sidebar = f.sidebar;
        fill(&c, f.sidebar, WPW_C_BG, 0);
        line(&c, f.sidebar.x + f.sidebar.w, f.sidebar.y, 0, f.sidebar.h, WPW_C_EDGE);
        clip(&c, f.sidebar);
        float sy0 = f.sidebar.y + 20 - st->side_scroll;
        c.sidebar_bottom = f.sidebar.y + f.sidebar.h - st->side_scroll;
        float sy = todo_sidebar(&c, f.sidebar.x + 18, sy0, f.sidebar.w - 36);
        /* The whole sidebar takes a card dragged to the To-do list (3.6);
           drawn after the main column, so a drawer's drop lies on top. */
        add_drop(&c, WPW_DROP_TODO, f.sidebar);
        l->side_height = sy - sy0 + 20;
        unclip(&c, w, h);
    }

    if (f.pane_mode != WPW_SIDE_HIDDEN) {
        l->pane = f.pane;
        fill(&c, l->pane, WPW_C_BG, 0);
        line(&c, l->pane.x, l->pane.y, 0, l->pane.h, WPW_C_EDGE);
        clip(&c, l->pane);
        c.in_pane = true;
        float py0 = l->pane.y + 22 - st->pane_scroll;
        float px = l->pane.x + 24;
        float pw = l->pane.w - 48;
        float py = s->add != NULL    ? add_pane(&c, px, py0, pw)
                   : s->task != NULL ? task_pane(&c, px, py0, pw)
                                     : panel_pane(&c, px, py0, pw);
        l->pane_height = py - py0 + 22;
        c.in_pane = false;
        unclip(&c, w, h);
    }

    float foot = h - 24;
    if (s->delete_undo.text != NULL) {
        foot = toast(&c, mainr.x, mainr.w, foot, &s->delete_undo) - 12;
    }
    if (st->update_ready) {
        update_toast(&c, mainr.x, mainr.w, foot);
    }
    l->base_ops = l->op_count;
    wpw_drag_overlay(l, &st->drag);
}

int wpw_layout_band(const wpw_layout *l, float x, float y)
{
    for (size_t i = 0; i < l->band_count; i++) {
        const wpw_rect r = l->bands[i];
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) {
            return (int)i;
        }
    }
    return -1;
}

const wpw_hit *wpw_layout_hit(const wpw_layout *l, float x, float y)
{
    for (size_t i = l->hit_count; i > 0; i--) {
        const wpw_hit *h = &l->hits[i - 1];
        if (x >= h->r.x && x < h->r.x + h->r.w && y >= h->r.y && y < h->r.y + h->r.h) {
            return h;
        }
    }
    return NULL;
}

bool wpw_layout_todo_at(const wpw_layout *l, float x, float y, wp_id *task)
{
    for (size_t i = l->source_count; i-- > 0;) {
        const wpw_drag_source *d = &l->sources[i];
        if (!d->step && d->on_todo && x >= d->r.x && x < d->r.x + d->r.w && y >= d->r.y &&
            y < d->r.y + d->r.h) {
            *task = d->id;
            return true;
        }
    }
    return false;
}

/* ---- Days and times ------------------------------------------------------ */

static long days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    long yoe = y - era * 400;
    long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static void civil_from_days(long z, int *y, int *m, int *d)
{
    z += 719468;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    long doe = z - era * 146097;
    long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yoe + era * 400 + (*m <= 2));
}

static int digits(const char *s, int n)
{
    int v = 0;
    for (int i = 0; i < n; i++) {
        if (!isdigit((unsigned char)s[i])) {
            return -1;
        }
        v = v * 10 + (s[i] - '0');
    }
    return v;
}

static bool day_parts(wp_day day, int *y, int *m, int *d)
{
    const char *t = day.text;
    if (strlen(t) != 10 || t[4] != '-' || t[7] != '-') {
        return false;
    }
    *y = digits(t, 4);
    *m = digits(t + 5, 2);
    *d = digits(t + 8, 2);
    return *y >= 1970 && *y <= 9999 && *m >= 1 && *m <= 12 && *d >= 1 && *d <= 31;
}

bool wpw_day_add(wp_day day, int delta, wp_day *out)
{
    int y, m, d;
    if (!day_parts(day, &y, &m, &d)) {
        return false;
    }
    long z = days_from_civil(y, m, d) + delta;
    long lo = days_from_civil(1970, 1, 1), hi = days_from_civil(9999, 12, 31);
    z = z < lo ? lo : z > hi ? hi : z;
    civil_from_days(z, &y, &m, &d);
    snprintf(out->text, sizeof out->text, "%04d-%02d-%02d", y, m, d);
    return true;
}

bool wpw_parse_time(const char *text, int *minutes)
{
    if (text == NULL) {
        return false;
    }
    while (*text == ' ') {
        text++;
    }
    const char *colon = strchr(text, ':');
    if (colon == NULL) {
        return false;
    }
    int hl = (int)(colon - text);
    if (hl < 1 || hl > 2) {
        return false;
    }
    /* Two minute digits, tested before anything past them is read (MEM-3). */
    if (colon[1] == '\0' || colon[2] == '\0') {
        return false;
    }
    int h = digits(text, hl);
    int m = digits(colon + 1, 2);
    const char *end = colon + 3;
    while (*end == ' ') {
        end++;
    }
    if (h < 0 || h > 23 || m < 0 || m > 59 || *end != '\0') {
        return false;
    }
    *minutes = h * 60 + m;
    return true;
}
