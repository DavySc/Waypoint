/* The shell's core thread on the real core (WPW_CORE=core), with the
   harness's fake host (harness/fakes/c): a new device opens on an empty
   Day view, and input typed through the queue (the way main.c and the
   smoke test send it) comes back on the screens the UI is given: tasks,
   a length, a step, a to-do.  Each screen is laid out too.  Under
   AddressSanitizer and ThreadSanitizer in CI. */
#include "check.h"
#include "core_thread.h"
#include "fakes.h"
#include "ui.h"

#include <stdlib.h>
#include <string.h>

typedef struct waiter {
    wpw_lock lock;
    int wakes;
} waiter;

static void wake(void *ctx)
{
    waiter *w = ctx;
    wpw_lock_take(&w->lock);
    w->wakes++;
    wpw_lock_signal(&w->lock);
    wpw_lock_give(&w->lock);
}

static int64_t far_away(void *ctx)
{
    (void)ctx;
    return 3600000;
}

static float fake_width(void *ctx, wpw_font f, const char *t)
{
    (void)ctx, (void)f;
    return 7.0f * (float)strlen(t);
}

static float fake_height(void *ctx, wpw_font f, const char *t, float w)
{
    (void)ctx, (void)f, (void)t, (void)w;
    return 20.0f;
}

static const wpw_measure M = {NULL, fake_height, fake_width};

/* 12.1: the file the core thread wrote, kept here (core thread only, read
   after the screen that reports it). */
static char written[8192];
static size_t written_len;

static bool write_file(void *ctx, const char *where, const char *data, size_t len)
{
    (void)ctx;
    if (strcmp(where, "fail") == 0 || len > sizeof written) {
        return false;
    }
    memcpy(written, data, len);
    written_len = len;
    return true;
}

/* The newest screen once one with at least `seq` came (TEST-9). */
static wpw_snapshot *screen_after(wpw_bridge *b, waiter *w, uint64_t seq)
{
    int64_t until = wpw_monotonic_ms() + 20000;
    for (;;) {
        wpw_snapshot *s = wpw_bridge_take_screen(b);
        if (s != NULL && s->seq >= seq) {
            return s;
        }
        wpw_snapshot_free(s);
        int64_t left = until - wpw_monotonic_ms();
        if (left <= 0) {
            return NULL;
        }
        wpw_lock_take(&w->lock);
        if (w->wakes == 0) {
            wpw_lock_wait(&w->lock, left);
        }
        w->wakes = 0;
        wpw_lock_give(&w->lock);
    }
}

static uint64_t last;

static void post(wpw_bridge *b, wpw_action *a)
{
    uint64_t seq = wpw_bridge_post(b, a);
    CHECK(seq != 0);
    last = seq;
}

static void act(wpw_bridge *b, wpw_action_kind kind, int n, wp_id id)
{
    wpw_action a;
    memset(&a, 0, sizeof a);
    a.kind = kind;
    a.n = n;
    a.id = id;
    post(b, &a);
}

static void export_to(wpw_bridge *b, const char *where)
{
    wpw_action a;
    memset(&a, 0, sizeof a);
    a.kind = WPW_ACT_EXPORT;
    a.text = malloc(strlen(where) + 1);
    CHECK(a.text != NULL);
    strcpy(a.text, where);
    post(b, &a);
}

/* Typing `text` into a field and pressing Enter. */
static void type(wpw_bridge *b, wp_field_kind kind, int index, const char *text)
{
    wpw_action a;
    memset(&a, 0, sizeof a);
    a.kind = WPW_ACT_FIELD_CHANGED;
    a.field.kind = kind;
    a.field.index = index;
    a.text = malloc(strlen(text) + 1);
    CHECK(a.text != NULL);
    strcpy(a.text, text);
    post(b, &a);
    memset(&a, 0, sizeof a);
    a.kind = WPW_ACT_FIELD_ENTER;
    a.field.kind = kind;
    a.field.index = index;
    post(b, &a);
}

static const wp_card *card_titled(const wp_screen *s, const char *title)
{
    for (int p = 0; p < WP_PART_COUNT; p++) {
        for (size_t i = 0; i < s->days[0].parts[p].card_count; i++) {
            if (strcmp(s->days[0].parts[p].cards[i].title, title) == 0) {
                return &s->days[0].parts[p].cards[i];
            }
        }
    }
    for (size_t g = 0; g < s->group_count; g++) {
        for (size_t i = 0; i < s->groups[g].card_count; i++) {
            if (strcmp(s->groups[g].cards[i].title, title) == 0) {
                return &s->groups[g].cards[i];
            }
        }
    }
    return NULL;
}

static void lay_out(const wp_screen *s)
{
    wpw_layout l;
    wpw_layout_init(&l);
    wpw_ui_state st;
    memset(&st, 0, sizeof st);
    wpw_layout_build(&l, s, &st, 1280, 900, &M);
    CHECK(!l.failed && l.op_count > 0);
    wpw_layout_free(&l);
}

int main(void)
{
    waiter w;
    wpw_lock_init(&w.lock);
    w.wakes = 0;
    wp_fake fake;
    wp_fake_init(&fake, ":memory:", 7);

    wpw_core_thread t;
    memset(&t, 0, sizeof t);
    t.host = *wp_fake_host(&fake);
    t.bridge = wpw_bridge_new(wake, &w);
    t.ms_to_next_date = far_away;
    t.write_file = write_file;
    CHECK(t.bridge != NULL && wpw_core_thread_start(&t));

    /* A new device: the Day view on today, nothing on it. */
    wpw_snapshot *s = screen_after(t.bridge, &w, 0);
    CHECK(s != NULL && s->status == WP_OK);
    CHECK(s->screen.view == WP_VIEW_DAY && s->screen.can_edit);
    for (int p = 0; p < WP_PART_COUNT; p++) {
        CHECK(s->screen.days[0].parts[p].card_count == 0);
    }
    lay_out(&s->screen);
    wpw_snapshot_free(s);

    /* Tasks typed into the parts of the day. */
    type(t.bridge, WP_FIELD_CREATE_TASK, WP_PART_MORNING, "Write the weekly plan");
    type(t.bridge, WP_FIELD_CREATE_TASK, WP_PART_AFTERNOON, "Call the bank");
    s = screen_after(t.bridge, &w, last);
    CHECK(s != NULL && s->status == WP_OK);
    CHECK(s->screen.days[0].parts[WP_PART_MORNING].card_count == 1);
    CHECK(s->screen.days[0].parts[WP_PART_AFTERNOON].card_count == 1);
    const wp_card *k = card_titled(&s->screen, "Write the weekly plan");
    CHECK(k != NULL);
    wp_id task = k->task;
    lay_out(&s->screen);
    wpw_snapshot_free(s);

    /* Its task view: a length and a step. */
    act(t.bridge, WPW_ACT_OPEN_TASK, 0, task);
    type(t.bridge, WP_FIELD_LENGTH, 0, "45");
    type(t.bridge, WP_FIELD_CREATE_STEP, 0, "Look at last week");
    s = screen_after(t.bridge, &w, last);
    CHECK(s != NULL && s->status == WP_OK);
    CHECK(s->screen.task != NULL && strcmp(s->screen.task->task.text, task.text) == 0);
    CHECK(s->screen.step_count == 1);
    CHECK(s->screen.step_count == 0 ||
          strcmp(s->screen.steps[0].title.content, "Look at last week") == 0);
    CHECK(strcmp(s->screen.task_length.content, "45") == 0);
    lay_out(&s->screen);
    wpw_snapshot_free(s);

    /* The To-do list. */
    act(t.bridge, WPW_ACT_CLOSE_TASK, 0, task);
    act(t.bridge, WPW_ACT_SHOW_VIEW, WP_VIEW_TODO, (wp_id){{0}});
    type(t.bridge, WP_FIELD_CREATE_TODO, 0, "Renew the passport");
    s = screen_after(t.bridge, &w, last);
    CHECK(s != NULL && s->status == WP_OK);
    CHECK(s->screen.view == WP_VIEW_TODO && s->screen.group_count >= 1);
    lay_out(&s->screen);
    wpw_snapshot_free(s);

    /* Settings, then back to the day: the tasks are still there. */
    act(t.bridge, WPW_ACT_SHOW_VIEW, WP_VIEW_SETTINGS, (wp_id){{0}});
    s = screen_after(t.bridge, &w, last);
    CHECK(s != NULL && s->screen.view == WP_VIEW_SETTINGS && s->screen.folder != NULL);
    lay_out(&s->screen);
    wpw_snapshot_free(s);
    act(t.bridge, WPW_ACT_SHOW_VIEW, WP_VIEW_DAY, (wp_id){{0}});
    s = screen_after(t.bridge, &w, last);
    CHECK(s != NULL && card_titled(&s->screen, "Call the bank") != NULL);
    /* The To-do card's "Today": the core thread puts it on today's
       Anytime, today as the host's clock reads it (the Day view is on
       today, so it shows there). */
    k = card_titled(&s->screen, "Renew the passport");
    CHECK(k != NULL);
    wp_id todo = k != NULL ? k->task : (wp_id){{0}};
    wpw_snapshot_free(s);
    act(t.bridge, WPW_ACT_PUT_ON_TODAY, 0, todo);
    s = screen_after(t.bridge, &w, last);
    CHECK(s != NULL && s->status == WP_OK);
    CHECK(s->screen.days[0].parts[WP_PART_ANYTIME].card_count == 1);
    CHECK(s->screen.days[0].parts[WP_PART_ANYTIME].card_count == 0 ||
          strcmp(s->screen.days[0].parts[WP_PART_ANYTIME].cards[0].task.text, todo.text) == 0);
    for (size_t g = 0; g < s->screen.group_count; g++) {
        for (size_t i = 0; i < s->screen.groups[g].card_count; i++) {
            CHECK(strcmp(s->screen.groups[g].cards[i].task.text, todo.text) != 0);
        }
    }
    lay_out(&s->screen);
    wpw_snapshot_free(s);

    /* The To-do card's delete (SPEC 10.7), with no task view open: the
       task leaves the list. */
    type(t.bridge, WP_FIELD_CREATE_TODO, 2, "Water the plants");
    s = screen_after(t.bridge, &w, last);
    CHECK(s != NULL && s->status == WP_OK && s->screen.task == NULL);
    k = s != NULL ? card_titled(&s->screen, "Water the plants") : NULL;
    CHECK(k != NULL);
    wp_id gone = k != NULL ? k->task : (wp_id){{0}};
    wpw_snapshot_free(s);
    act(t.bridge, WPW_ACT_DELETE_TASK, 0, gone);
    s = screen_after(t.bridge, &w, last);
    CHECK(s != NULL && s->status == WP_OK && card_titled(&s->screen, "Water the plants") == NULL);
    lay_out(&s->screen);
    wpw_snapshot_free(s);

    /* Settings "Export…" (12.1): the core thread writes the export text
       and the next screen says it did; a write that fails says so too. */
    export_to(t.bridge, "Waypoint.csv");
    uint64_t exported = last;
    s = screen_after(t.bridge, &w, last);
    CHECK(s != NULL && s->export_seq == exported && s->export_ok);
    CHECK(written_len > 3 && memcmp(written, "\xEF\xBB\xBFtype,id,task,title", 21) == 0);
    {
        const char *want = ",Write the weekly plan,";
        bool found = false;
        for (size_t i = 0; i + strlen(want) <= written_len && !found; i++) {
            found = memcmp(written + i, want, strlen(want)) == 0;
        }
        CHECK(found);
    }
    wpw_snapshot_free(s);
    export_to(t.bridge, "fail");
    exported = last;
    s = screen_after(t.bridge, &w, last);
    CHECK(s != NULL && s->export_seq == exported && !s->export_ok);
    wpw_snapshot_free(s);

    act(t.bridge, WPW_ACT_QUIT, 0, (wp_id){{0}});
    wpw_core_thread_join(&t);
    wpw_bridge_free(t.bridge);
    wp_fake_free(&fake);
    wpw_lock_free(&w.lock);
    CHECK_DONE();
}
