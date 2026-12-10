/* Drag and drop (drag.h) on the stub core's screens, with the fake font
   of test_ui.c: a press on a card waits, a small move stays a click, a
   card dropped on another part posts exactly the task view's "put it on"
   action, its own part and a tick do nothing, a step moves before another
   or to the end and not onto its own place, and the overlay is drawn on
   top and taken away again. */
#include "check.h"
#include "drag.h"
#include "fake_host.h"

#include <math.h>
#include <string.h>

static float fake_width(void *ctx, wpw_font f, const char *t)
{
    (void)ctx;
    return (float)strlen(t) * (f == WPW_F_TITLE ? 15.0f : f == WPW_F_HEADING ? 11.0f : 7.0f);
}

static float fake_height(void *ctx, wpw_font f, const char *t, float w)
{
    float tw = fake_width(ctx, f, t);
    float lines = w > 0 ? ceilf(tw / w) : 1;
    return (lines < 1 ? 1 : lines) * WPW_FONTS[f].line;
}

static const wpw_measure M = {NULL, fake_height, fake_width};
static const float W = 1280, H = 1400;

static const wpw_drop *part_drop(const wpw_layout *l, int part)
{
    for (size_t i = 0; i < l->drop_count; i++) {
        if (l->drops[i].kind == WPW_DROP_PART && l->drops[i].part == part) {
            return &l->drops[i];
        }
    }
    return NULL;
}

static const wpw_drag_source *card_source(const wpw_layout *l, int part)
{
    for (size_t i = 0; i < l->source_count; i++) {
        if (!l->sources[i].step && !l->sources[i].on_todo && l->sources[i].part == part) {
            return &l->sources[i];
        }
    }
    return NULL;
}

static const wpw_drag_source *step_source(const wpw_layout *l, size_t k)
{
    for (size_t i = 0; i < l->source_count; i++) {
        if (l->sources[i].step && k-- == 0) {
            return &l->sources[i];
        }
    }
    return NULL;
}

/* Moves the drag to (x, y) and lays the overlay out as main.c does. */
static void move(wpw_layout *l, wpw_ui_state *st, float x, float y)
{
    wpw_drag_move(&st->drag, x, y, WPW_DRAG_DISTANCE);
    wpw_drag_overlay(l, &st->drag);
}

int main(void)
{
    wp_host host = fake_host();
    wp_core *core = NULL;
    CHECK(wp_open(&host, &core) == WP_OK);
    wpw_layout l;
    wpw_layout_init(&l);
    wpw_ui_state st;
    memset(&st, 0, sizeof st);
    strcpy(st.last_day.text, "2026-12-07");

    /* Day view: every card is a source, every part a drop. */
    const wp_screen *s = wp_screen_now(core);
    wpw_layout_build(&l, s, &st, W, H, &M);
    CHECK(!l.failed);
    size_t cards = 0;
    for (int p = 0; p < WP_PART_COUNT; p++) {
        cards += s->days[0].parts[p].card_count;
        CHECK(part_drop(&l, p) != NULL);
    }
    CHECK(l.source_count == cards);
    CHECK(l.drop_count == WP_PART_COUNT);
    size_t base = l.op_count;
    CHECK(l.base_ops == base);
    /* With the To-do sidebar beside the day: its cards are sources too,
       and the whole sidebar takes a card (WPW_DROP_TODO). */
    st.sidebar = true;
    wpw_layout_build(&l, s, &st, W, H, &M);
    CHECK(!l.failed && l.sidebar_docked);
    size_t todo = 0;
    for (size_t g = 0; g < s->group_count; g++) {
        todo += s->groups[g].card_count;
    }
    CHECK(todo > 0 && l.source_count == cards + todo);
    CHECK(l.drop_count == WP_PART_COUNT + 1);
    CHECK(l.drops[l.drop_count - 1].kind == WPW_DROP_TODO &&
          l.drops[l.drop_count - 1].r.w == l.sidebar.w);
    st.sidebar = false;
    wpw_layout_build(&l, s, &st, W, H, &M);

    int from = -1;
    for (int p = 0; p < WP_PART_COUNT && from < 0; p++) {
        if (s->days[0].parts[p].card_count > 0) {
            from = p;
        }
    }
    CHECK(from >= 0);
    int to = (from + 2) % WP_PART_COUNT;
    const wpw_drag_source *src = card_source(&l, from);
    CHECK(src != NULL && strcmp(src->day.text, s->days[0].day.text) == 0);
    wp_id id = src->id;

    /* The tick wins: a press on it is a click. */
    float tx = src->r.x + src->r.w - 22, ty = src->r.y + src->r.h / 2;
    const wpw_hit *th = wpw_layout_hit(&l, tx, ty);
    CHECK(th != NULL && (th->action.kind == WPW_ACT_TICK || th->action.kind == WPW_ACT_UNTICK));
    CHECK(!wpw_drag_press(&st.drag, &l, tx, ty));
    CHECK(st.drag.phase == WPW_DRAG_NONE);

    /* A press on the card waits; a small move is still a click. */
    float px = src->r.x + 80, py = src->r.y + src->r.h / 2;
    CHECK(wpw_drag_press(&st.drag, &l, px, py));
    CHECK(st.drag.phase == WPW_DRAG_PRESSED);
    CHECK(!wpw_drag_move(&st.drag, px + 2, py - 2, WPW_DRAG_DISTANCE));
    CHECK(wpw_drag_release(&st.drag, &l) == WPW_DRAG_END_CLICK);
    CHECK(wpw_drag_release(&st.drag, &l) == WPW_DRAG_END_NONE);

    /* Dragged within its own part: nothing to do, no highlight. */
    CHECK(wpw_drag_press(&st.drag, &l, px, py));
    move(&l, &st, px, py + 10);
    CHECK(st.drag.phase == WPW_DRAG_DRAGGING);
    CHECK(!l.drop_ok && !l.drag_lost);
    CHECK(l.op_count > base); /* the ghost and the gap */
    CHECK(l.ops[l.op_count - 1].kind == WPW_OP_TEXT);

    /* Onto another part: a drop at a position on that day and part (3.6). */
    const wpw_drop *dst = part_drop(&l, to);
    move(&l, &st, dst->r.x + dst->r.w / 2, dst->r.y + dst->r.h / 2);
    CHECK(l.drop_ok);
    CHECK(l.drop_action.kind == WPW_ACT_DROP_ON_DAY);
    if (l.drop_action.flag) {
        const wpw_drag_source *b = NULL;
        for (size_t i = 0; i < l.source_count; i++) {
            if (strcmp(l.sources[i].id.text, l.drop_action.id2.text) == 0) {
                b = &l.sources[i];
            }
        }
        CHECK(b != NULL && b->part == to && !b->on_todo);
    }
    CHECK(strcmp(l.drop_action.id.text, id.text) == 0);
    CHECK(strcmp(l.drop_action.day.text, s->days[0].day.text) == 0);
    CHECK(l.drop_action.n == to);
    CHECK(l.drop_action.text == NULL && l.drop_action.text2 == NULL);
    bool accent = false;
    for (size_t i = base; i < l.op_count; i++) {
        accent |= l.ops[i].kind == WPW_OP_STROKE && l.ops[i].colour == WPW_C_ACCENT &&
                  l.ops[i].r.y == dst->r.y && l.ops[i].r.h == dst->r.h;
    }
    CHECK(accent);
    /* A whole layout keeps the drag (a new screen, a scroll). */
    wpw_layout_build(&l, s, &st, W, H, &M);
    CHECK(l.drop_ok && l.drop_action.n == to && l.op_count > l.base_ops);
    /* Off every part: a release cancels. */
    move(&l, &st, 2, 2);
    CHECK(!l.drop_ok);
    move(&l, &st, dst->r.x + 10, dst->r.y + 10);
    CHECK(l.drop_ok);
    CHECK(wpw_drag_release(&st.drag, &l) == WPW_DRAG_END_DROP);
    wpw_drag_overlay(&l, &st.drag);
    CHECK(l.op_count == base && !l.drop_ok);

    /* Cancelled: the overlay goes. */
    CHECK(wpw_drag_press(&st.drag, &l, px, py));
    move(&l, &st, px + 50, py + 50);
    wpw_drag_cancel(&st.drag);
    wpw_drag_overlay(&l, &st.drag);
    CHECK(l.op_count == base);
    CHECK(wpw_drag_release(&st.drag, &l) == WPW_DRAG_END_NONE);

    /* The dragged card gone from the screen: lost. */
    CHECK(wpw_drag_press(&st.drag, &l, px, py));
    move(&l, &st, px + 50, py + 50);
    strcpy(st.drag.id.text, "no-such-task");
    wpw_drag_overlay(&l, &st.drag);
    CHECK(l.drag_lost && !l.drop_ok);
    CHECK(wpw_drag_release(&st.drag, &l) == WPW_DRAG_END_CANCEL);
    wpw_drag_overlay(&l, &st.drag);

    /* The task view: steps move by their grips (3.8). */
    wp_open_task(core, s->days[0].parts[2].cards[0].task);
    s = wp_screen_now(core);
    CHECK(s->task != NULL && s->step_count >= 3);
    wpw_layout_build(&l, s, &st, W, H, &M);
    size_t steps = 0, step_drops = 0;
    for (size_t i = 0; i < l.source_count; i++) {
        steps += l.sources[i].step;
    }
    for (size_t i = 0; i < l.drop_count; i++) {
        step_drops += l.drops[i].kind == WPW_DROP_STEPS;
    }
    CHECK(steps == s->step_count && step_drops == 1);
    const wpw_drag_source *g0 = step_source(&l, 0);
    const wpw_drag_source *g1 = step_source(&l, 1);
    const wpw_drag_source *gl = step_source(&l, s->step_count - 1);
    float gx = g0->r.x + g0->r.w / 2, gy = g0->r.y + g0->r.h / 2;
    CHECK(wpw_layout_hit(&l, gx, gy) == NULL); /* nothing else on a grip */
    CHECK(wpw_drag_press(&st.drag, &l, gx, gy));
    CHECK(st.drag.step);
    /* Just below itself (before the second step): its own place. */
    move(&l, &st, gx, g1->whole.y + 2);
    CHECK(st.drag.phase == WPW_DRAG_DRAGGING && !l.drop_ok);
    /* Below the second step's middle: before the third. */
    move(&l, &st, gx, g1->whole.y + g1->whole.h - 2);
    CHECK(l.drop_ok && l.drop_action.kind == WPW_ACT_MOVE_STEP && l.drop_action.flag);
    CHECK(strcmp(l.drop_action.id.text, s->steps[0].step.text) == 0);
    CHECK(strcmp(l.drop_action.id2.text, s->steps[2].step.text) == 0);
    /* Below the last: at the end. */
    move(&l, &st, gx, gl->whole.y + gl->whole.h + 4);
    CHECK(l.drop_ok && l.drop_action.kind == WPW_ACT_MOVE_STEP && !l.drop_action.flag);
    /* A card's drop does not take a step. */
    wpw_drag_cancel(&st.drag);
    wpw_drag_overlay(&l, &st.drag);

    /* Hand order inside a part (3.6): the first card of a part with two
       or more, dropped below the last, goes to the end; the core then
       shows it last. */
    wp_close_task(core, s->task->task);
    s = wp_screen_now(core);
    wpw_layout_build(&l, s, &st, W, H, &M);
    int many = -1;
    for (int p = 0; p < WP_PART_COUNT && many < 0; p++) {
        /* Cards with a start time keep the order by start (4.2). */
        const wp_part *pp = &s->days[0].parts[p];
        bool timed = false;
        for (size_t i = 0; i < pp->card_count; i++) {
            const wp_card *k = &pp->cards[i];
            timed |= k->text_count > 0 && k->texts[0].text != NULL &&
                     strlen(k->texts[0].text) == 5 && k->texts[0].text[2] == ':';
        }
        if (pp->card_count >= 2 && !timed) {
            many = p;
        }
    }
    CHECK(many >= 0);
    const wp_part *mp = &s->days[0].parts[many];
    size_t mn = mp->card_count;
    wp_id first = mp->cards[0].task;
    const wpw_drag_source *fs = card_source(&l, many);
    const wpw_drop *md = part_drop(&l, many);
    CHECK(fs != NULL && md != NULL && strcmp(fs->id.text, first.text) == 0);
    CHECK(wpw_drag_press(&st.drag, &l, fs->r.x + 80, fs->r.y + fs->r.h / 2));
    move(&l, &st, fs->r.x + 80, md->r.y + md->r.h - 4);
    CHECK(l.drop_ok && l.drop_action.kind == WPW_ACT_DROP_ON_DAY && !l.drop_action.flag);
    CHECK(l.drop_action.n == many && strcmp(l.drop_action.id.text, first.text) == 0);
    /* The marker: an accent bar under the last card. */
    CHECK(l.ops[l.base_ops].kind == WPW_OP_STROKE);
    bool bar = false;
    for (size_t i = l.base_ops; i < l.op_count; i++) {
        bar |= l.ops[i].kind == WPW_OP_FILL && l.ops[i].colour == WPW_C_ACCENT && l.ops[i].r.h == 3;
    }
    CHECK(bar);
    wpw_action a = l.drop_action;
    CHECK(wpw_drag_release(&st.drag, &l) == WPW_DRAG_END_DROP);
    CHECK(wp_drop_on_day(core, a.id, a.day, a.n, a.flag ? &a.id2 : NULL) == WP_OK);
    s = wp_screen_now(core);
    mp = &s->days[0].parts[many];
    CHECK(mp->card_count == mn && strcmp(mp->cards[mn - 1].task.text, first.text) == 0);

    /* To-do: the list is a drop of its own, and a card moves inside its
       group: the second card dropped on the first goes before it. */
    wp_show_view(core, WP_VIEW_TODO);
    s = wp_screen_now(core);
    wpw_layout_build(&l, s, &st, W, H, &M);
    CHECK(l.source_count > 0 && l.drop_count == 1 && l.drops[0].kind == WPW_DROP_TODO);
    for (size_t i = 0; i < l.source_count; i++) {
        CHECK(l.sources[i].on_todo);
    }
    size_t g2 = SIZE_MAX;
    for (size_t g = 0; g < s->group_count && g2 == SIZE_MAX; g++) {
        if (s->groups[g].card_count >= 2) {
            g2 = g;
        }
    }
    CHECK(g2 != SIZE_MAX);
    wp_id top = s->groups[g2].cards[0].task, second = s->groups[g2].cards[1].task;
    const wpw_drag_source *ts = NULL, *ss = NULL;
    for (size_t i = 0; i < l.source_count; i++) {
        if (strcmp(l.sources[i].id.text, top.text) == 0) {
            ts = &l.sources[i];
        }
        if (strcmp(l.sources[i].id.text, second.text) == 0) {
            ss = &l.sources[i];
        }
    }
    CHECK(ts != NULL && ss != NULL);
    CHECK(wpw_drag_press(&st.drag, &l, ss->r.x + 80, ss->r.y + ss->r.h / 2));
    move(&l, &st, ss->r.x + 80, ts->whole.y + 4);
    CHECK(l.drop_ok && l.drop_action.kind == WPW_ACT_DROP_ON_TODO && l.drop_action.flag);
    CHECK(strcmp(l.drop_action.id2.text, top.text) == 0);
    a = l.drop_action;
    CHECK(wpw_drag_release(&st.drag, &l) == WPW_DRAG_END_DROP);
    CHECK(wp_drop_on_todo(core, a.id, &a.id2) == WP_OK);
    s = wp_screen_now(core);
    CHECK(strcmp(s->groups[g2].cards[0].task.text, second.text) == 0);
    CHECK(strcmp(s->groups[g2].cards[1].task.text, top.text) == 0);

    /* An empty window: nothing to drag. */
    wpw_layout_build(&l, NULL, &st, W, H, &M);
    CHECK(l.source_count == 0 && l.drop_count == 0 && l.op_count == 1);
    CHECK(!wpw_drag_press(&st.drag, &l, 10, 10));
    wpw_drag_overlay(&l, &st.drag);
    CHECK(l.op_count == 1);

    wpw_layout_free(&l);
    wp_close(core);
    CHECK_DONE();
}
