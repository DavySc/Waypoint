/* A model of what WO-2.11 does around the modules that exist (readpass,
   files, cache, hlc, logname, id): start-up, the read pass with its last
   step, the rebuild of 1.9, the mode and attempts of 1.10 and what runs
   after an action.  Not part of the core.

   edits_test.c and folderchange_test.c drive their own work order through
   it, so that each check needs nothing of store.c, which another builder
   writes at the same time (docs/PLAN.md: a check uses the interfaces of
   its own work order and what is in core/src).  store_test.c does not use
   it: it drives the real wp_store_open and the rest.  The model is the
   reference's App (harness/reference/storage.py) written on the C fakes.

   Include after scenario.h. */
#ifndef WP_TEST_APP_MODEL_H
#define WP_TEST_APP_MODEL_H

#include <inttypes.h>

#include "buf.h"
#include "cache.h"
#include "entries.h"
#include "files.h"
#include "hlc.h"
#include "id.h"
#include "logname.h"
#include "readpass.h"
#include "store.h"

#define ROOT "/private/logs"
#define BIG ((size_t)1 << 40)

/* A request for memory no machine has must fail, not abort, under ASan. */
const char *__asan_default_options(void);
const char *__asan_default_options(void)
{
    return "allocator_may_return_null=1";
}

typedef struct app {
    wp_fake *device;
    wp_store store;
    bool alive;
    /* Cache transactions begun: faults.good and .failing count down. */
    uint64_t banked;
    size_t good0, failing0;
    /* Read passes that ran (each reads the clock once, 1.8). */
    unsigned long passes;
    /* An injected fault ran out in the last operation: the count of transactions after it is lost. */
    bool lost;
} app;

static inline uint64_t app_tx(const app *a)
{
    return a->banked + (a->good0 - a->store.faults.good) + (a->failing0 - a->store.faults.failing);
}

/* An exhausted fault stops counting: bank what was counted, count on. */
static inline void app_rearm(app *a)
{
    if (a->store.faults.good == 0 && a->store.faults.failing == 0) {
        a->banked = app_tx(a);
        a->good0 = BIG;
        a->failing0 = 0;
        a->store.faults.good = BIG;
    }
}

static inline void app_set_faults(app *a, size_t good, size_t failing)
{
    a->banked = app_tx(a);
    if (good == 0 && failing == 0)
        good = BIG;
    a->good0 = good;
    a->failing0 = failing;
    a->store.faults.good = good;
    a->store.faults.failing = failing;
}

static inline const char *app_folder(const app *a)
{
    return (const char *)a->store.folder.data;
}

/* The value of a key, all of it (the interface never cuts). */
static inline uint8_t *app_get(const wp_host *h, const char *key, size_t *len)
{
    size_t cap = 64;
    uint8_t *out = malloc(cap);
    if (!out)
        vec_die("out of memory");
    for (;;) {
        size_t n = 0;
        if (!h->private_storage.get(h->private_storage.ctx, key, out, cap, &n)) {
            if (n > cap) {
                cap = n;
                out = realloc(out, cap);
                if (!out)
                    vec_die("out of memory");
                continue;
            }
            free(out);
            *len = 0;
            return NULL;
        }
        *len = n;
        return out;
    }
}

/* 1.9: delete the cache and make an empty one.  False when that failed
   (the app exits). */
static inline bool app_new_cache(app *a)
{
    wp_store *s = &a->store;
    wp_cache_close(s->cache);
    s->cache = NULL;
    app_rearm(a);
    const wp_private *p = &s->host.private_storage;
    wp_err e = WP_ERR_CACHE;
    if (p->delete_cache(p->ctx))
        e = wp_cache_create(p->cache_path, s->install_id, &s->faults, &s->cache);
    if (e == WP_ERR_NO_MEMORY)
        vec_die("out of memory in the model");
    app_rearm(a);
    if (e != WP_ERR_OK) {
        s->exit = WP_EXIT_NO_LOCAL_DATA;
        return false;
    }
    s->fresh = true;
    return true;
}

static inline void app_pass(app *a);

/* 1.12 step 2, 1.9: what an action leaves to run once it has ended. */
static inline void app_run_due(app *a)
{
    wp_store *s = &a->store;
    wp_store_due due = s->due;
    s->due = WP_DUE_NONE;
    if (s->exit != WP_OK)
        return;
    if (due == WP_DUE_CATCH_UP) {
        if (wp_files_repair(&s->host.folder, app_folder(a), s->own))
            app_pass(a);
        else
            s->unavailable = true;
    } else if (due == WP_DUE_REBUILD) {
        if (app_new_cache(a))
            app_pass(a);
    }
}

/* The end of every user action. */
static inline void app_after_action(app *a)
{
    if (!a->store.in_last_step)
        app_run_due(a);
}

/* One read pass with its last step (1.8, 1.9). */
static inline void app_pass(app *a)
{
    wp_store *s = &a->store;
    bool complete = false;
    int64_t now = wp_hlc_now(s->host.clock.now_ms(s->host.clock.ctx));
    a->passes++;
    s->rebuilding = false;
    wp_err e = wp_readpass_logs(s, &complete);
    app_rearm(a);
    if (e == WP_ERR_CACHE) {
        if (s->rebuilding)
            s->exit = WP_EXIT_NO_LOCAL_DATA;
        else if (s->unavailable)
            app_new_cache(a);
        else if (app_new_cache(a))
            app_pass(a);
        return;
    }
    if (e != WP_ERR_OK)
        vec_die("wp_readpass_logs gave error %d", (int)e);
    if (!complete) {
        s->unavailable = true;
        return;
    }
    s->unavailable = false;
    s->in_last_step = true;
    if (s->last_step)
        s->last_step(s->last_step_ctx, now);
    s->in_last_step = false;
    if (s->exit == WP_OK)
        app_run_due(a);
}

/* The steps of 1.8 from "create the default folder" on (also the attempt of 1.10). */
static inline void app_open_folder(app *a)
{
    wp_store *s = &a->store;
    const wp_folder *f = &s->host.folder;
    if (strcmp(app_folder(a), s->host.private_storage.default_folder) == 0 &&
        !f->create(f->ctx, app_folder(a))) {
        s->unavailable = true;
        return;
    }
    if (!wp_files_repair(f, app_folder(a), s->own)) {
        s->unavailable = true;
        return;
    }
    app_pass(a);
}

static inline void app_free(app *a)
{
    wp_cache_close(a->store.cache);
    wp_buf_free(&a->store.folder);
    wp_buf_free(&a->store.bytes);
    wp_buf_free(&a->store.own_known);
    wp_arena_free(a->store.arena);
    memset(&a->store, 0, sizeof a->store);
    a->alive = false;
}

/* Start-up (1.8, 1.9, 1.13, 10.1, 1.2). */
static inline bool app_start(void *ctx, wp_fake *device, size_t good, size_t failing)
{
    app *a = ctx;
    memset(&a->store, 0, sizeof a->store);
    wp_store *s = &a->store;
    a->device = device;
    a->alive = true;
    a->passes = 0;
    s->host = *wp_fake_host(device);
    wp_buf_init(&s->folder);
    wp_buf_init(&s->bytes);
    if (wp_arena_new(&s->arena) != WP_ERR_OK)
        vec_die("out of memory");
    s->faults.good = BIG;
    a->banked = 0;
    a->good0 = BIG;
    a->failing0 = 0;
    app_set_faults(a, good, failing);

    const wp_private *p = &s->host.private_storage;
    if (!p->take_lock(p->ctx)) {
        s->exit = WP_EXIT_ALREADY_RUNNING;
        return true;
    }
    size_t len = 0;
    uint8_t *value = app_get(&s->host, WP_KEY_INSTALL_ID, &len);
    bool have_id = value && wp_id_is_hex16(value, len);
    if (have_id) {
        memcpy(s->install_id, value, 16);
    } else {
        static const char digits[] = "0123456789abcdef";
        uint8_t raw[8];
        s->host.random.bytes(s->host.random.ctx, raw, sizeof raw);
        for (size_t i = 0; i < sizeof raw; i++) {
            s->install_id[2 * i] = digits[raw[i] >> 4];
            s->install_id[2 * i + 1] = digits[raw[i] & 15];
        }
        p->put(p->ctx, WP_KEY_INSTALL_ID, (const uint8_t *)s->install_id, 16);
    }
    free(value);
    s->install_id[16] = '\0';
    wp_logname_own(s->install_id, s->own);
    value = have_id ? app_get(&s->host, WP_KEY_FOLDER, &len) : NULL;
    if (!value || len == 0 || memchr(value, 0, len)) {
        free(value);
        len = strlen(p->default_folder);
        value = malloc(len);
        if (!value)
            vec_die("out of memory");
        memcpy(value, p->default_folder, len);
        p->put(p->ctx, WP_KEY_FOLDER, value, len);
    }
    if (wp_buf_append(&s->folder, value, len) != WP_ERR_OK || wp_buf_terminate(&s->folder))
        vec_die("out of memory");
    free(value);

    bool usable = false;
    wp_err e = wp_cache_open(p->cache_path, s->install_id, &s->faults, &usable, &s->cache);
    if (e == WP_ERR_NO_MEMORY)
        vec_die("out of memory");
    if (e != WP_ERR_OK || !usable) {
        if (!app_new_cache(a))
            return true;
    }
    app_open_folder(a);
    return true;
}

static inline void app_stop(void *ctx)
{
    app_free(ctx);
}

static inline void app_read_pass(void *ctx)
{
    app *a = ctx;
    if (a->store.exit == WP_OK && !a->store.unavailable)
        app_pass(a);
}

static inline void app_thirty(void *ctx)
{
    app *a = ctx;
    if (a->store.exit != WP_OK)
        return;
    if (a->store.unavailable)
        app_open_folder(a);
    else
        app_pass(a);
}

static inline void app_fail_cache(void *ctx, size_t good, size_t failing)
{
    app_set_faults(ctx, good, failing);
}

static inline bool app_exit(void *ctx, const char **word)
{
    app *a = ctx;
    *word = a->store.exit == WP_OK                     ? "none"
            : a->store.exit == WP_RESTART              ? "restart"
            : a->store.exit == WP_EXIT_ALREADY_RUNNING ? "already_running"
                                                       : "no_local_data";
    return true;
}

static inline bool app_mode(void *ctx, bool *unavailable)
{
    *unavailable = ((app *)ctx)->store.unavailable;
    return true;
}

static inline bool app_damaged(void *ctx, int64_t *n)
{
    app *a = ctx;
    return a->store.cache && wp_cache_damaged(a->store.cache, n) == WP_ERR_OK;
}

static inline bool app_transactions(void *ctx, uint64_t *n)
{
    *n = app_tx(ctx);
    return true;
}

typedef struct entry_sink {
    void (*each)(void *arg, const scn_entry *e);
    void *arg;
} entry_sink;

static inline void adapt_entry(void *arg, const uint8_t *item, size_t item_len,
                               const uint8_t *field, size_t field_len, const wp_stamp *stamp,
                               const uint8_t *value, size_t value_len)
{
    entry_sink *sink = arg;
    scn_entry e = {item,     item_len, field, field_len, stamp->l,
                   stamp->c, stamp->d, value, value_len};
    sink->each(sink->arg, &e);
}

static inline bool app_entries(void *ctx, void (*each)(void *arg, const scn_entry *e), void *arg)
{
    app *a = ctx;
    entry_sink sink = {each, arg};
    return a->store.cache && wp_entries_each(a->store.cache, adapt_entry, &sink) == WP_ERR_OK;
}

static inline bool app_logs(void *ctx,
                            void (*each)(void *arg, const char *name, uint64_t pos, uint32_t head),
                            void *arg)
{
    app *a = ctx;
    const char *path = a->store.host.private_storage.cache_path;
    bool exists = false;
    uint64_t generation = 0;
    if (strcmp(path, ":memory:") == 0)
        return false;
    return wp_cache_peek(path, &exists, &generation, each, arg) == WP_ERR_OK && exists;
}

/* ---- Helpers of the direct checks ------------------------------------------- */

/* A device with a started app, in memory.  The install id is "00000000000000aa". */
static inline void device_up(wp_fake *dev, app *a, size_t good, size_t failing)
{
    static const uint8_t id[8] = {0, 0, 0, 0, 0, 0, 0, 0xaa};
    memset(a, 0, sizeof *a);
    wp_fake_init(dev, ":memory:", 7);
    wp_fake_force(dev, id, sizeof id);
    if (!app_start(a, dev, good, failing))
        vec_die("start failed");
}

static inline void device_down(wp_fake *dev, app *a)
{
    app_free(a);
    wp_fake_free(dev);
}

static inline wp_fake_folder *root_of(wp_fake *dev)
{
    wp_fake_folder *d = wp_fake_folder_find(dev, ROOT);
    if (!d)
        vec_die("no folder %s", ROOT);
    return d;
}

static inline bool position_of(app *a, const char *log, uint64_t *pos, uint32_t *head)
{
    bool found = false;
    *pos = 0;
    *head = 0;
    if (wp_cache_position(a->store.cache, log, &found, pos, head) != WP_ERR_OK)
        vec_die("cannot read a position");
    return found;
}

#endif /* WP_TEST_APP_MODEL_H */
