/*
 * The native side end to end, as jni.c drives it but without a VM: the
 * POSIX host, the core thread on the core (the stub until the core
 * implements the API), the bridge and the codec.  Run under
 * ThreadSanitizer in CI as well (-DWPA_TSAN=ON).
 */
#include "check.h"
#include "core_thread.h"
#include "host_posix.h"
#include "screen_codec.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* The UI side's event loop, in small: the wake only counts and signals. */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static int wakes;

static void wake_ui(void *ctx)
{
    (void)ctx;
    pthread_mutex_lock(&mu);
    wakes++;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
}

/* Waits for a screen with seq >= `seq`; NULL after 10 s. */
static wpw_snapshot *wait_screen(wpw_bridge *b, uint64_t seq)
{
    struct timespec end;
    clock_gettime(CLOCK_REALTIME, &end);
    end.tv_sec += 10;
    for (;;) {
        wpw_snapshot *s = wpw_bridge_take_screen(b);
        if (s != NULL && s->seq >= seq) {
            return s;
        }
        wpw_snapshot_free(s);
        pthread_mutex_lock(&mu);
        int seen = wakes;
        int r = 0;
        while (wakes == seen && r == 0) {
            r = pthread_cond_timedwait(&cv, &mu, &end);
        }
        pthread_mutex_unlock(&mu);
        if (r != 0) {
            return NULL;
        }
    }
}

int main(void)
{
    char dir[] = "/tmp/wpa-native-XXXXXX";
    CHECK(mkdtemp(dir) != NULL);

    wpw_core_thread t;
    memset(&t, 0, sizeof t);
    wpa_host *h = wpa_host_init(&t.host, dir, NULL);
    CHECK(h != NULL);
    wpw_bridge *b = wpw_bridge_new(wake_ui, NULL);
    CHECK(b != NULL);
    t.bridge = b;
    t.ms_to_next_date = wpa_host_ms_to_next_date;
    t.ctx = h;
    CHECK(wpw_core_thread_start(&t));

    /* The first screen: the Day view (10.1). */
    wpw_snapshot *s = wait_screen(b, 0);
    CHECK(s != NULL && s->status == WP_OK && s->screen.view == WP_VIEW_DAY);
    size_t len = 0;
    uint8_t *bytes = s != NULL ? wpa_encode_snapshot(s, &len) : NULL;
    CHECK(bytes != NULL && len > 50);
    free(bytes);
    wpw_snapshot_free(s);

    wpw_action a;
    memset(&a, 0, sizeof a);
    a.kind = WPW_ACT_SHOW_VIEW;
    a.n = WP_VIEW_TODO;
    uint64_t seq = wpw_bridge_post(b, &a);
    CHECK(seq == 1);
    s = wait_screen(b, seq);
    CHECK(s != NULL && s->screen.view == WP_VIEW_TODO);
    wpw_snapshot_free(s);

    /* Input with a character past U+FFFF as JNI gives it (two 3-byte
       surrogates, CONV-11), then Enter: the core takes it. */
    memset(&a, 0, sizeof a);
    a.kind = WPW_ACT_FIELD_CHANGED;
    a.field.kind = WP_FIELD_CREATE_TODO;
    a.text = strdup("Run \xED\xA0\xBD\xED\xB8\x80");
    CHECK(wpw_bridge_post(b, &a) == 2);
    memset(&a, 0, sizeof a);
    a.kind = WPW_ACT_FIELD_ENTER;
    a.field.kind = WP_FIELD_CREATE_TODO;
    seq = wpw_bridge_post(b, &a);
    s = wait_screen(b, seq);
    CHECK(s != NULL && s->status == WP_OK);
    wpw_snapshot_free(s);

    memset(&a, 0, sizeof a);
    a.kind = WPW_ACT_QUIT;
    wpw_bridge_post(b, &a);
    wpw_core_thread_join(&t);
    wpw_bridge_free(b);
    wpa_host_free(h);
    char cmd[256];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    CHECK(system(cmd) == 0);
    CHECK_DONE();
}
