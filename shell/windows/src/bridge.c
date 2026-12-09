#include "bridge.h"

#include "plat_thread.h"

#include <stdlib.h>
#include <string.h>

typedef struct entry {
    wpw_action action;
    uint64_t seq;
} entry;

struct wpw_bridge {
    wpw_lock lock;
    /* Ring of actions; grows by doubling (STYLE.md MEM-2: no limit). */
    entry *ring;
    size_t cap;
    size_t head;
    size_t count;
    uint64_t last_seq;
    wpw_snapshot *screen;
    void (*wake_ui)(void *ctx);
    void *ctx;
};

void wpw_action_free(wpw_action *action)
{
    if (action == NULL) {
        return;
    }
    free(action->text);
    free(action->text2);
    action->text = NULL;
    action->text2 = NULL;
}

wpw_bridge *wpw_bridge_new(void (*wake_ui)(void *ctx), void *ctx)
{
    wpw_bridge *b = calloc(1, sizeof *b);
    if (b == NULL) {
        return NULL;
    }
    b->cap = 16;
    b->ring = calloc(b->cap, sizeof *b->ring);
    if (b->ring == NULL) {
        free(b);
        return NULL;
    }
    wpw_lock_init(&b->lock);
    b->wake_ui = wake_ui;
    b->ctx = ctx;
    return b;
}

void wpw_bridge_free(wpw_bridge *b)
{
    if (b == NULL) {
        return;
    }
    for (size_t i = 0; i < b->count; i++) {
        wpw_action_free(&b->ring[(b->head + i) % b->cap].action);
    }
    free(b->ring);
    wpw_snapshot_free(b->screen);
    wpw_lock_free(&b->lock);
    free(b);
}

/* With the lock taken.  The entries keep their order from head. */
static bool grow(wpw_bridge *b)
{
    if (b->cap > SIZE_MAX / 2 / sizeof *b->ring) {
        return false;
    }
    size_t cap = b->cap * 2;
    entry *ring = malloc(cap * sizeof *ring);
    if (ring == NULL) {
        return false;
    }
    for (size_t i = 0; i < b->count; i++) {
        ring[i] = b->ring[(b->head + i) % b->cap];
    }
    free(b->ring);
    b->ring = ring;
    b->cap = cap;
    b->head = 0;
    return true;
}

uint64_t wpw_bridge_post(wpw_bridge *b, wpw_action *action)
{
    uint64_t seq = 0;
    wpw_lock_take(&b->lock);
    if (b->count < b->cap || grow(b)) {
        seq = ++b->last_seq;
        entry *e = &b->ring[(b->head + b->count) % b->cap];
        e->action = *action;
        e->seq = seq;
        b->count++;
        wpw_lock_signal(&b->lock);
    }
    wpw_lock_give(&b->lock);
    if (seq == 0) {
        wpw_action_free(action);
    }
    memset(action, 0, sizeof *action);
    return seq;
}

bool wpw_bridge_next(wpw_bridge *b, int64_t timeout_ms, wpw_action *out, uint64_t *seq)
{
    bool got = false;
    wpw_lock_take(&b->lock);
    if (b->count == 0) {
        /* One wait: the caller computes the timeout again each time it
           comes back (STYLE.md TIME-1), so an early wake is harmless. */
        wpw_lock_wait(&b->lock, timeout_ms);
    }
    if (b->count > 0) {
        entry *e = &b->ring[b->head];
        *out = e->action;
        *seq = e->seq;
        memset(e, 0, sizeof *e);
        b->head = (b->head + 1) % b->cap;
        b->count--;
        got = true;
    }
    wpw_lock_give(&b->lock);
    return got;
}

void wpw_bridge_put_screen(wpw_bridge *b, wpw_snapshot *snapshot)
{
    if (snapshot == NULL) {
        return;
    }
    wpw_lock_take(&b->lock);
    wpw_snapshot *old = b->screen;
    b->screen = snapshot;
    wpw_lock_give(&b->lock);
    wpw_snapshot_free(old);
    b->wake_ui(b->ctx);
}

wpw_snapshot *wpw_bridge_take_screen(wpw_bridge *b)
{
    wpw_lock_take(&b->lock);
    wpw_snapshot *s = b->screen;
    b->screen = NULL;
    wpw_lock_give(&b->lock);
    return s;
}
