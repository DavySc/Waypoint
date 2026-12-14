/* The layout (ui.h) on the stub core's screens, with a fixed-width fake
   font: every control the screen shows has its hit area, controls lie on
   top of the card they are on, nothing lands outside the window, and the
   day and time helpers are exact at their edges. */
#include "check.h"
#include "drag.h"
#include "fake_host.h"
#include "fit.h"
#include "ui.h"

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

static size_t count(const wpw_layout *l, wpw_hit_kind kind, wpw_action_kind act)
{
    size_t n = 0;
    for (size_t i = 0; i < l->hit_count; i++) {
        if (l->hits[i].kind == kind && (kind != WPW_HIT_ACTION || l->hits[i].action.kind == act)) {
            n++;
        }
    }
    return n;
}

static const wpw_hit *find(const wpw_layout *l, wpw_action_kind act, int n)
{
    for (size_t i = 0; i < l->hit_count; i++) {
        if (l->hits[i].kind == WPW_HIT_ACTION && l->hits[i].action.kind == act &&
            l->hits[i].action.n == n) {
            return &l->hits[i];
        }
    }
    return NULL;
}

static const wpw_hit *at_centre(const wpw_layout *l, const wpw_hit *h)
{
    return wpw_layout_hit(l, h->r.x + h->r.w / 2, h->r.y + h->r.h / 2);
}

/* Sound geometry: finite numbers, no negative size, hits in the window. */
static void sound(const wpw_layout *l, float w, float h)
{
    CHECK(!l->failed);
    for (size_t i = 0; i < l->op_count; i++) {
        const wpw_op *o = &l->ops[i];
        CHECK(isfinite(o->r.x) && isfinite(o->r.y) && isfinite(o->r.w) && isfinite(o->r.h));
        if (o->kind != WPW_OP_LINE) {
            CHECK(o->r.w >= 0 && o->r.h >= 0);
        }
        if (o->kind == WPW_OP_TEXT || o->kind == WPW_OP_ICON) {
            CHECK(o->text != NULL && o->text[0] != '\0');
        }
    }
    for (size_t i = 0; i < l->hit_count; i++) {
        const wpw_rect r = l->hits[i].r;
        CHECK(r.x >= 0 && r.y >= 0 && r.x + r.w <= w + 0.01f && r.y + r.h <= h + 0.01f);
        CHECK(r.w > 0 && r.h > 0);
    }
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
    const float W = 1280, H = 1000;

    /* Day view. */
    const wp_screen *s = wp_screen_now(core);
    wpw_layout_build(&l, s, &st, W, H, &M);
    sound(&l, W, H);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_PREVIOUS_DAY) == 1);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_NEXT_DAY) == 1);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_TODAY) == 1);
    /* The sidebar button, Settings (10.2), the theme, the view switch with Month (10.9), and
       "Add task" (3.12) in the bar and on each part. */
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_SHOW_VIEW) == 2);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_OPEN_ADD) == 1 + WP_PART_COUNT);
    CHECK(count(&l, WPW_HIT_SIDEBAR, 0) == 1);
    CHECK(count(&l, WPW_HIT_DAYS, 0) == WPW_DAYS_COUNT);
    const wpw_hit *gear = find(&l, WPW_ACT_SHOW_VIEW, WP_VIEW_SETTINGS);
    CHECK(gear != NULL && at_centre(&l, gear) == gear);
    CHECK(count(&l, WPW_HIT_THEME, 0) == 1);
    size_t cards = 0;
    for (int p = 0; p < WP_PART_COUNT; p++) {
        cards += s->days[0].parts[p].card_count;
    }
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_OPEN_TASK) == cards);
    /* Each tick lies on its card and wins the click. */
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_TICK) + count(&l, WPW_HIT_ACTION, WPW_ACT_UNTICK) ==
          cards);
    for (size_t i = 0; i < l.hit_count; i++) {
        const wpw_hit *h = &l.hits[i];
        if (h->kind == WPW_HIT_ACTION &&
            (h->action.kind == WPW_ACT_TICK || h->action.kind == WPW_ACT_UNTICK)) {
            CHECK(at_centre(&l, h) == h);
            CHECK(h->action.id.text[0] == 't');
        }
    }
    /* Each part takes a new task (3.2) through a "+": a band over the
       line above each card and one under the last (ui.c show_band). */
    CHECK(l.band_count == cards + WP_PART_COUNT);
    /* The stub's day is over: the day line opens the panel. */
    CHECK(s->days[0].day_line.tappable == (count(&l, WPW_HIT_ACTION, WPW_ACT_OPEN_PANEL) == 1));

    /* A short window scrolls: the column is taller than its view, and
       nothing is hit outside it. */
    wpw_layout_build(&l, s, &st, 700, 400, &M);
    sound(&l, 700, 400);
    CHECK(l.content_height > l.view_height);
    st.scroll = l.content_height - l.view_height;
    wpw_layout_build(&l, s, &st, 700, 400, &M);
    sound(&l, 700, 400);
    st.scroll = 0;
    /* Very narrow, and empty. */
    wpw_layout_build(&l, s, &st, 200, 120, &M);
    CHECK(!l.failed);
    wpw_layout_build(&l, NULL, &st, W, H, &M);
    CHECK(!l.failed && l.hit_count == 0 && l.op_count == 1);

    /* The To-do sidebar beside the day (Desktop.dc.html): docked at 1280,
       with the list's field and every task without a day. */
    st.sidebar = true;
    wpw_layout_build(&l, s, &st, W, H, &M);
    sound(&l, W, H);
    CHECK(l.sidebar_docked && l.sidebar.x == 0 && l.sidebar.w == WPW_SIDEBAR_W);
    size_t todo_cards = 0;
    for (size_t g = 0; g < s->group_count; g++) {
        todo_cards += s->groups[g].card_count;
    }
    CHECK(todo_cards > 0);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_OPEN_TASK) == cards + todo_cards);
    const wpw_hit *add_todo = NULL;
    for (size_t i = 0; i < l.hit_count; i++) {
        if (l.hits[i].kind == WPW_HIT_FIELD && l.hits[i].field.kind == WP_FIELD_CREATE_TODO) {
            add_todo = &l.hits[i];
        }
    }
    CHECK(add_todo != NULL && add_todo->enabled && add_todo->r.x + add_todo->r.w <= l.sidebar.w);
    /* SPEC 4.1: every priority group has its input, index its priority,
       and a "+" on its heading that types in it; "Done" has neither. */
    {
        size_t groups = 0;
        for (size_t g = 0; g < s->group_count; g++) {
            groups += s->groups[g].prio >= 0;
        }
        CHECK(groups == WP_PRIO_COUNT);
        CHECK(count(&l, WPW_HIT_ADD_TODO, 0) == WP_PRIO_COUNT);
        for (int q = 0; q < WP_PRIO_COUNT; q++) {
            size_t fields = 0, pluses = 0;
            for (size_t i = 0; i < l.hit_count; i++) {
                const wpw_hit *h = &l.hits[i];
                fields += h->kind == WPW_HIT_FIELD && h->field.kind == WP_FIELD_CREATE_TODO &&
                          h->field.index == q && h->r.x + h->r.w <= l.sidebar.w;
                pluses += h->kind == WPW_HIT_ADD_TODO && h->delta == q && h->enabled &&
                          at_centre(&l, h) == h;
            }
            CHECK(fields == 1 && pluses == 1);
        }
    }
    const wpw_hit *side = NULL;
    for (size_t i = 0; i < l.hit_count; i++) {
        side = l.hits[i].kind == WPW_HIT_SIDEBAR ? &l.hits[i] : side;
    }
    CHECK(side != NULL && side->r.x > l.sidebar.w && at_centre(&l, side) == side);
    /* Each To-do card has its tick, which wins the click; no quick
       controls until the mouse is over a card. */
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_TICK) + count(&l, WPW_HIT_ACTION, WPW_ACT_UNTICK) ==
          cards + todo_cards);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_PUT_ON_TODAY) == 0);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_DELETE_TASK) == 0);
    {
        /* The mouse over the first To-do card: wpw_layout_todo_at finds
           it, and with it hovered it shows "Today" and delete, on top,
           inside the card and left of its tick. */
        const wp_card *first = &s->groups[0].cards[0];
        const wpw_hit *open = NULL;
        for (size_t i = 0; i < l.hit_count && open == NULL; i++) {
            if (l.hits[i].action.kind == WPW_ACT_OPEN_TASK && l.hits[i].r.x < l.sidebar.w &&
                strcmp(l.hits[i].action.id.text, first->task.text) == 0) {
                open = &l.hits[i];
            }
        }
        CHECK(open != NULL);
        wpw_rect card_r = open->r;
        wp_id under;
        CHECK(wpw_layout_todo_at(&l, card_r.x + 20, card_r.y + card_r.h / 2, &under));
        CHECK(strcmp(under.text, first->task.text) == 0);
        CHECK(!wpw_layout_todo_at(&l, l.sidebar.w + 200, 300, &under)); /* a day's card area */
        st.todo_hovering = true;
        st.todo_hover = under;
        wpw_layout_build(&l, s, &st, W, H, &M);
        sound(&l, W, H);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_PUT_ON_TODAY) == 1);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_DELETE_TASK) == 1);
        const wpw_hit *today = find(&l, WPW_ACT_PUT_ON_TODAY, 0);
        const wpw_hit *del = find(&l, WPW_ACT_DELETE_TASK, 0);
        const wpw_hit *tk = NULL;
        for (size_t i = 0; i < l.hit_count; i++) {
            const wpw_hit *h = &l.hits[i];
            if ((h->action.kind == WPW_ACT_TICK || h->action.kind == WPW_ACT_UNTICK) &&
                strcmp(h->action.id.text, first->task.text) == 0) {
                tk = h;
            }
        }
        CHECK(today != NULL && del != NULL && tk != NULL);
        CHECK(at_centre(&l, today) == today && at_centre(&l, del) == del);
        CHECK(strcmp(today->action.id.text, first->task.text) == 0);
        CHECK(strcmp(del->action.id.text, first->task.text) == 0);
        CHECK(today->r.x >= card_r.x && today->r.x + today->r.w <= del->r.x);
        CHECK(del->r.x + del->r.w <= tk->r.x);
        CHECK(today->r.y >= card_r.y && del->r.y + del->r.h <= card_r.y + card_r.h);
        /* Not while dragging. */
        st.drag.phase = WPW_DRAG_DRAGGING;
        wpw_layout_build(&l, s, &st, W, H, &M);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_PUT_ON_TODAY) == 0);
        st.drag.phase = WPW_DRAG_NONE;
        st.todo_hovering = false;
        wpw_layout_build(&l, s, &st, W, H, &M);
    }
    /* Each group's heading folds it (SPEC 4.1 lets an interface fold a
       group): folded, its cards are gone from the sidebar, and the count
       under "To-do" stays. */
    {
        CHECK(count(&l, WPW_HIT_FOLD, 0) == s->group_count);
        const wpw_hit *fold = NULL;
        for (size_t i = 0; i < l.hit_count && fold == NULL; i++) {
            fold = l.hits[i].kind == WPW_HIT_FOLD ? &l.hits[i] : NULL;
        }
        CHECK(fold != NULL && fold->delta == (int)wpw_todo_bit(s->groups[0].heading));
        CHECK(at_centre(&l, fold) == fold);
        size_t open_before = count(&l, WPW_HIT_ACTION, WPW_ACT_OPEN_TASK);
        st.todo_folded = (unsigned)fold->delta;
        wpw_layout_build(&l, s, &st, W, H, &M);
        sound(&l, W, H);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_OPEN_TASK) ==
              open_before - s->groups[0].card_count);
        st.todo_folded = 0;
        wpw_layout_build(&l, s, &st, W, H, &M);
        CHECK(wpw_todo_bit("High") == 1u && wpw_todo_bit("Done") == WPW_TODO_FOLDED_AT_START);
        CHECK(wpw_todo_bit("Someday") == 0 && wpw_todo_bit(NULL) == 0);
    }
    /* Too narrow to dock: hidden, then a drawer over the day on top of it. */
    wpw_layout_build(&l, s, &st, 520, H, &M);
    sound(&l, 520, H);
    CHECK(!l.sidebar_docked && l.sidebar.w == 0);
    st.drawer = true;
    wpw_layout_build(&l, s, &st, 520, H, &M);
    sound(&l, 520, H);
    CHECK(!l.sidebar_docked && l.sidebar.w > 0);
    add_todo = NULL;
    for (size_t i = 0; i < l.hit_count; i++) {
        if (l.hits[i].kind == WPW_HIT_FIELD && l.hits[i].field.kind == WP_FIELD_CREATE_TODO) {
            add_todo = &l.hits[i];
        }
    }
    CHECK(add_todo != NULL && at_centre(&l, add_todo) == add_todo);
    st.drawer = false;

    /* 3 days on the core's three days, Agenda on its two weeks: in 3 days
       each part of each day shown has its field (index day * 4 + part);
       Agenda has none (Desktop.dc.html draws no "Add a task" row there).
       Each day shown has its own panel; 3 days drops the days that do not
       fit (fit.h), Agenda keeps them all, a row each, and scrolls. */
    CHECK(wpw_days_view_count(WPW_DAYS_ONE) == 1 && wpw_days_view_count(WPW_DAYS_THREE) == 3 &&
          wpw_days_view_count(WPW_DAYS_AGENDA) == 14 && (int)WPW_AGENDA_DAYS == (int)WP_DAYS_MAX);
    for (int v = WPW_DAYS_THREE; v <= WPW_DAYS_AGENDA; v++) {
        st.days_view = v;
        CHECK(wp_set_day_count(core, wpw_days_view_count(v)) == WP_OK);
        const wp_screen *s3 = wp_screen_now(core);
        CHECK(s3->day_count == (size_t)wpw_days_view_count(v));
        const float ws[3] = {1600, W, 700};
        const int days_shown[2][3] = {{3, 3, 1}, {14, 14, 14}};
        for (int k = 0; k < 3; k++) {
            /* Tall enough that nothing is cut off below. */
            const float tall = v == WPW_DAYS_AGENDA ? 12 * H : 4 * H;
            wpw_layout_build(&l, s3, &st, ws[k], tall, &M);
            sound(&l, ws[k], tall);
            /* No create field until a "+" is clicked: an empty part's
               "Nothing planned" is one (field index day * 4 + part), a
               part with cards has a band over each line between them and
               one under the last (ui.c show_band). */
            long long seen = 0;
            for (size_t i = 0; i < l.hit_count; i++) {
                CHECK(!(l.hits[i].kind == WPW_HIT_FIELD &&
                        l.hits[i].field.kind == WP_FIELD_CREATE_TASK));
                if (l.hits[i].kind == WPW_HIT_INSERT) {
                    seen |= 1LL << l.hits[i].action.n;
                }
            }
            int n = days_shown[v - WPW_DAYS_THREE][k];
            size_t want_bands = 0;
            long long empty = 0;
            for (int d = 0; d < n && v != WPW_DAYS_AGENDA; d++) {
                for (int p = 0; p < WP_PART_COUNT; p++) {
                    size_t cc = s3->days[d].parts[p].card_count;
                    want_bands += cc + 1;
                    empty |= cc == 0 ? 1LL << (4 * d + p) : 0;
                }
            }
            CHECK(seen == empty);
            CHECK(l.band_count == want_bands);
            size_t panels = 0;
            for (int d = 0; d < n; d++) {
                panels += s3->days[d].day_line.tappable;
                const wpw_hit *ph = NULL;
                for (size_t i = 0; i < l.hit_count; i++) {
                    const wpw_hit *h = &l.hits[i];
                    if (h->kind == WPW_HIT_ACTION && h->action.kind == WPW_ACT_OPEN_PANEL &&
                        strcmp(h->action.day.text, s3->days[d].day.text) == 0) {
                        ph = h;
                    }
                }
                CHECK((ph != NULL) == s3->days[d].day_line.tappable);
            }
            CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_OPEN_PANEL) == panels);
        }
        if (v == WPW_DAYS_AGENDA) {
            /* Two weeks do not fit a window: the column scrolls to the last. */
            wpw_layout_build(&l, s3, &st, W, H, &M);
            sound(&l, W, H);
            CHECK(l.content_height > l.view_height);
            st.scroll = l.content_height - l.view_height;
            wpw_layout_build(&l, s3, &st, W, H, &M);
            sound(&l, W, H);
            st.scroll = 0;
        }
    }
    CHECK(wp_set_day_count(core, 2) == WP_INVALID_ARGUMENT);
    CHECK(wp_set_day_count(core, 1) == WP_OK);
    s = wp_screen_now(core);
    st.days_view = WPW_DAYS_ONE;
    st.sidebar = false;

    /* The "+" between two cards: on hover over the line between the first
       two cards of a part, a "+" adds a task before the second; clicked
       (ui_state.inserting), the part's create field comes at that spot,
       and typing in it takes its placeholder and gives the focus ring. */
    {
        int part = -1;
        for (int p = 0; p < WP_PART_COUNT && part < 0; p++) {
            part = s->days[0].parts[p].card_count >= 2 ? p : -1;
        }
        CHECK(part >= 0);
        wpw_layout_build(&l, s, &st, W, H, &M);
        size_t b = 0;
        for (int p = 0; p < part; p++) {
            size_t cc = s->days[0].parts[p].card_count;
            b += cc + 1;
        }
        b += 1; /* the line above the second card */
        CHECK(b < l.band_count);
        size_t all_bands = l.band_count;
        wpw_rect band = l.bands[b];
        CHECK(wpw_layout_band(&l, band.x + band.w / 2, band.y + band.h / 2) == (int)b);
        CHECK(count(&l, WPW_HIT_INSERT, 0) == 0);
        st.hover = true;
        st.hover_x = band.x + band.w / 2;
        st.hover_y = band.y + band.h / 2;
        wpw_layout_build(&l, s, &st, W, H, &M);
        sound(&l, W, H);
        const wpw_hit *ih = wpw_layout_hit(&l, st.hover_x, st.hover_y);
        CHECK(ih != NULL && ih->kind == WPW_HIT_INSERT);
        CHECK(ih->action.n == part && ih->action.flag);
        CHECK(strcmp(ih->action.id2.text, s->days[0].parts[part].cards[1].task.text) == 0);
        const wp_id before = ih->action.id2; /* `ih` goes with the next build */
        st.hover = false;

        st.inserting = true;
        st.insert_index = part;
        st.insert_has_before = true;
        st.insert_before = before;
        size_t adds = 0, rings = 0;
        wpw_layout_build(&l, s, &st, W, H, &M);
        sound(&l, W, H);
        /* This part has none while inserting. */
        CHECK(l.band_count == all_bands - s->days[0].parts[part].card_count - 1);
        for (size_t i = 0; i < l.op_count; i++) {
            adds += l.ops[i].kind == WPW_OP_TEXT && strcmp(l.ops[i].text, "Add a task") == 0;
            rings += l.ops[i].kind == WPW_OP_STROKE && l.ops[i].colour == WPW_C_ACCENT;
        }
        CHECK(adds == 1);
        st.typing = true;
        st.typing_field = (wp_field){WP_FIELD_CREATE_TASK, {{0}}, part};
        wpw_layout_build(&l, s, &st, W, H, &M);
        sound(&l, W, H);
        size_t adds2 = 0, rings2 = 0;
        for (size_t i = 0; i < l.op_count; i++) {
            adds2 += l.ops[i].kind == WPW_OP_TEXT && strcmp(l.ops[i].text, "Add a task") == 0;
            rings2 += l.ops[i].kind == WPW_OP_STROKE && l.ops[i].colour == WPW_C_ACCENT;
        }
        CHECK(adds2 == 0);
        CHECK(rings2 == rings + 1);
        /* The field lies between the first and the second card. */
        const wpw_hit *fh = NULL, *second = NULL;
        for (size_t i = 0; i < l.hit_count; i++) {
            if (l.hits[i].kind == WPW_HIT_FIELD && l.hits[i].field.kind == WP_FIELD_CREATE_TASK &&
                l.hits[i].field.index == part) {
                fh = &l.hits[i];
            }
            if (l.hits[i].kind == WPW_HIT_ACTION && l.hits[i].action.kind == WPW_ACT_OPEN_TASK &&
                strcmp(l.hits[i].action.id.text, before.text) == 0) {
                second = &l.hits[i];
            }
        }
        CHECK(fh != NULL && second != NULL);
        if (fh != NULL && second != NULL) {
            CHECK(fh->r.y < second->r.y);
        }
        st.typing = false;
        st.inserting = false;
    }

    /* The task view of the task with steps. */
    wp_open_task(core, s->days[0].parts[2].cards[0].task);
    s = wp_screen_now(core);
    CHECK(s->task != NULL);
    st.last_day = s->days[0].day;
    wpw_layout_build(&l, s, &st, W, H, &M);
    sound(&l, W, H);
    CHECK(l.pane.w == WPW_PANE_W);
    /* Closed menus: their four openers (icon, time of day, date,
       priority), none of their choices. */
    /* And Repeat while the core shows it, and each step's icon. */
    CHECK(s->task_has_repeat_control);
    CHECK(count(&l, WPW_HIT_MENU, 0) == 5 + s->step_count);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_SET_ICON) == 0);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_SET_PRIORITY) == 0);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_PUT_ON_DAY) == 0);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_CLOSE_TASK) == 1);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_DELETE_TASK) == 1);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_DELETE_STEP) == s->step_count);
    CHECK(count(&l, WPW_HIT_START, 0) == 1);
    for (size_t i = 0; i < l.hit_count; i++) {
        if (l.hits[i].kind == WPW_HIT_FIELD && l.hits[i].field.kind == WP_FIELD_TITLE) {
            CHECK(strcmp(l.hits[i].field.item.text, s->task->task.text) == 0);
        }
    }
    /* Each menu open: its choices, on top of what lies under them. */
    st.menu = WPW_MENU_ICON;
    wpw_layout_build(&l, s, &st, W, H, &M);
    sound(&l, W, H);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_SET_ICON) == 12);
    for (size_t i = 0; i < l.hit_count; i++) {
        if (l.hits[i].kind == WPW_HIT_ACTION && l.hits[i].action.kind == WPW_ACT_SET_ICON) {
            CHECK(l.hits[i].arg != NULL && l.hits[i].action.text == NULL && l.hits[i].in_menu);
            CHECK(at_centre(&l, &l.hits[i]) == &l.hits[i]);
        }
    }
    /* Repeat: Never, Every day, Every weekday, Every week, Every month. */
    st.menu = WPW_MENU_REPEAT;
    wpw_layout_build(&l, s, &st, W, H, &M);
    sound(&l, W, H);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_SET_REPEAT) == 5);
    for (int r = 0; r < 5; r++) {
        const wpw_hit *h = find(&l, WPW_ACT_SET_REPEAT, r);
        CHECK(h != NULL && h->in_menu && at_centre(&l, h) == h);
        CHECK(h != NULL && strcmp(h->action.id.text, s->task->task.text) == 0);
    }
    /* A step's icon (3.8): the icons of 10.6, for that step. */
    st.menu = WPW_MENU_STEP_ICON;
    st.menu_step = s->steps[0].step;
    wpw_layout_build(&l, s, &st, W, H, &M);
    sound(&l, W, H);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_SET_STEP_ICON) == 12);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_SET_ICON) == 0);
    for (size_t i = 0; i < l.hit_count; i++) {
        if (l.hits[i].kind == WPW_HIT_ACTION && l.hits[i].action.kind == WPW_ACT_SET_STEP_ICON) {
            CHECK(strcmp(l.hits[i].action.id.text, s->steps[0].step.text) == 0);
            CHECK(l.hits[i].in_menu && at_centre(&l, &l.hits[i]) == &l.hits[i]);
        }
    }
    st.menu = WPW_MENU_PRIO;
    wpw_layout_build(&l, s, &st, W, H, &M);
    sound(&l, W, H);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_SET_PRIORITY) == 4);
    for (int p = 0; p < 4; p++) {
        const wpw_hit *h = find(&l, WPW_ACT_SET_PRIORITY, p);
        CHECK(h != NULL && h->in_menu && at_centre(&l, h) == h);
    }
    st.menu = WPW_MENU_PART;
    wpw_layout_build(&l, s, &st, W, H, &M);
    sound(&l, W, H);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_PUT_ON_TODO) == 1);
    for (int p = 0; p < WP_PART_COUNT; p++) {
        const wpw_hit *h = find(&l, WPW_ACT_PUT_ON_DAY, p);
        CHECK(h != NULL && h->pane && strcmp(h->action.day.text, s->days[0].day.text) == 0);
        CHECK(at_centre(&l, h) == h);
    }
    st.menu = WPW_MENU_DATE;
    wpw_layout_build(&l, s, &st, W, 2 * H, &M);
    sound(&l, W, 2 * H);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_PUT_ON_TODO) == 1);
    CHECK(count(&l, WPW_HIT_MONTH, 0) == 2);
    {
        /* The task is in part 2 of the day shown: every day of its month,
           each into part 2. */
        size_t days = count(&l, WPW_HIT_ACTION, WPW_ACT_PUT_ON_DAY);
        CHECK(days >= 28 && days <= 31);
        const wpw_hit *h = find(&l, WPW_ACT_PUT_ON_DAY, 2);
        CHECK(h != NULL && h->in_menu && at_centre(&l, h) == h);
        CHECK(find(&l, WPW_ACT_PUT_ON_DAY, 0) == NULL);
    }
    st.menu_month = 1;
    wpw_layout_build(&l, s, &st, W, 2 * H, &M);
    sound(&l, W, 2 * H);
    {
        const wpw_hit *h = find(&l, WPW_ACT_PUT_ON_DAY, 2);
        CHECK(h != NULL && strncmp(h->action.day.text, "2027-01-", 8) == 0);
    }
    st.menu = WPW_MENU_NONE;
    st.menu_month = 0;

    /* Steps on cards (10.7): the card of a task with steps has its fold
       control; unfolded, a tick for each step, and the control folds. */
    {
        wp_id folded;
        memset(&folded, 0, sizeof folded);
        size_t nsteps = 0;
        for (int p = 0; p < WP_PART_COUNT; p++) {
            for (size_t i = 0; i < s->days[0].parts[p].card_count; i++) {
                const wp_card *k = &s->days[0].parts[p].cards[i];
                if (k->fold == WP_FOLD_FOLDED && nsteps == 0) {
                    folded = k->task;
                    nsteps = 1;
                }
            }
        }
        CHECK(nsteps == 1);
        wpw_layout_build(&l, s, &st, W, 2 * H, &M);
        size_t unfolds = count(&l, WPW_HIT_ACTION, WPW_ACT_UNFOLD_STEPS);
        CHECK(unfolds >= 1);
        const wpw_hit *u = NULL;
        for (size_t i = 0; i < l.hit_count; i++) {
            if (l.hits[i].kind == WPW_HIT_ACTION && l.hits[i].action.kind == WPW_ACT_UNFOLD_STEPS &&
                strcmp(l.hits[i].action.id.text, folded.text) == 0) {
                u = &l.hits[i];
            }
        }
        CHECK(u != NULL && at_centre(&l, u) == u);
        size_t ticks_before = count(&l, WPW_HIT_ACTION, WPW_ACT_TICK_STEP) +
                              count(&l, WPW_HIT_ACTION, WPW_ACT_UNTICK_STEP);
        CHECK(wp_unfold_steps(core, folded) == WP_OK);
        s = wp_screen_now(core);
        const wp_card *k = NULL;
        for (int p = 0; p < WP_PART_COUNT; p++) {
            for (size_t i = 0; i < s->days[0].parts[p].card_count; i++) {
                if (strcmp(s->days[0].parts[p].cards[i].task.text, folded.text) == 0) {
                    k = &s->days[0].parts[p].cards[i];
                }
            }
        }
        CHECK(k != NULL && k->fold == WP_FOLD_UNFOLDED && k->step_count > 0);
        wpw_layout_build(&l, s, &st, W, 2 * H, &M);
        sound(&l, W, 2 * H);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_UNFOLD_STEPS) == unfolds - 1);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_FOLD_STEPS) == 1);
        size_t ticks_after = count(&l, WPW_HIT_ACTION, WPW_ACT_TICK_STEP) +
                             count(&l, WPW_HIT_ACTION, WPW_ACT_UNTICK_STEP);
        CHECK(k != NULL && ticks_after == ticks_before + k->step_count);
        for (size_t i = 0; i < l.hit_count; i++) {
            const wpw_hit *h = &l.hits[i];
            if (h->kind == WPW_HIT_ACTION &&
                (h->action.kind == WPW_ACT_TICK_STEP || h->action.kind == WPW_ACT_UNTICK_STEP)) {
                CHECK(h->action.id.text[0] == 's' && at_centre(&l, h) == h);
            }
        }
        CHECK(wp_fold_steps(core, folded) == WP_OK);
        s = wp_screen_now(core);
    }

    /* A repeating task's card: the repeat glyph; unfolded, its steps'
       ticks are those of that occurrence (wp_tick_step_of). */
    {
        const wp_card *rk = NULL;
        for (int p = 0; p < WP_PART_COUNT; p++) {
            for (size_t i = 0; i < s->days[0].parts[p].card_count; i++) {
                if (s->days[0].parts[p].cards[i].repeat) {
                    rk = &s->days[0].parts[p].cards[i];
                }
            }
        }
        CHECK(rk != NULL && rk->fold == WP_FOLD_FOLDED);
        wp_id rid = rk != NULL ? rk->task : (wp_id){{0}};
        wpw_layout_build(&l, s, &st, W, 2 * H, &M);
        size_t glyphs = 0;
        for (size_t i = 0; i < l.op_count; i++) {
            glyphs += l.ops[i].kind == WPW_OP_ICON && strcmp(l.ops[i].text, "repeat") == 0;
        }
        CHECK(glyphs >= 1);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_TICK_STEP_OF) == 0);
        CHECK(wp_unfold_steps(core, rid) == WP_OK);
        s = wp_screen_now(core);
        wpw_layout_build(&l, s, &st, W, 2 * H, &M);
        sound(&l, W, 2 * H);
        size_t of = 0;
        for (size_t i = 0; i < l.hit_count; i++) {
            const wpw_hit *h = &l.hits[i];
            if (h->kind == WPW_HIT_ACTION && (h->action.kind == WPW_ACT_TICK_STEP_OF ||
                                              h->action.kind == WPW_ACT_UNTICK_STEP_OF)) {
                CHECK(strcmp(h->action.id.text, rid.text) == 0);
                CHECK(h->action.id2.text[0] == 's' && at_centre(&l, h) == h);
                of++;
            }
        }
        CHECK(of == 2);
        CHECK(wp_fold_steps(core, rid) == WP_OK);
        s = wp_screen_now(core);
    }

    /* The panel. */
    wp_open_panel(core, s->days[0].day);
    s = wp_screen_now(core);
    wpw_layout_build(&l, s, &st, W, H, &M);
    sound(&l, W, H);
    CHECK(s->offer_count > 0);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_MOVE_TO_NEXT_DAY) == s->offer_count);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_CLOSE_PANEL) == 1);

    /* To-do and Settings. */
    wp_show_view(core, WP_VIEW_TODO);
    s = wp_screen_now(core);
    wpw_layout_build(&l, s, &st, W, H, &M);
    sound(&l, W, H);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_PREVIOUS_DAY) == 0);
    CHECK(s->group_count == 4);
    wp_show_view(core, WP_VIEW_SETTINGS);
    s = wp_screen_now(core);
    wpw_layout_build(&l, s, &st, W, H, &M);
    sound(&l, W, H);
    size_t budgets = 0;
    for (size_t i = 0; i < l.hit_count; i++) {
        budgets += l.hits[i].kind == WPW_HIT_FIELD && l.hits[i].field.kind == WP_FIELD_BUDGET &&
                   l.hits[i].number;
    }
    CHECK(budgets == 7);
    CHECK(count(&l, WPW_HIT_PICK_FOLDER, 0) == 1);
    CHECK(count(&l, WPW_HIT_EXPORT, 0) == 1); /* 12.1 */

    /* M4 (docs/PLAN.md, Windows shell M8a): each Move names its offer. */
    wp_show_view(core, WP_VIEW_DAY);
    wp_open_panel(core, wp_screen_now(core)->days[0].day);
    s = wp_screen_now(core);
    wpw_layout_build(&l, s, &st, W, H, &M);
    for (size_t o = 0; o < s->offer_count; o++) {
        size_t hits = 0;
        for (size_t i = 0; i < l.hit_count; i++) {
            const wpw_hit *h = &l.hits[i];
            hits += h->kind == WPW_HIT_ACTION && h->action.kind == WPW_ACT_MOVE_TO_NEXT_DAY &&
                    strcmp(h->action.id.text, s->offers[o].task.text) == 0;
        }
        CHECK(hits == 1);
    }

    /* The three undo lines of 7.5 at once, each Undo naming its task, field
       and stamp as the screen gave them: a length change (on the card),
       a move (top of the day), a delete (bottom of the screen). */
    wp_id moved = s->offers[0].task;
    wp_move_to_next_day(core, moved);
    wp_close_panel(core);
    s = wp_screen_now(core);
    wp_id lengthened = {{0}}, deleted = {{0}};
    for (int p = 0; p < WP_PART_COUNT; p++) {
        for (size_t i = 0; i < s->days[0].parts[p].card_count; i++) {
            const wp_card *k = &s->days[0].parts[p].cards[i];
            if (deleted.text[0] == '\0') {
                deleted = k->task;
            } else if (lengthened.text[0] == '\0') {
                lengthened = k->task;
            }
        }
    }
    CHECK(lengthened.text[0] != '\0');
    wp_open_task(core, lengthened);
    wp_field len = {WP_FIELD_LENGTH, {{0}}, 0};
    wp_field_changed(core, len, "50", NULL);
    wp_field_enter(core, len);
    wp_close_task(core, lengthened);
    wp_delete_task(core, deleted);
    s = wp_screen_now(core);
    wpw_layout_build(&l, s, &st, W, H, &M);
    sound(&l, W, H);
    CHECK(s->days[0].move_undo.text != NULL && s->delete_undo.text != NULL);
    const wp_undo_offer *len_offer = NULL;
    for (int p = 0; p < WP_PART_COUNT; p++) {
        for (size_t i = 0; i < s->days[0].parts[p].card_count; i++) {
            if (s->days[0].parts[p].cards[i].length_undo.text != NULL) {
                len_offer = &s->days[0].parts[p].cards[i].length_undo;
            }
        }
    }
    CHECK(len_offer != NULL);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_UNDO) == 3);
    const wp_undo_offer *offers[3] = {len_offer, &s->days[0].move_undo, &s->delete_undo};
    for (int u = 0; u < 3; u++) {
        size_t hits = 0;
        for (size_t i = 0; i < l.hit_count; i++) {
            const wpw_hit *h = &l.hits[i];
            if (h->kind == WPW_HIT_ACTION && h->action.kind == WPW_ACT_UNDO &&
                h->action.undo_field == offers[u]->field) {
                CHECK(strcmp(h->action.id.text, offers[u]->task.text) == 0);
                CHECK(h->action.stamp.l == offers[u]->stamp.l &&
                      h->action.stamp.c == offers[u]->stamp.c &&
                      strcmp(h->action.stamp.d, offers[u]->stamp.d) == 0);
                CHECK(at_centre(&l, h) == h);
                hits++;
            }
        }
        CHECK(hits == 1);
    }

    /* The update toast (updater.c) sits above the Undo toast, on nothing
       else's place, at every width from the smallest window up. */
    st.update_ready = true;
    for (float w = WPW_MIN_CLIENT_W; w <= W; w += 40) {
        wpw_layout_build(&l, s, &st, w, H, &M);
        sound(&l, w, H);
        CHECK(count(&l, WPW_HIT_RESTART, 0) == 1 && count(&l, WPW_HIT_LATER, 0) == 1);
        const wpw_hit *undo_hit = NULL, *restart = NULL, *later = NULL;
        for (size_t i = 0; i < l.hit_count; i++) {
            const wpw_hit *h = &l.hits[i];
            if (h->kind == WPW_HIT_ACTION && h->action.kind == WPW_ACT_UNDO &&
                h->action.undo_field == s->delete_undo.field) {
                undo_hit = h;
            }
            restart = h->kind == WPW_HIT_RESTART ? h : restart;
            later = h->kind == WPW_HIT_LATER ? h : later;
        }
        CHECK(undo_hit != NULL && restart != NULL && later != NULL);
        if (undo_hit != NULL && restart != NULL && later != NULL) {
            CHECK(at_centre(&l, undo_hit) == undo_hit && at_centre(&l, restart) == restart &&
                  at_centre(&l, later) == later);
            CHECK(restart->r.y + restart->r.h < undo_hit->r.y);
            CHECK(restart->r.x + restart->r.w <= later->r.x);
        }
    }
    st.update_ready = false;
    wpw_layout_build(&l, s, &st, W, H, &M);
    CHECK(count(&l, WPW_HIT_RESTART, 0) == 0 && count(&l, WPW_HIT_LATER, 0) == 0);

    /* Taking each Undo takes its line away. */
    wpw_action undo[3];
    size_t n_undo = 0;
    for (size_t i = 0; i < l.hit_count && n_undo < 3; i++) {
        if (l.hits[i].kind == WPW_HIT_ACTION && l.hits[i].action.kind == WPW_ACT_UNDO) {
            undo[n_undo++] = l.hits[i].action;
        }
    }
    for (size_t i = 0; i < n_undo; i++) {
        wp_undo(core, undo[i].id, undo[i].undo_field, undo[i].stamp);
    }
    s = wp_screen_now(core);
    wpw_layout_build(&l, s, &st, W, H, &M);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_UNDO) == 0);

    /* The opened note (8.5, 8.6, design mtPanel): its note text opens it;
       open, it shows its lines, one "Use N" naming N and one "Keep", and
       the same note text closes it again. */
    {
        const wpw_hit *opener = NULL;
        for (size_t i = 0; i < l.hit_count && opener == NULL; i++) {
            if (l.hits[i].kind == WPW_HIT_ACTION && l.hits[i].action.kind == WPW_ACT_OPEN_NOTE &&
                !l.hits[i].action.flag) {
                opener = &l.hits[i];
            }
        }
        CHECK(opener != NULL);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_USE_USUAL) == 0);
        wp_id noted = opener->action.id;
        CHECK(wp_open_note(core, noted, false) == WP_OK);
        s = wp_screen_now(core);
        CHECK(s->note_use != NULL && s->note_line_count >= 1);
        wpw_layout_build(&l, s, &st, W, H, &M);
        sound(&l, W, H);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_USE_USUAL) == 1);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_KEEP_LENGTH) == 1);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_CLOSE_NOTE) == 1);
        const wpw_hit *use = find(&l, WPW_ACT_USE_USUAL, s->note_minutes);
        CHECK(use != NULL && strcmp(use->action.id.text, noted.text) == 0);
        CHECK(at_centre(&l, use) == use);
        size_t shown = 0;
        for (size_t i = 0; i < l.op_count; i++) {
            const wpw_op *o = &l.ops[i];
            for (size_t j = 0; j < s->note_line_count; j++) {
                shown += o->kind == WPW_OP_TEXT && strcmp(o->text, s->note_lines[j].text) == 0;
            }
        }
        CHECK(shown == s->note_line_count);
        CHECK(strncmp(s->note_lines[0].text, "Last three times: ", 18) == 0);
        CHECK(wp_close_note(core, noted) == WP_OK);
        s = wp_screen_now(core);
        wpw_layout_build(&l, s, &st, W, H, &M);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_USE_USUAL) == 0);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_CLOSE_NOTE) == 0);
    }

    /* The top bar at every width from the smallest window up (fit.h): each
       control once, none on another, each takes a click at its centre;
       a second line only when the window is narrow. */
    s = wp_screen_now(core);
    for (int docked = 0; docked < 2; docked++) {
        for (int v = 0; v < WPW_DAYS_COUNT; v++) {
            st.sidebar = docked;
            st.drawer = false;
            st.days_view = v;
            for (int iw = WPW_MIN_CLIENT_W; iw <= 1700; iw += 3) {
                float w = (float)iw;
                wpw_layout_build(&l, s, &st, w, H, &M);
                sound(&l, w, H);
                const wpw_hit *bar[16];
                size_t n = 0;
                for (size_t i = 0; i < l.hit_count && n < 16; i++) {
                    const wpw_hit *h = &l.hits[i];
                    wpw_action_kind k = h->action.kind;
                    if (h->kind == WPW_HIT_SIDEBAR || h->kind == WPW_HIT_THEME ||
                        h->kind == WPW_HIT_DAYS ||
                        (h->kind == WPW_HIT_ACTION &&
                         (k == WPW_ACT_PREVIOUS_DAY || k == WPW_ACT_NEXT_DAY ||
                          k == WPW_ACT_TODAY || k == WPW_ACT_SHOW_VIEW ||
                          (k == WPW_ACT_OPEN_ADD && h->r.y < WPW_TOPBAR_H)))) {
                        bar[n++] = h;
                    }
                }
                CHECK(n == 8 + WPW_DAYS_COUNT);
                for (size_t i = 0; i < n; i++) {
                    CHECK(at_centre(&l, bar[i]) == bar[i]);
                    CHECK(bar[i]->r.x >= l.sidebar_docked * l.sidebar.w);
                    for (size_t j = i + 1; j < n; j++) {
                        wpw_rect a = bar[i]->r, b = bar[j]->r;
                        CHECK(a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y ||
                              b.y + b.h <= a.y);
                    }
                }
                if (iw >= 1280) {
                    CHECK(bar[0]->r.y + bar[0]->r.h < WPW_TOPBAR_H); /* the design's one line */
                }
            }
        }
    }
    /* 4.5, Desktop.dc.html: the suggested tasks at the foot of the sidebar, each with its "+"
       naming its title and reason; once added a check that takes it back (3.11); the refresh
       button shows the other page. */
    {
        const float TALL = 2400; /* room for the whole To-do list the checks above left */
        st.sidebar = true;
        CHECK(wp_show_view(core, WP_VIEW_DAY) == WP_OK);
        s = wp_screen_now(core);
        CHECK(s->suggestion_count == WP_SUGGESTED_PAGE);
        wpw_layout_build(&l, s, &st, W, TALL, &M);
        sound(&l, W, TALL);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_ADD_SUGGESTION) == s->suggestion_count);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_TAKE_BACK_SUGGESTION) == 0);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_SHOW_OTHER_SUGGESTIONS) == 1);
        const wpw_hit *add = find(&l, WPW_ACT_ADD_SUGGESTION, 0);
        CHECK(add != NULL && at_centre(&l, add) == add);
        CHECK(add->r.x + add->r.w <= l.sidebar.x + l.sidebar.w);
        CHECK(add->r.y + add->r.h > TALL - 300); /* at the foot of the sidebar (margin-top: auto) */
        CHECK(strcmp(add->arg, s->suggestions[0].title) == 0 &&
              strcmp(add->arg2, s->suggestions[0].reason) == 0);
        char first[64];
        snprintf(first, sizeof first, "%s", s->suggestions[0].title);
        CHECK(wp_add_suggestion(core, add->arg, add->arg2) == WP_OK);
        s = wp_screen_now(core);
        CHECK(s->suggestions[0].added);
        wpw_layout_build(&l, s, &st, W, TALL, &M);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_TAKE_BACK_SUGGESTION) == 1);
        CHECK(wp_show_other_suggestions(core) == WP_OK);
        s = wp_screen_now(core);
        CHECK(strcmp(s->suggestions[0].title, first) != 0 && !s->suggestions[0].added);
        /* Folder unavailable (can_edit false): shown, but "+" does nothing. */
        wp_screen ro = *s;
        ro.can_edit = false;
        wpw_layout_build(&l, &ro, &st, W, TALL, &M);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_ADD_SUGGESTION) == 0);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_SHOW_OTHER_SUGGESTIONS) == 1);
        /* The To-do view: under the list. */
        CHECK(wp_show_view(core, WP_VIEW_TODO) == WP_OK);
        s = wp_screen_now(core);
        wpw_layout_build(&l, s, &st, W, TALL, &M);
        sound(&l, W, TALL);
        CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_ADD_SUGGESTION) >= 1);
    }

    /* The Month view (10.9): the bar's arrows, Today and switch act on the month; every place
       of the grid shows its day, every chip its task, and each takes its own click; the To-do
       list is beside it; a place takes a dragged card. */
    st.sidebar = true;
    st.menu = WPW_MENU_NONE;
    CHECK(wp_show_view(core, WP_VIEW_MONTH) == WP_OK);
    s = wp_screen_now(core);
    CHECK(s->view == WP_VIEW_MONTH && s->month_day_count % 7 == 0 && s->month_day_count >= 28);
    for (int iw = WPW_MIN_CLIENT_W; iw <= 1700; iw += 37) {
        wpw_layout_build(&l, s, &st, (float)iw, H, &M);
        sound(&l, (float)iw, H);
    }
    wpw_layout_build(&l, s, &st, W, 1400, &M);
    sound(&l, W, 1400);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_PREVIOUS_MONTH) == 1);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_NEXT_MONTH) == 1);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_THIS_MONTH) == 1);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_PREVIOUS_DAY) == 0);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_SHOW_DAY) == s->month_day_count);
    CHECK(l.sidebar.w > 0);
    size_t chips = 0, month_drops = 0;
    for (size_t i = 0; i < s->month_day_count; i++) {
        chips += s->month_days[i].chip_count;
    }
    CHECK(chips > 0);
    for (size_t i = 0; i < l.hit_count; i++) {
        const wpw_hit *h = &l.hits[i];
        if (h->kind == WPW_HIT_ACTION &&
            (h->action.kind == WPW_ACT_SHOW_DAY || h->action.kind == WPW_ACT_OPEN_TASK)) {
            /* A place takes the click beside its number, a chip anywhere on it. */
            bool place = h->action.kind == WPW_ACT_SHOW_DAY;
            CHECK(wpw_layout_hit(&l, place ? h->r.x + h->r.w - 8 : h->r.x + h->r.w / 2,
                                 place ? h->r.y + 10 : h->r.y + h->r.h / 2) == h);
        }
    }
    for (size_t i = 0; i < l.drop_count; i++) {
        month_drops += l.drops[i].kind == WPW_DROP_MONTH;
    }
    CHECK(month_drops == s->month_day_count);
    {
        /* A chip dropped on another day goes there in its own part; on its own day, nothing. */
        const wpw_drag_source *chip = NULL;
        for (size_t i = 0; i < l.source_count && chip == NULL; i++) {
            chip = l.sources[i].chip ? &l.sources[i] : NULL;
        }
        CHECK(chip != NULL);
        const wpw_drop *other = NULL, *own = NULL;
        for (size_t i = 0; chip != NULL && i < l.drop_count; i++) {
            const wpw_drop *dp = &l.drops[i];
            if (dp->kind == WPW_DROP_MONTH) {
                if (strcmp(dp->day.text, chip->day.text) == 0) {
                    own = dp;
                } else if (other == NULL) {
                    other = dp;
                }
            }
        }
        CHECK(own != NULL && other != NULL);
        if (chip != NULL && own != NULL && other != NULL) {
            wpw_drag dg = {WPW_DRAG_DRAGGING, false, chip->id, 0, 0, 0, 0, 0, 0};
            dg.x = other->r.x + other->r.w / 2;
            dg.y = other->r.y + other->r.h / 2;
            wpw_drag_overlay(&l, &dg);
            CHECK(l.drop_ok && l.drop_action.kind == WPW_ACT_PUT_ON_DAY &&
                  strcmp(l.drop_action.day.text, other->day.text) == 0 &&
                  l.drop_action.n == chip->part);
            dg.x = own->r.x + own->r.w / 2;
            dg.y = own->r.y + own->r.h / 2;
            wpw_drag_overlay(&l, &dg);
            CHECK(!l.drop_ok);
        }
    }
    /* The month moves; Today comes back to it. */
    char month0[11];
    memcpy(month0, s->month.text, sizeof month0);
    CHECK(wp_show_next_month(core) == WP_OK);
    s = wp_screen_now(core);
    CHECK(strcmp(s->month.text, month0) > 0);
    CHECK(wp_show_this_month(core) == WP_OK);
    s = wp_screen_now(core);
    CHECK(strcmp(s->month.text, month0) == 0);

    /* The add sheet (3.12) from the Month view: in the pane, Save disabled until a title is
       typed, every menu of it opens and offers its choices, Save adds the task. */
    wp_day on = s->month_days[10].day;
    CHECK(wp_open_add(core, &on, 2) == WP_OK);
    s = wp_screen_now(core);
    CHECK(s->add != NULL && s->add->on_day && s->add->part == 2);
    wpw_layout_build(&l, s, &st, W, H, &M);
    sound(&l, W, H);
    CHECK(l.pane.w > 0);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_ADD_SAVE) == 0);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_ADD_CANCEL) == 2);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_OPEN_ADD) == 0); /* it is open */
    CHECK(count(&l, WPW_HIT_START, 0) == 1);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_FIELD_CHANGED) == 4); /* the quick lengths */
    wp_field title = {WP_FIELD_ADD_TITLE, {{0}}, 0};
    CHECK(wp_field_changed(core, title, "Plan the trip", NULL) == WP_OK);
    wp_field step = {WP_FIELD_ADD_STEP, {{0}}, 0};
    CHECK(wp_field_changed(core, step, "Book", NULL) == WP_OK);
    CHECK(wp_field_enter(core, step) == WP_OK);
    s = wp_screen_now(core);
    CHECK(s->add->can_save && s->add->step_count == 1);
    static const int menus[4] = {WPW_MENU_ICON, WPW_MENU_PART, WPW_MENU_DATE, WPW_MENU_PRIO};
    static const wpw_action_kind offered[4] = {WPW_ACT_ADD_SET_ICON, WPW_ACT_ADD_PUT_ON_DAY,
                                               WPW_ACT_ADD_PUT_ON_DAY, WPW_ACT_ADD_SET_PRIORITY};
    static const size_t wanted[4] = {12, WP_PART_COUNT, 28, 4};
    for (int m = 0; m < 4; m++) {
        st.menu = menus[m];
        wpw_layout_build(&l, s, &st, W, H, &M);
        sound(&l, W, H);
        CHECK(count(&l, WPW_HIT_ACTION, offered[m]) >= wanted[m]);
    }
    st.menu = WPW_MENU_NONE;
    wpw_layout_build(&l, s, &st, W, H, &M);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_ADD_SAVE) == 2);
    CHECK(count(&l, WPW_HIT_ACTION, WPW_ACT_ADD_DELETE_STEP) == 1);
    const wpw_hit *save = find(&l, WPW_ACT_ADD_SAVE, 0);
    CHECK(save != NULL && at_centre(&l, save) == save);
    CHECK(wp_add_save(core) == WP_OK);
    s = wp_screen_now(core);
    CHECK(s->add == NULL);
    bool added = false;
    for (size_t i = 0; i < s->month_day_count; i++) {
        for (size_t k = 0; k < s->month_days[i].chip_count; k++) {
            added = added || strcmp(s->month_days[i].chips[k].title, "Plan the trip") == 0;
        }
    }
    CHECK(added);
    wpw_layout_free(&l);
    wp_close(core);

    /* Days and times at their edges. */
    wp_day d = {"2026-12-31"}, out;
    CHECK(wpw_day_add(d, 1, &out) && strcmp(out.text, "2027-01-01") == 0);
    CHECK(wpw_day_add(d, -365, &out) && strcmp(out.text, "2025-12-31") == 0);
    wp_day leap = {"2028-02-28"};
    CHECK(wpw_day_add(leap, 1, &out) && strcmp(out.text, "2028-02-29") == 0);
    wp_day last = {"9999-12-31"}, first = {"1970-01-01"};
    CHECK(wpw_day_add(last, 1, &out) && strcmp(out.text, "9999-12-31") == 0);
    CHECK(wpw_day_add(first, -1, &out) && strcmp(out.text, "1970-01-01") == 0);
    wp_day bad = {"2026-1-01"}, none = {""};
    CHECK(!wpw_day_add(bad, 1, &out) && !wpw_day_add(none, 0, &out));
    int m = -1;
    CHECK(wpw_parse_time("9:30", &m) && m == 570);
    CHECK(wpw_parse_time("09:30", &m) && m == 570);
    CHECK(wpw_parse_time("00:00", &m) && m == 0);
    CHECK(wpw_parse_time(" 23:59 ", &m) && m == 1439);
    const char *wrong[] = {"24:00", "9:3", "930", "", ":30", "12:60", "123:00", "9:30x", "a:bc"};
    for (size_t i = 0; i < sizeof wrong / sizeof wrong[0]; i++) {
        CHECK(!wpw_parse_time(wrong[i], &m));
    }
    CHECK(!wpw_parse_time(NULL, &m));
    CHECK_DONE();
}
