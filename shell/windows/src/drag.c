/* Drag and drop on the desktop: see drag.h. */
#include "drag.h"

#include <stdlib.h>
#include <string.h>

static bool inside(wpw_rect r, float x, float y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static bool same_id(wp_id a, wp_id b)
{
    return strcmp(a.text, b.text) == 0;
}

/* The topmost source at (x, y), or NULL. */
static const wpw_drag_source *source_at(const wpw_layout *l, float x, float y)
{
    for (size_t i = l->source_count; i > 0; i--) {
        if (inside(l->sources[i - 1].r, x, y)) {
            return &l->sources[i - 1];
        }
    }
    return NULL;
}

static const wpw_drag_source *find_source(const wpw_layout *l, bool step, wp_id id)
{
    for (size_t i = 0; i < l->source_count; i++) {
        if (l->sources[i].step == step && same_id(l->sources[i].id, id)) {
            return &l->sources[i];
        }
    }
    return NULL;
}

bool wpw_drag_press(wpw_drag *d, const wpw_layout *l, float x, float y)
{
    memset(d, 0, sizeof *d);
    const wpw_drag_source *s = source_at(l, x, y);
    if (s == NULL) {
        return false;
    }
    /* A control on the source (the tick, a tappable note) is used as a
       click; only the card's own "open" area, or a step's grip, which
       has no hit, picks it up. */
    const wpw_hit *h = wpw_layout_hit(l, x, y);
    if (h != NULL && !(h->kind == WPW_HIT_ACTION && h->action.kind == WPW_ACT_OPEN_TASK &&
                       !s->step && same_id(h->action.id, s->id))) {
        return false;
    }
    d->phase = WPW_DRAG_PRESSED;
    d->step = s->step;
    d->id = s->id;
    d->press_x = d->x = x;
    d->press_y = d->y = y;
    d->grab_x = x - s->whole.x;
    d->grab_y = y - s->whole.y;
    return true;
}

bool wpw_drag_move(wpw_drag *d, float x, float y, float distance)
{
    if (d->phase == WPW_DRAG_NONE) {
        return false;
    }
    if (d->phase == WPW_DRAG_PRESSED) {
        float dx = x > d->press_x ? x - d->press_x : d->press_x - x;
        float dy = y > d->press_y ? y - d->press_y : d->press_y - y;
        if (dx <= distance && dy <= distance) {
            return false;
        }
        d->phase = WPW_DRAG_DRAGGING;
    }
    bool moved = x != d->x || y != d->y;
    d->x = x;
    d->y = y;
    return moved;
}

wpw_drag_end wpw_drag_release(wpw_drag *d, const wpw_layout *l)
{
    wpw_drag_phase phase = d->phase;
    d->phase = WPW_DRAG_NONE;
    if (phase == WPW_DRAG_PRESSED) {
        return WPW_DRAG_END_CLICK;
    }
    if (phase == WPW_DRAG_DRAGGING) {
        return l->drop_ok && !l->drag_lost ? WPW_DRAG_END_DROP : WPW_DRAG_END_CANCEL;
    }
    return WPW_DRAG_END_NONE;
}

void wpw_drag_cancel(wpw_drag *d)
{
    d->phase = WPW_DRAG_NONE;
}

/* ---- The overlay ----------------------------------------------------------- */

static wpw_op *push(wpw_layout *l, wpw_op_kind kind, wpw_rect r, wpw_colour colour)
{
    if (l->op_count == l->op_cap) {
        size_t n = l->op_cap ? l->op_cap * 2 : 64;
        wpw_op *q = realloc(l->ops, n * sizeof *q);
        if (q == NULL) {
            l->failed = true;
            return NULL;
        }
        l->ops = q;
        l->op_cap = n;
    }
    wpw_op *o = &l->ops[l->op_count++];
    memset(o, 0, sizeof *o);
    o->kind = kind;
    o->r = r;
    o->colour = colour;
    return o;
}

static void outline(wpw_layout *l, wpw_rect r, wpw_colour colour, float width, bool dashed)
{
    wpw_op *o = push(l, WPW_OP_STROKE, r, colour);
    if (o != NULL) {
        o->radius = WPW_RADIUS;
        o->width = width;
        o->dashed = dashed;
    }
}

static bool same_text(const char *a, const char *b)
{
    return a == NULL || b == NULL ? a == b : strcmp(a, b) == 0;
}

/* Does source `s` belong to the list of drop `p`: the steps, the cards of
   the To-do list, or the cards of that part of that day; and lying in the
   drop's columns (a day of 3 days, the sidebar or the To-do view). */
static bool in_list(const wpw_drop *p, const wpw_drag_source *s)
{
    if (s->whole.x + s->whole.w / 2 < p->r.x || s->whole.x + s->whole.w / 2 >= p->r.x + p->r.w) {
        return false;
    }
    switch (p->kind) {
    case WPW_DROP_STEPS:
        return s->step;
    case WPW_DROP_TODO:
        return !s->step && s->on_todo;
    case WPW_DROP_PART:
        return !s->step && !s->on_todo && s->part == p->part &&
               strcmp(s->day.text, p->day.text) == 0;
    case WPW_DROP_MONTH: /* no position (10.9) */
        return false;
    }
    return false;
}

/* Where an item dropped at `y` on `p` goes: before the list's `slot`-th
   item, or at the end (slot = n).  `self`: the dragged item's index in
   the list, SIZE_MAX when it is not in it.  `before`, `last`: the item at
   the slot and the list's last item, or NULL. */
typedef struct slot {
    size_t slot, n, self;
    const wpw_drag_source *before, *last;
} slot;

static slot find_slot(const wpw_layout *l, const wpw_drop *p, const wpw_drag *d,
                      const wpw_drag_source *dragged, float y)
{
    slot r = {SIZE_MAX, 0, SIZE_MAX, NULL, NULL};
    for (size_t i = 0; i < l->source_count; i++) {
        const wpw_drag_source *s = &l->sources[i];
        if (!in_list(p, s)) {
            continue;
        }
        /* A drop never changes the priority (3.6): on the To-do list the
           task stays in its group, so only that group's cards count, and
           above or below the group means its nearest end. */
        if (p->kind == WPW_DROP_TODO && !same_text(s->prio, dragged->prio)) {
            continue;
        }
        if (same_id(s->id, d->id) && r.self == SIZE_MAX) {
            r.self = r.n;
        }
        if (r.slot == SIZE_MAX && y < s->whole.y + s->whole.h / 2) {
            r.slot = r.n;
            r.before = s;
        }
        r.last = s;
        r.n++;
    }
    if (r.slot == SIZE_MAX) {
        r.slot = r.n;
    }
    return r;
}

/* The drop under the cursor that takes this kind of item, topmost. */
static const wpw_drop *drop_at(const wpw_layout *l, const wpw_drag *d)
{
    for (size_t i = l->drop_count; i > 0; i--) {
        const wpw_drop *p = &l->drops[i - 1];
        if ((p->kind == WPW_DROP_STEPS) == d->step && inside(p->r, d->x, d->y)) {
            return p;
        }
    }
    return NULL;
}

void wpw_drag_overlay(wpw_layout *l, const wpw_drag *d)
{
    if (l->base_ops <= l->op_count) {
        l->op_count = l->base_ops;
    }
    l->drop_ok = false;
    l->drag_lost = false;
    memset(&l->drop_action, 0, sizeof l->drop_action);
    if (d == NULL || d->phase != WPW_DRAG_DRAGGING) {
        return;
    }
    const wpw_drag_source *s = find_source(l, d->step, d->id);
    if (s == NULL) {
        l->drag_lost = true;
        return;
    }
    const wpw_drop *p = drop_at(l, d);
    wpw_action *a = &l->drop_action;
    float bar_y = -1;
    wpw_rect bar_of = s->whole;
    if (p != NULL && (p->kind == WPW_DROP_MONTH || (s->chip && p->kind == WPW_DROP_TODO))) {
        /* 10.9: onto a day of the month, in the task's own part (Anytime
           from the To-do list); a chip onto the To-do list, at no place.
           Where it already is, nothing changes. */
        bool here = p->kind == WPW_DROP_MONTH ? !s->on_todo && strcmp(s->day.text, p->day.text) == 0
                                              : s->on_todo;
        if (!here) {
            a->id = s->id;
            a->kind = p->kind == WPW_DROP_MONTH ? WPW_ACT_PUT_ON_DAY : WPW_ACT_PUT_ON_TODO;
            a->day = p->day;
            a->n = p->kind == WPW_DROP_MONTH && !s->on_todo ? s->part : WP_PART_ANYTIME;
            l->drop_ok = true;
        }
    } else if (p != NULL) {
        slot k = find_slot(l, p, d, s, d->y);
        /* Dropped where it is: nothing changes (3.6, 3.8). */
        bool same = k.self != SIZE_MAX && (k.slot == k.self || k.slot == k.self + 1);
        if (!same) {
            a->id = s->id;
            a->flag = k.before != NULL;
            if (k.before != NULL) {
                a->id2 = k.before->id;
            }
            a->kind = p->kind == WPW_DROP_STEPS  ? WPW_ACT_MOVE_STEP
                      : p->kind == WPW_DROP_TODO ? WPW_ACT_DROP_ON_TODO
                                                 : WPW_ACT_DROP_ON_DAY;
            if (p->kind == WPW_DROP_PART) {
                a->day = p->day;
                a->n = p->part;
            }
            l->drop_ok = true;
            /* The marker between two items, when the list has any. */
            float gap = p->kind == WPW_DROP_PART ? 0.0f : 3.0f;
            if (k.before != NULL) {
                bar_y = k.before->whole.y - gap;
                bar_of = k.before->whole;
            } else if (k.last != NULL) {
                bar_y = k.last->whole.y + k.last->whole.h + gap;
                bar_of = k.last->whole;
            }
        }
    }

    /* Where it comes from, dashed; where it goes, in the accent. */
    if (s->r.w > 0) {
        outline(l, s->r, WPW_C_LINE, 1.5f, true);
    }
    if (l->drop_ok) {
        if (p->kind != WPW_DROP_STEPS) {
            outline(l, p->r, WPW_C_ACCENT, 2.0f, false);
        }
        if (bar_y >= 0) {
            push(l, WPW_OP_FILL, (wpw_rect){bar_of.x, bar_y - 1.5f, bar_of.w, 3}, WPW_C_ACCENT);
        }
    }

    /* The ghost: the card, raised, under the cursor where it was grabbed. */
    float h = s->whole.h < 56 ? s->whole.h : 56;
    wpw_rect g = {d->x - d->grab_x, d->y - (d->grab_y < h ? d->grab_y : h / 2), s->whole.w, h};
    wpw_op *o = push(l, WPW_OP_FILL, g, WPW_C_RAISED);
    if (o != NULL) {
        o->radius = WPW_RADIUS;
    }
    outline(l, g, WPW_C_ACCENT, 1.5f, false);
    float tx = g.x + 14;
    if (!s->step) {
        int f = wpw_icon_family(s->icon);
        float iy = g.y + (h - WPW_ICON_DOT) / 2;
        o = push(l, WPW_OP_FILL, (wpw_rect){g.x + 10, iy, WPW_ICON_DOT, WPW_ICON_DOT},
                 (wpw_colour)(WPW_C_T1B + 2 * (f - 1)));
        if (o != NULL) {
            o->radius = WPW_ICON_DOT / 2.0f;
        }
        const char *name = s->ticked ? "check" : s->icon;
        if (name != NULL && name[0] != '\0') {
            o = push(l, WPW_OP_ICON, (wpw_rect){g.x + 17, iy + 7, 16, 16},
                     (wpw_colour)(WPW_C_T1F + 2 * (f - 1)));
            if (o != NULL) {
                o->text = name;
                o->width = 2.0f;
            }
        }
        tx = g.x + 10 + WPW_ICON_DOT + 10;
    }
    if (s->title != NULL && s->title[0] != '\0') {
        o = push(l, WPW_OP_TEXT, (wpw_rect){tx, g.y + (h - 20) / 2, g.x + g.w - 14 - tx, 20},
                 s->ticked ? WPW_C_MUTED : WPW_C_TEXT);
        if (o != NULL) {
            o->text = s->title;
            o->font = s->step ? WPW_F_BODY : WPW_F_BODY_BOLD;
            o->flags = s->ticked ? WPW_TEXT_STRIKE : 0;
        }
    }
}
