/* The core thread against the stub core: the first screen comes without
   an action, each action is applied in order and is followed by a screen
   that carries its number, and an exit status reaches the UI as an exit
   screen.  Under ThreadSanitizer in CI. */
#include "check.h"
#include "core_thread.h"
#include "fake_host.h"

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

/* The newest screen once one with at least `seq` came (TEST-9: waits on
   the wake, never sleeps and hopes). */
static wpw_snapshot *screen_after(wpw_bridge *b, waiter *w, uint64_t seq)
{
    int64_t until = wpw_monotonic_ms() + 10000;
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

static uint64_t post(wpw_bridge *b, wpw_action_kind kind, int n)
{
    wpw_action a;
    memset(&a, 0, sizeof a);
    a.kind = kind;
    a.n = n;
    return wpw_bridge_post(b, &a);
}

static char *dup_str(const char *s)
{
    char *t = malloc(strlen(s) + 1);
    strcpy(t, s);
    return t;
}

static const char *watched(void *ctx)
{
    (void)ctx;
    return "C:\\Sync\\Waypoint";
}

static bool no_lock(void *ctx)
{
    (void)ctx;
    return false;
}

int main(void)
{
    waiter w;
    wpw_lock_init(&w.lock);
    w.wakes = 0;
    wpw_bridge *b = wpw_bridge_new(wake, &w);
    wpw_core_thread t;
    memset(&t, 0, sizeof t);
    t.host = fake_host();
    t.bridge = b;
    t.ms_to_next_date = far_away;
    t.watch_folder = watched;
    strcpy(t.device_name, "Office PC"); /* 1.15: given after wp_open */
    CHECK(wpw_core_thread_start(&t));

    wpw_snapshot *s = screen_after(b, &w, 0);
    CHECK(s != NULL && s->status == WP_OK && s->screen.view == WP_VIEW_DAY);
    /* Each screen carries the folder to watch (1.8), copied into its block. */
    CHECK(s != NULL && s->watch_folder != NULL && strcmp(s->watch_folder, watched(NULL)) == 0);
    CHECK(s != NULL && strcmp(s->screen.days[0].date, "7 December 2026") == 0);
    wpw_snapshot_free(s);

    uint64_t n = post(b, WPW_ACT_SHOW_VIEW, WP_VIEW_SETTINGS);
    s = screen_after(b, &w, n);
    CHECK(s != NULL && s->screen.this_device != NULL &&
          strcmp(s->screen.this_device, "This device: Office PC") == 0);
    wpw_snapshot_free(s);

    n = post(b, WPW_ACT_SHOW_VIEW, WP_VIEW_TODO);
    s = screen_after(b, &w, n);
    CHECK(s != NULL && s->screen.view == WP_VIEW_TODO && s->seq == n);
    size_t before = 0;
    for (size_t g = 0; s != NULL && g < s->screen.group_count; g++) {
        before += s->screen.groups[g].card_count;
    }
    wpw_snapshot_free(s);

    /* Input then Enter in the To-do view's field: one more task. */
    wpw_action a;
    memset(&a, 0, sizeof a);
    a.kind = WPW_ACT_FIELD_CHANGED;
    a.field.kind = WP_FIELD_CREATE_TODO;
    a.text = dup_str("Water the plants");
    post(b, WPW_ACT_COUNT, 0); /* an unknown kind is nothing */
    wpw_bridge_post(b, &a);
    memset(&a, 0, sizeof a);
    a.kind = WPW_ACT_FIELD_ENTER;
    a.field.kind = WP_FIELD_CREATE_TODO;
    n = wpw_bridge_post(b, &a);
    s = screen_after(b, &w, n);
    size_t after = 0;
    bool found = false;
    for (size_t g = 0; s != NULL && g < s->screen.group_count; g++) {
        after += s->screen.groups[g].card_count;
        for (size_t i = 0; i < s->screen.groups[g].card_count; i++) {
            found = found || strcmp(s->screen.groups[g].cards[i].title, "Water the plants") == 0;
        }
    }
    CHECK(after == before + 1 && found);
    wpw_snapshot_free(s);

    /* Enter in the field of a "+" between two cards (ui.h): the new task
       lies between them, and no undo is on offer for it. */
    n = post(b, WPW_ACT_SHOW_VIEW, WP_VIEW_DAY);
    s = screen_after(b, &w, n);
    int part = -1;
    wp_id second;
    memset(&second, 0, sizeof second);
    for (int p = 0; s != NULL && p < WP_PART_COUNT && part < 0; p++) {
        if (s->screen.days[0].parts[p].card_count >= 2) {
            part = p;
            second = s->screen.days[0].parts[p].cards[1].task;
        }
    }
    CHECK(part >= 0);
    wpw_snapshot_free(s);
    memset(&a, 0, sizeof a);
    a.kind = WPW_ACT_FIELD_CHANGED;
    a.field.kind = WP_FIELD_CREATE_TASK;
    a.field.index = part;
    a.text = dup_str("Stretch");
    wpw_bridge_post(b, &a);
    memset(&a, 0, sizeof a);
    a.kind = WPW_ACT_FIELD_ENTER;
    a.field.kind = WP_FIELD_CREATE_TASK;
    a.field.index = part;
    a.flag = true;
    a.id2 = second;
    n = wpw_bridge_post(b, &a);
    s = screen_after(b, &w, n);
    CHECK(s != NULL && part >= 0 && s->screen.days[0].parts[part].card_count >= 3);
    if (s != NULL && part >= 0 && s->screen.days[0].parts[part].card_count >= 3) {
        const wp_part *pt = &s->screen.days[0].parts[part];
        CHECK(strcmp(pt->cards[1].title, "Stretch") == 0);
        CHECK(strcmp(pt->cards[2].task.text, second.text) == 0);
        CHECK(s->screen.days[0].move_undo.text == NULL);
    }
    wpw_snapshot_free(s);

    post(b, WPW_ACT_QUIT, 0);
    wpw_core_thread_join(&t);
    wpw_bridge_free(b);

    /* Another process holds the lock (1.13): an exit screen, then QUIT. */
    b = wpw_bridge_new(wake, &w);
    memset(&t, 0, sizeof t);
    t.host = fake_host();
    t.host.private_storage.take_lock = no_lock;
    t.bridge = b;
    t.ms_to_next_date = far_away;
    CHECK(wpw_core_thread_start(&t));
    s = screen_after(b, &w, 0);
    CHECK(s != NULL && s->status == WP_EXIT_ALREADY_RUNNING && s->exit_message == NULL);
    wpw_snapshot_free(s);
    post(b, WPW_ACT_TICK, 0); /* ignored: the core is gone */
    post(b, WPW_ACT_QUIT, 0);
    wpw_core_thread_join(&t);
    wpw_bridge_free(b);
    wpw_lock_free(&w.lock);
    CHECK_DONE();
}
