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
static const char *const S_ADD_TODO = "Add it to your list";
static const char *const S_ADD_STEP = "Add a step";
static const char *const S_BUDGETS = "Minutes per day";
static const char *const S_WEEKDAYS[7] = {"Monday", "Tuesday",  "Wednesday", "Thursday",
                                          "Friday", "Saturday", "Sunday"};
static const char *const S_FOLDER = "Folder";
static const char *const S_CHANGE = "Change";
static const char *const S_LENGTH = "Length in minutes";
static const char *const S_PRIORITY = "Priority";
static const char *const S_PRIOS[4] = {"No priority", "Low", "Medium", "High"};
static const char *const S_ICON = "Icon";
static const char *const S_START = "Start time";
static const char *const S_CLEAR = "Clear";
static const char *const S_PUT = "Put it on";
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

static wpw_colour text_colour(wp_colour colour)
{
    return colour == WP_COLOUR_AMBER  ? WPW_C_WARN
           : colour == WP_COLOUR_GREY ? WPW_C_LINE
                                      : WPW_C_MUTED;
}

/* The texts of a card in one line, joined by the separator (10.7).  A
   tappable note opens it (8.5). */
static void texts_line(ctx *c, float x, float y, float w, const wp_card *k, bool in_task_view)
{
    float at = x;
    bool first = true;
    if (k->priority != NULL) {
        float pw = width(c, WPW_F_SMALL, k->priority);
        text(c, (wpw_rect){at, y, w, 18}, k->priority, WPW_F_SMALL, WPW_C_TEXT, 0);
        at += pw;
        first = false;
    }
    for (size_t i = 0; i < k->text_count && i < 4 && at < x + w; i++) {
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
            wpw_hit *h = act(c, r, WPW_ACT_OPEN_NOTE);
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

/* A card (10.7) at (x, y), `w` wide; returns its height.  The whole card
   opens the task view; the tick (`ticks`) and the tappable note are controls of
   their own, so their hits come after (on top). */
static float card(ctx *c, float x, float y, float w, const wp_card *k, bool open, bool ticks)
{
    float tw = w - 10 - WPW_ICON_DOT - 10 - (ticks ? 40 : 12);
    tw = tw > 0 ? tw : 0;
    float th = height(c, WPW_F_BODY_BOLD, k->title, tw);
    bool sub = k->priority != NULL || k->text_count > 0;
    float h = 8 + th + (sub ? 18 : 0) + 8;
    if (h < 50) {
        h = 50;
    }
    if (open) {
        fill(c, (wpw_rect){x, y, w, h}, WPW_C_RAISED, 0);
    }
    act_id(c, (wpw_rect){x, y, w, h}, WPW_ACT_OPEN_TASK, k->task);
    icon_dot(c, x + 10, y + (h - WPW_ICON_DOT) / 2, k->icon, k->ticked);
    float tx = x + 10 + WPW_ICON_DOT + 10;
    float ty = y + (h - th - (sub ? 18 : 0)) / 2;
    text(c, (wpw_rect){tx, ty, tw, th}, k->title, WPW_F_BODY_BOLD,
         k->ticked ? WPW_C_MUTED : WPW_C_TEXT, WPW_TEXT_WRAP | (k->ticked ? WPW_TEXT_STRIKE : 0));
    if (sub) {
        texts_line(c, tx, ty + th, tw, k, false);
    }
    if (ticks) {
        tick(c, x + w - 40, y + (h - 36) / 2, k->ticked, k->task, false);
    }
    if (k->length_undo.text != NULL) {
        h += undo_line(c, tx, y + h - 6, tw, &k->length_undo, WPW_C_MUTED);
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
   (1, or 3 for 3 days and Agenda), first the Day view's day. */
typedef struct day_col {
    int index; /* on the screen: its fields are index * 4 + part */
    const wp_shown_day *d;
} day_col;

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

/* A part of a day (Desktop.dc.html): a band with its mark, name and
   count, its cards, "Nothing planned" when it has none, and (`add`) the
   quiet row that adds a task (3.2).  The design's Agenda has no such row. */
static float part_box(ctx *c, float x, float y, float w, const day_col *d, int p, bool add)
{
    static const wpw_colour bands[WP_PART_COUNT] = {WPW_C_PA, WPW_C_PM, WPW_C_PF, WPW_C_PE};
    static const char *const marks[WP_PART_COUNT] = {"clock", "sunrise", "sun", "moon"};
    const wp_part *part = &d->d->parts[p];
    float top = y;
    size_t bg = fill(c, (wpw_rect){x, y, w, 0}, WPW_C_CARD, WPW_RADIUS);
    fill(c, (wpw_rect){x, y, w, WPW_PART_HEAD_H}, bands[p], WPW_RADIUS);
    fill(c, (wpw_rect){x, y + WPW_PART_HEAD_H / 2.0f, w, WPW_PART_HEAD_H / 2.0f}, bands[p], 0);
    icon(c, (wpw_rect){x + 12, y + 7, 16, 16}, marks[p], WPW_C_TEXT);
    char head[64];
    snprintf(head, sizeof head, "%s (%zu)", part->heading != NULL ? part->heading : "",
             part->card_count);
    text(c, (wpw_rect){x + 36, y + 5, w - 48, 20}, copy_text(c, head, strlen(head)), WPW_F_CAPS,
         WPW_C_TEXT, WPW_TEXT_UPPER);
    y += WPW_PART_HEAD_H;
    for (size_t i = 0; i < part->card_count; i++) {
        line(c, x, y, w, 0, WPW_C_EDGE);
        float ch = card(c, x, y, w, &part->cards[i], is_open(c, &part->cards[i]), true);
        drag_card(c, (wpw_rect){x, y, w, ch}, &part->cards[i], false, d->d->day, p);
        y += ch;
    }
    if (part->card_count == 0) {
        line(c, x, y, w, 0, WPW_C_EDGE);
        text(c, (wpw_rect){x, y + 12, w, 20}, S_NOTHING, WPW_F_SMALL, WPW_C_MUTED, WPW_TEXT_CENTER);
        y += 44;
    }
    if (add) {
        line(c, x, y, w, 0, WPW_C_EDGE);
        wp_field f = {WP_FIELD_CREATE_TASK, {{0}}, d->index * WP_PART_COUNT + p};
        quiet_field(c, (wpw_rect){x, y + 1, w, 38}, f, part->create, S_ADD_TASK);
        y += 40;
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
    static const char *const names[] = {"High", "Medium", "Low", "No priority", "Done"};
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
    if (!c->s->can_edit || !c->st->hovering || !same_id(c->st->hover, k->task) ||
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

/* The To-do list (4.1): the field that adds to it, then its groups.  Each
   card has its tick; the card under the mouse also "Today" and delete,
   so a task is handled from the list without opening it. */
static float todo_list(ctx *c, float x, float y, float w)
{
    const wp_screen *s = c->s;
    wp_field f = {WP_FIELD_CREATE_TODO, {{0}}, 0};
    field(c, (wpw_rect){x, y, w, 44}, f, s->create_todo, S_ADD_TODO, WPW_F_BODY, true, false);
    y += 44 + 14;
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
        y += 24 + 6;
        for (size_t i = 0; !folded && i < grp->card_count; i++) {
            size_t bg = fill(c, (wpw_rect){x, y, w, 0}, WPW_C_CARD, WPW_RADIUS);
            /* The group's heading already names the priority, so the
               card leaves it out (Desktop.dc.html: "1 h", not "High · 1 h"). */
            wp_card k = grp->cards[i];
            if (grp->heading != NULL) {
                k.priority = NULL;
            }
            float h = card(c, x, y, w, &k, is_open(c, &grp->cards[i]), true);
            todo_quick(c, x, y, w, h, &grp->cards[i]);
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
    return todo_list(c, x, y, w);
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
    return y;
}

/* ---- The right-hand pane: task view (10.7) or panel (5.3) -------------- */

static float label(ctx *c, float x, float y, float w, const char *s)
{
    text(c, (wpw_rect){x, y, w, 18}, s, WPW_F_SMALL, WPW_C_MUTED, 0);
    return 22;
}

static void close_button(ctx *c, float x, float y, wpw_action_kind kind, const wp_id *id)
{
    wpw_rect r = {x, y, 36, 36};
    icon(c, (wpw_rect){x + 9, y + 9, 18, 18}, "x", WPW_C_MUTED);
    wpw_hit *h = act(c, r, kind);
    if (h != NULL && id != NULL) {
        h->action.id = *id;
    }
}

static float task_pane(ctx *c, float x, float y, float w)
{
    const wp_screen *s = c->s;
    const wp_card *k = s->task;
    bool edit = s->can_edit;
    close_button(c, x + w - 36, y - 6, WPW_ACT_CLOSE_TASK, &k->task);

    wp_field title = {WP_FIELD_TITLE, k->task, 0};
    field(c, (wpw_rect){x, y, w - 44, 44}, title, s->task_title, NULL, WPW_F_HEADING, false, false);
    y += 52;
    texts_line(c, x, y, w, k, true);
    y += 26;

    /* Done (3.4): the card's tick control, with its name. */
    tick(c, x - 9, y - 4, k->ticked, k->task, false);
    text(c, (wpw_rect){x + 30, y + 4, w - 30, 20}, S_DONE, WPW_F_BODY, WPW_C_TEXT, 0);
    y += 40;

    y += label(c, x, y, w, S_LENGTH);
    wp_field len = {WP_FIELD_LENGTH, k->task, 0};
    field(c, (wpw_rect){x, y, 120, WPW_FIELD_H}, len, s->task_length, NULL, WPW_F_BODY, false,
          true);
    y += WPW_FIELD_H + 4;
    if (k->length_undo.text != NULL) {
        y += undo_line(c, x, y, w, &k->length_undo, WPW_C_MUTED);
    }
    y += 12;

    y += label(c, x, y, w, S_PRIORITY);
    float px = x;
    for (int p = 0; p < 4; p++) {
        const char *name = S_PRIOS[p];
        bool on = k->priority != NULL ? strcmp(k->priority, name) == 0 : p == 0;
        float pw = width(c, WPW_F_SMALL, name) + 24;
        if (px + pw > x + w) {
            px = x;
            y += 40;
        }
        wpw_rect r = {px, y, pw, 32};
        fill(c, r, on ? WPW_C_RAISED : WPW_C_CARD, 16);
        stroke(c, r, on ? WPW_C_ACCENT : WPW_C_EDGE, 16, on ? 1.5f : 1.0f, false);
        text(c, r, name, WPW_F_SMALL, on ? WPW_C_ACCENT : WPW_C_TEXT, WPW_TEXT_CENTER);
        if (edit) {
            wpw_hit *h = act(c, r, WPW_ACT_SET_PRIORITY);
            if (h != NULL) {
                h->action.id = k->task;
                h->action.n = p;
            }
        }
        px += pw + 6;
    }
    y += 44;

    y += label(c, x, y, w, S_ICON);
    for (int i = 0; i < 12; i++) {
        float ix = x + (float)(i % 6) * 44;
        float iy = y + (float)(i / 6) * 44;
        bool on = k->icon != NULL && strcmp(k->icon, ICONS[i]) == 0;
        wpw_rect r = {ix, iy, 38, 38};
        fill(c, r, on ? WPW_C_RAISED : WPW_C_CARD, 19);
        stroke(c, r, on ? WPW_C_ACCENT : WPW_C_EDGE, 19, on ? 1.5f : 1.0f, false);
        icon(c, (wpw_rect){ix + 10, iy + 10, 18, 18}, ICONS[i], on ? WPW_C_ACCENT : WPW_C_TEXT);
        if (edit) {
            wpw_hit *h = act(c, r, WPW_ACT_SET_ICON);
            if (h != NULL) {
                h->action.id = k->task;
                h->arg = ICONS[i];
            }
        }
    }
    y += 2 * 44 + 8;

    if (s->task_has_start_control) {
        y += label(c, x, y, w, S_START);
        const char *now = "";
        if (s->task_start >= 0) {
            char buf[8];
            snprintf(buf, sizeof buf, "%02d:%02d", s->task_start / 60 % 100, s->task_start % 60);
            now = copy_text(c, buf, strlen(buf));
        }
        wpw_rect r = {x, y, 90, WPW_FIELD_H};
        fill(c, r, WPW_C_CARD, 10);
        stroke(c, r, WPW_C_EDGE, 10, 1.0f, false);
        text(c, (wpw_rect){x + 14, y, 70, WPW_FIELD_H}, now, WPW_F_BODY, WPW_C_TEXT, 0);
        wpw_hit *h = edit ? hit(c, WPW_HIT_START, r) : NULL;
        if (h != NULL) {
            h->action.id = k->task;
            h->content = now;
            h->enabled = true;
            h->font = WPW_F_BODY;
        }
        if (s->task_start >= 0) {
            float cw = pill(c, x + 100, y, WPW_FIELD_H, S_CLEAR, false, false);
            if (edit) {
                act_id(c, (wpw_rect){x + 100, y, cw, WPW_FIELD_H}, WPW_ACT_CLEAR_START, k->task);
            }
        }
        y += WPW_FIELD_H + 16;
    }

    /* 3.6: "To-do", and a chosen day and part. */
    y += label(c, x, y, w, S_PUT);
    float tw = pill(c, x, y, 36, S_TODO, false, false);
    if (edit) {
        act_id(c, (wpw_rect){x, y, tw, 36}, WPW_ACT_PUT_ON_TODO, k->task);
    }
    wp_day target;
    if (wpw_day_add(c->st->last_day, c->st->target_delta, &target)) {
        float dx = x + tw + 12;
        wpw_rect prev = {dx, y, 36, 36};
        icon(c, (wpw_rect){dx + 9, y + 9, 18, 18}, "left", WPW_C_TEXT);
        wpw_hit *h = hit(c, WPW_HIT_TARGET_DAY, prev);
        if (h != NULL) {
            h->delta = -1;
        }
        const char *day = copy_text(c, target.text, strlen(target.text));
        float dw = width(c, WPW_F_BODY_BOLD, day) + 8;
        text(c, (wpw_rect){dx + 36, y, dw, 36}, day, WPW_F_BODY_BOLD, WPW_C_TEXT, WPW_TEXT_CENTER);
        wpw_rect next = {dx + 36 + dw, y, 36, 36};
        icon(c, (wpw_rect){next.x + 9, y + 9, 18, 18}, "right", WPW_C_TEXT);
        h = hit(c, WPW_HIT_TARGET_DAY, next);
        if (h != NULL) {
            h->delta = 1;
        }
        y += 42;
        float bx = x;
        for (int p = 0; p < WP_PART_COUNT; p++) {
            float bw = width(c, WPW_F_SMALL, S_PARTS[p]) + 24;
            if (bx + bw > x + w) {
                bx = x;
                y += 38;
            }
            wpw_rect r = {bx, y, bw, 32};
            fill(c, r, WPW_C_CARD, 16);
            stroke(c, r, WPW_C_EDGE, 16, 1.0f, false);
            text(c, r, S_PARTS[p], WPW_F_SMALL, WPW_C_TEXT, WPW_TEXT_CENTER);
            if (edit) {
                wpw_hit *ph = act(c, r, WPW_ACT_PUT_ON_DAY);
                if (ph != NULL) {
                    ph->action.id = k->task;
                    ph->action.day = target;
                    ph->action.n = p;
                }
            }
            bx += bw + 6;
        }
        y += 32;
    }
    y += 20;

    y += label(c, x, y, w, S_STEPS);
    /* 3.8: with two steps or more, a grip beside each moves it. */
    bool grips = edit && s->step_count > 1;
    float steps_top = y;
    for (size_t i = 0; i < s->step_count; i++) {
        const wp_step *st = &s->steps[i];
        tick(c, x - 9, y + 2, st->ticked, st->step, true);
        wp_field f = {WP_FIELD_STEP_TITLE, st->step, 0};
        float gw = grips ? 28.0f : 0.0f;
        field(c, (wpw_rect){x + 30, y, w - 30 - 40 - gw, WPW_FIELD_H}, f, st->title, NULL,
              WPW_F_BODY, false, false);
        if (grips) {
            wpw_rect g = {x + w - 40 - gw, y, gw, WPW_FIELD_H};
            icon(c, (wpw_rect){g.x + 4, y + (WPW_FIELD_H - 20) / 2.0f, 20, 20}, "grip", WPW_C_LINE);
            wpw_drag_source *d = add_source(c, g, (wpw_rect){x, y, w, WPW_FIELD_H});
            if (d != NULL) {
                d->step = true;
                d->id = st->step;
                d->title = st->title.content;
                d->ticked = st->ticked;
            }
        }
        if (edit) {
            close_button(c, x + w - 36, y + 2, WPW_ACT_DELETE_STEP, &st->step);
        }
        y += WPW_FIELD_H + 6;
    }
    if (grips) {
        add_drop(c, WPW_DROP_STEPS, (wpw_rect){x - 12, steps_top - 12, w + 24, y - steps_top + 18});
    }
    wp_field add = {WP_FIELD_CREATE_STEP, k->task, 0};
    field(c, (wpw_rect){x, y, w, 40}, add, s->create_step, S_ADD_STEP, WPW_F_BODY, true, false);
    y += 40 + 24;

    if (edit) {
        float dw = width(c, WPW_F_BODY_BOLD, S_DELETE) + 32;
        wpw_rect r = {x, y, dw, WPW_BUTTON};
        stroke(c, r, WPW_C_WARN, WPW_BUTTON / 2.0f, 1.0f, false);
        text(c, r, S_DELETE, WPW_F_BODY_BOLD, WPW_C_WARN, WPW_TEXT_CENTER);
        act_id(c, r, WPW_ACT_DELETE_TASK, k->task);
        y += WPW_BUTTON;
    }
    return y + 24;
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

/* 8.5: the opened note, above the column. */
static float note_box(ctx *c, float x, float y, float w)
{
    const wp_screen *s = c->s;
    if (s->note_use == NULL) {
        return y;
    }
    size_t bg = fill(c, (wpw_rect){x, y, w, 60}, WPW_C_CARD, WPW_RADIUS);
    (void)bg;
    stroke(c, (wpw_rect){x, y, w, 60}, WPW_C_WARN, WPW_RADIUS, 1.0f, false);
    float bx = x + 12;
    float uw = pill(c, bx, y + 12, 36, s->note_use, false, true);
    if (s->can_edit) {
        wpw_hit *h = act(c, (wpw_rect){bx, y + 12, uw, 36}, WPW_ACT_USE_USUAL);
        if (h != NULL) {
            h->action.id = s->note_task;
            h->action.n = s->note_minutes;
        }
    }
    bx += uw + 8;
    if (s->note_keep != NULL) {
        float kw = pill(c, bx, y + 12, 36, s->note_keep, false, false);
        if (s->can_edit) {
            act_id(c, (wpw_rect){bx, y + 12, kw, 36}, WPW_ACT_KEEP_LENGTH, s->note_task);
        }
    }
    close_button(c, x + w - 44, y + 12, WPW_ACT_CLOSE_NOTE, &s->note_task);
    return y + 72;
}

/* ---- The window --------------------------------------------------------- */

/* "9 December 2026" -> "December 2026", the design's title (the day
   itself is in the day's head). */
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
    float total = 8;
    for (int i = 0; i < WPW_DAYS_COUNT; i++) {
        total += width(c, WPW_F_BODY, S_DAYS_VIEWS[i]) + 36;
    }
    return total;
}

/* The view switch with its right edge at `right`; returns its width. */
static float view_switch(ctx *c, float right, float y)
{
    float ws[WPW_DAYS_COUNT], total = view_switch_w(c);
    for (int i = 0; i < WPW_DAYS_COUNT; i++) {
        ws[i] = width(c, WPW_F_BODY, S_DAYS_VIEWS[i]) + 36;
    }
    float x = right - total;
    fill(c, (wpw_rect){x, y - 2, total, WPW_BUTTON + 4}, WPW_C_WELL, (WPW_BUTTON + 4) / 2.0f);
    float bx = x + 4;
    for (int i = 0; i < WPW_DAYS_COUNT; i++) {
        bool on = c->st->days_view == i;
        wpw_rect r = {bx, y + 2, ws[i], WPW_BUTTON - 4};
        if (on) {
            fill(c, r, WPW_C_CARD, r.h / 2);
        }
        text(c, r, S_DAYS_VIEWS[i], on ? WPW_F_BODY_BOLD : WPW_F_BODY,
             on ? WPW_C_TEXT : WPW_C_MUTED, WPW_TEXT_CENTER);
        wpw_hit *h = hit(c, WPW_HIT_DAYS, r);
        if (h != NULL) {
            h->delta = i;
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
    if (s->view != WP_VIEW_DAY) {
        return false;
    }
    const char *title = month_title(c, s->day_count > 0 ? s->days[0].date : NULL);
    float need = WPW_PAD + WPW_BUTTON + 12 + 2 * WPW_BUTTON + 26               /* sidebar, arrows */
                 + width(c, WPW_F_TITLE, title) + 18                           /* the month */
                 + width(c, WPW_F_BODY_BOLD, S_TODAY) + 32                     /* Today */
                 + view_switch_w(c) + 12 + 2 * WPW_BUTTON + 10 + 12 + WPW_PAD; /* right */
    return need > w - x0;
}

static float top_bar(ctx *c, float x0, float w)
{
    const wp_screen *s = c->s;
    bool day = s->view == WP_VIEW_DAY;
    bool settings = s->view == WP_VIEW_SETTINGS;
    const char *title = day ? month_title(c, s->day_count > 0 ? s->days[0].date : NULL)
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
    round_button(c, x, by, "left", WPW_ACT_PREVIOUS_DAY);
    x += WPW_BUTTON + gap;
    round_button(c, x, by, "right", WPW_ACT_NEXT_DAY);
    x += WPW_BUTTON + gap + 6;

    if (!two) {
        view_switch(c, rx, by);
        rx -= sw + 12;
        float room = rx - x - 18 - today_w;
        float t = tw < room ? tw : room > 60 ? room : 60;
        text(c, (wpw_rect){x, by - 2, t + 4, WPW_BUTTON + 4}, title, WPW_F_TITLE, WPW_C_TEXT, 0);
        x += t + 18;
        pill(c, x, by, WPW_BUTTON, S_TODAY, false, false);
        act(c, (wpw_rect){x, by, today_w, WPW_BUTTON}, WPW_ACT_TODAY);
        return h;
    }

    /* Two lines: Today with the buttons; the month and the view switch
       under them (the switch on the right, the month cut if need be). */
    pill(c, x, by, WPW_BUTTON, S_TODAY, false, false);
    act(c, (wpw_rect){x, by, today_w, WPW_BUTTON}, WPW_ACT_TODAY);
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

static void toast(ctx *c, float x0, float w, float h, const wp_undo_offer *u)
{
    float tw = width(c, WPW_F_TINY, u->text) + 40;
    if (tw > w - 40) {
        tw = w - 40;
    }
    float x = x0 + (w - tw) / 2;
    float y = h - 64;
    fill(c, (wpw_rect){x, y, tw, 40}, WPW_C_TEXT, 20);
    undo_line(c, x + 18, y + 8, tw - 36, u, WPW_C_BG);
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
    memset(l, 0, sizeof *l);
}

void wpw_layout_build(wpw_layout *l, const wp_screen *s, const wpw_ui_state *st, float w, float h,
                      const wpw_measure *m)
{
    clear(l);
    ctx c = {l, s, st, m, {0, 0, w, h}, false};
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
    float top = (float)WPW_TOPBAR_H + (s->banner != NULL ? 30.0f : 0.0f);
    wpw_fit_want want = {
        .w = w,
        .h = h,
        .sidebar = day && st->sidebar,
        .drawer = day && st->drawer,
        .pane = s->task != NULL || (s->panel_open && s->offer_count > 0),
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
        float nw = f.days > 1 || st->days_view == WPW_DAYS_AGENDA ? mainr.w - 2 * WPW_PAD : f.col_w;
        float nx = f.days > 1 || st->days_view == WPW_DAYS_AGENDA ? mainr.x + WPW_PAD : f.col_x;
        y = note_box(&c, nx, y0, nw);
        wpw_rect col = {f.col_x, y, f.col_w, 0};
        if (st->days_view == WPW_DAYS_AGENDA) {
            col = (wpw_rect){mainr.x + WPW_PAD, y, mainr.w - 2 * WPW_PAD, 0};
        }
        y = days_view(&c, col, f.days);
    } else {
        float cw = mainr.w - 2 * WPW_PAD;
        cw = cw > WPW_DAY_MAX_W ? WPW_DAY_MAX_W : cw;
        float cx = mainr.x + (mainr.w - cw) / 2;
        y = note_box(&c, cx, y0, cw);
        y = s->view == WP_VIEW_TODO ? todo_list(&c, cx, y, cw) : settings_view(&c, cx, y, cw);
        if (s->view == WP_VIEW_TODO) {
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
        float py = s->task != NULL ? task_pane(&c, px, py0, pw) : panel_pane(&c, px, py0, pw);
        l->pane_height = py - py0 + 22;
        c.in_pane = false;
        unclip(&c, w, h);
    }

    if (s->delete_undo.text != NULL) {
        toast(&c, mainr.x, mainr.w, h, &s->delete_undo);
    }
    l->base_ops = l->op_count;
    wpw_drag_overlay(l, &st->drag);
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

bool wpw_day_add(wp_day day, int delta, wp_day *out)
{
    const char *t = day.text;
    if (strlen(t) != 10 || t[4] != '-' || t[7] != '-') {
        return false;
    }
    int y = digits(t, 4), m = digits(t + 5, 2), d = digits(t + 8, 2);
    if (y < 1970 || m < 1 || m > 12 || d < 1 || d > 31) {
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
