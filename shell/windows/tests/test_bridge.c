/* The two queues (bridge.h) between a UI thread and a core thread: every
   action arrives once, in order, with its number; screens are replaced,
   never queued; a wake follows every put.  Run under ThreadSanitizer
   (STYLE.md ARCH-3 item 6). */
#include "bridge.h"
#include "check.h"
#include "plat_thread.h"

#include <string.h>

#define ACTIONS 20000

typedef struct wakes {
    wpw_lock lock;
    int count;
} wakes;

static void wake(void *ctx)
{
    wakes *w = ctx;
    wpw_lock_take(&w->lock);
    w->count++;
    wpw_lock_signal(&w->lock);
    wpw_lock_give(&w->lock);
}

typedef struct consumer {
    wpw_bridge *bridge;
    int got;
    int bad;
} consumer;

static void consume(void *arg)
{
    consumer *c = arg;
    uint64_t expect = 1;
    for (;;) {
        wpw_action a;
        uint64_t seq = 0;
        if (!wpw_bridge_next(c->bridge, 1000, &a, &seq)) {
            continue;
        }
        if (a.kind == WPW_ACT_QUIT) {
            wpw_action_free(&a);
            return;
        }
        /* In order, numbered from 1, with the text that was posted. */
        char want[32];
        snprintf(want, sizeof want, "%llu", (unsigned long long)seq);
        if (seq != expect || a.n != (int)seq || a.text == NULL || strcmp(a.text, want) != 0) {
            c->bad++;
        }
        expect++;
        c->got++;
        wpw_action_free(&a);
        if (c->got % 1000 == 0) {
            wp_screen s;
            memset(&s, 0, sizeof s);
            wpw_bridge_put_screen(c->bridge, wpw_snapshot_copy(&s, seq));
        }
    }
}

int main(void)
{
    wakes w;
    wpw_lock_init(&w.lock);
    w.count = 0;
    wpw_bridge *b = wpw_bridge_new(wake, &w);
    CHECK(b != NULL);

    /* Before any screen: none to take; a timeout with nothing queued. */
    CHECK(wpw_bridge_take_screen(b) == NULL);
    wpw_action a;
    uint64_t seq;
    CHECK(!wpw_bridge_next(b, 0, &a, &seq));
    CHECK(!wpw_bridge_next(b, 20, &a, &seq));

    consumer c = {b, 0, 0};
    wpw_thread t;
    CHECK(wpw_thread_start(&t, consume, &c));
    uint64_t last_screen = 0;
    int screens = 0;
    for (int i = 1; i <= ACTIONS; i++) {
        wpw_action act;
        memset(&act, 0, sizeof act);
        act.kind = WPW_ACT_TICK;
        act.n = i;
        act.text = malloc(32);
        snprintf(act.text, 32, "%d", i);
        uint64_t s = wpw_bridge_post(b, &act);
        CHECK(s == (uint64_t)i);
        CHECK(act.text == NULL); /* moved into the queue */
        wpw_snapshot *snap = wpw_bridge_take_screen(b);
        if (snap != NULL) {
            /* Newer than the last one taken: a replaced screen is never
               delivered after a newer one. */
            CHECK(snap->seq > last_screen);
            last_screen = snap->seq;
            screens++;
            wpw_snapshot_free(snap);
        }
    }
    wpw_action quit;
    memset(&quit, 0, sizeof quit);
    quit.kind = WPW_ACT_QUIT;
    CHECK(wpw_bridge_post(b, &quit) == ACTIONS + 1);
    wpw_thread_join(t);
    CHECK(c.got == ACTIONS);
    CHECK(c.bad == 0);
    wpw_snapshot *snap = wpw_bridge_take_screen(b);
    if (snap != NULL) {
        CHECK(snap->seq > last_screen);
        last_screen = snap->seq;
        screens++;
        wpw_snapshot_free(snap);
    }
    /* The last put screen is the one left, whatever was replaced. */
    CHECK(last_screen == ACTIONS);
    CHECK(screens >= 1);
    wpw_lock_take(&w.lock);
    CHECK(w.count == ACTIONS / 1000);
    wpw_lock_give(&w.lock);

    /* Left in the queue at the end: freed with the bridge (ASan). */
    wpw_action left;
    memset(&left, 0, sizeof left);
    left.text = malloc(8);
    left.text2 = malloc(8);
    wpw_bridge_post(b, &left);
    wp_screen s;
    memset(&s, 0, sizeof s);
    wpw_bridge_put_screen(b, wpw_snapshot_copy(&s, 1));
    wpw_bridge_free(b);
    wpw_lock_free(&w.lock);
    CHECK_DONE();
}
