/* Checks of WO-2.09 (core/src/readpass.h): the logs of one read pass on the
   C fakes of H11.  The scenarios of harness/vectors storage.tsv (area
   "readpass/") are replayed through a small driver that does what WO-2.11
   will do around wp_readpass_logs (start-up, the rebuild of 1.9, the mode of
   1.10, without the last step of the pass) and checks what the reference
   recorded: entries, pos and head per log, N, mode, exit, files and the
   count of cache transactions.  Direct checks follow: wp_readpass_apply_line,
   N set to 0 in an empty cache, the fresh and rebuilding flags, an own log
   that is missing, and every allocation failing in turn.

   readpass_test VECTOR_DIR [CACHE_DIR]
   The cache files of the scenarios go to CACHE_DIR (default: VECTOR_DIR); the checks of the logs of the cache need a file, not memory. */
// covers: 1.3, 1.5, 1.7, 1.9, 1.10, S1
#include "scenario.h"

#include <inttypes.h>

#include "buf.h"
#include "cache.h"
#include "crc32.h"
#include "entries.h"
#include "files.h"
#include "logname.h"
#include "readpass.h"
#include "sqfail.h"
#include "sqhook.h"
#include "store.h"

#define ROOT "/private/logs"
#define BIG ((size_t)1 << 40)

/* A request for memory no machine has must fail, not abort, under ASan. */
const char *__asan_default_options(void);
const char *__asan_default_options(void)
{
    return "allocator_may_return_null=1";
}

/* ---- The driver: what start-up and the rebuild do around the pass ---------- */

typedef struct app {
    wp_fake *device;
    wp_store store;
    bool alive;
    /* Cache transactions begun: faults.good and .failing count down. */
    uint64_t banked;
    size_t good0, failing0;
} app;

static uint64_t app_tx(const app *a)
{
    return a->banked + (a->good0 - a->store.faults.good) + (a->failing0 - a->store.faults.failing);
}

/* An exhausted fault stops counting: bank what was counted, count on. */
static void app_rearm(app *a)
{
    if (a->store.faults.good == 0 && a->store.faults.failing == 0) {
        a->banked = app_tx(a);
        a->good0 = BIG;
        a->failing0 = 0;
        a->store.faults.good = BIG;
    }
}

static void app_set_faults(app *a, size_t good, size_t failing)
{
    a->banked = app_tx(a);
    if (good == 0 && failing == 0)
        good = BIG;
    a->good0 = good;
    a->failing0 = failing;
    a->store.faults.good = good;
    a->store.faults.failing = failing;
}

static const char *app_folder(const app *a)
{
    return (const char *)a->store.folder.data;
}

static bool app_get(const wp_host *h, const char *key, uint8_t *out, size_t cap, size_t *len)
{
    *len = 0;
    return h->private_storage.get(h->private_storage.ctx, key, out, cap, len) && *len <= cap;
}

/* 1.9: delete the cache and make an empty one.  False when that failed
   (the app exits). */
static bool app_new_cache(app *a)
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
        vec_die("out of memory in the driver");
    app_rearm(a);
    if (e != WP_ERR_OK) {
        s->exit = WP_EXIT_NO_LOCAL_DATA;
        return false;
    }
    s->fresh = true;
    return true;
}

/* One read pass without its last step (1.8, 1.9). */
static void app_pass(app *a)
{
    wp_store *s = &a->store;
    bool complete = false;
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
    s->unavailable = !complete;
}

/* The steps of 1.8 from "create the default folder" on (also the attempt of 1.10). */
static void app_open_folder(app *a)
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

static void app_free(app *a)
{
    wp_cache_close(a->store.cache);
    wp_buf_free(&a->store.folder);
    wp_buf_free(&a->store.bytes);
    wp_buf_free(&a->store.own_known);
    wp_arena_free(a->store.arena);
    memset(&a->store, 0, sizeof a->store);
    a->alive = false;
}

static bool app_start(void *ctx, wp_fake *device, size_t good, size_t failing)
{
    app *a = ctx;
    static const char digits[] = "0123456789abcdef";
    memset(&a->store, 0, sizeof a->store);
    wp_store *s = &a->store;
    a->device = device;
    a->alive = true;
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
    uint8_t value[512];
    size_t len;
    bool have_id = app_get(&s->host, WP_KEY_INSTALL_ID, value, sizeof value, &len) && len == 16;
    if (have_id) {
        memcpy(s->install_id, value, 16);
    } else {
        uint8_t raw[8];
        s->host.random.bytes(s->host.random.ctx, raw, sizeof raw);
        for (size_t i = 0; i < sizeof raw; i++) {
            s->install_id[2 * i] = digits[raw[i] >> 4];
            s->install_id[2 * i + 1] = digits[raw[i] & 15];
        }
        p->put(p->ctx, WP_KEY_INSTALL_ID, (const uint8_t *)s->install_id, 16);
    }
    s->install_id[16] = '\0';
    wp_logname_own(s->install_id, s->own);
    bool have_path =
        have_id && app_get(&s->host, WP_KEY_FOLDER, value, sizeof value - 1, &len) && len > 0;
    if (!have_path) {
        len = strlen(p->default_folder);
        p->put(p->ctx, WP_KEY_FOLDER, (const uint8_t *)p->default_folder, len);
        memcpy(value, p->default_folder, len);
    }
    if (wp_buf_append(&s->folder, value, len) != WP_ERR_OK || wp_buf_terminate(&s->folder))
        vec_die("out of memory");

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

static void app_stop(void *ctx)
{
    app_free(ctx);
}

static void app_read_pass(void *ctx)
{
    app *a = ctx;
    if (a->store.exit == WP_OK && !a->store.unavailable)
        app_pass(a);
}

static void app_thirty(void *ctx)
{
    app *a = ctx;
    if (a->store.exit != WP_OK)
        return;
    if (a->store.unavailable)
        app_open_folder(a);
    else
        app_pass(a);
}

static void app_fail_cache(void *ctx, size_t good, size_t failing)
{
    app_set_faults(ctx, good, failing);
}

static bool app_exit(void *ctx, const char **word)
{
    app *a = ctx;
    *word = a->store.exit == WP_OK                     ? "none"
            : a->store.exit == WP_EXIT_ALREADY_RUNNING ? "already_running"
                                                       : "no_local_data";
    return true;
}

static bool app_mode(void *ctx, bool *unavailable)
{
    *unavailable = ((app *)ctx)->store.unavailable;
    return true;
}

static bool app_damaged(void *ctx, int64_t *n)
{
    app *a = ctx;
    return a->store.cache && wp_cache_damaged(a->store.cache, n) == WP_ERR_OK;
}

static bool app_transactions(void *ctx, uint64_t *n)
{
    *n = app_tx(ctx);
    return true;
}

typedef struct entry_sink {
    void (*each)(void *arg, const scn_entry *e);
    void *arg;
} entry_sink;

static void adapt_entry(void *arg, const uint8_t *item, size_t item_len, const uint8_t *field,
                        size_t field_len, const wp_stamp *stamp, const uint8_t *value,
                        size_t value_len)
{
    entry_sink *sink = arg;
    scn_entry e = {item,     item_len, field, field_len, stamp->l,
                   stamp->c, stamp->d, value, value_len};
    sink->each(sink->arg, &e);
}

static bool app_entries(void *ctx, void (*each)(void *arg, const scn_entry *e), void *arg)
{
    app *a = ctx;
    entry_sink sink = {each, arg};
    return a->store.cache && wp_entries_each(a->store.cache, adapt_entry, &sink) == WP_ERR_OK;
}

static bool app_logs(void *ctx,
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

#define OTHER "00000000000000bb.log"
#define THIRD "00000000000000cc.log"

/* A valid line (1.3) setting `field` of item "t" to the number `value`. */
static size_t make_line(uint8_t *out, size_t cap, int64_t l, const char *field, int value)
{
    char json[256];
    int n =
        snprintf(json, sizeof json,
                 "{\"l\":%" PRId64 ",\"c\":0,\"d\":\"00000000000000bb\",\"w\":[[\"t\",\"%s\",%d]]}",
                 l, field, value);
    if (n < 0 || (size_t)n >= sizeof json)
        vec_die("line too long");
    uint32_t crc = wp_crc32((const uint8_t *)json, (size_t)n);
    int m = snprintf((char *)out, cap, "%08" PRIx32 " %s\n", crc, json);
    if (m < 0 || (size_t)m >= cap)
        vec_die("line too long");
    return (size_t)m;
}

static uint8_t *cat(uint8_t *out, const void *data, size_t len)
{
    memcpy(out, data, len);
    return out + len;
}

/* A device with a started app, in memory.  The install id is "00000000000000aa". */
static void device_up(wp_fake *dev, app *a, size_t good, size_t failing)
{
    static const uint8_t id[8] = {0, 0, 0, 0, 0, 0, 0, 0xaa};
    memset(a, 0, sizeof *a);
    wp_fake_init(dev, ":memory:", 7);
    wp_fake_force(dev, id, sizeof id);
    if (!app_start(a, dev, good, failing))
        vec_die("start failed");
}

static void device_down(wp_fake *dev, app *a)
{
    app_free(a);
    wp_fake_free(dev);
}

static wp_fake_folder *root_of(wp_fake *dev)
{
    wp_fake_folder *d = wp_fake_folder_find(dev, ROOT);
    if (!d)
        vec_die("no folder %s", ROOT);
    return d;
}

static bool entry_is(app *a, const char *field, int want, bool *found)
{
    wp_arena *arena = a->store.arena;
    const uint8_t *value = NULL;
    size_t value_len = 0;
    wp_stamp stamp;
    wp_arena_reset(arena);
    wp_err e = wp_entries_get(a->store.cache, (const uint8_t *)"t", 1, (const uint8_t *)field,
                              strlen(field), arena, found, &stamp, &value, &value_len);
    if (e != WP_ERR_OK)
        vec_die("wp_entries_get failed");
    char text[16];
    int n = snprintf(text, sizeof text, "%d", want);
    return *found && value_len == (size_t)n && memcmp(value, text, value_len) == 0;
}

static int64_t damaged_of(app *a)
{
    int64_t n = -1;
    if (wp_cache_damaged(a->store.cache, &n) != WP_ERR_OK)
        vec_die("cannot read N");
    return n;
}

static bool position_of(app *a, const char *log, uint64_t *pos, uint32_t *head)
{
    bool found = false;
    *pos = 0;
    *head = 0;
    if (wp_cache_position(a->store.cache, log, &found, pos, head) != WP_ERR_OK)
        vec_die("cannot read a position");
    return found;
}

static void set_damaged(app *a, int64_t n)
{
    if (wp_cache_begin(a->store.cache) != WP_ERR_OK ||
        wp_cache_set_damaged(a->store.cache, n) != WP_ERR_OK ||
        wp_cache_commit(a->store.cache) != WP_ERR_OK)
        vec_die("cannot set N");
}

/* ---- wp_readpass_apply_line (1.3, 1.5) -------------------------------------- */

static void test_apply_line(void)
{
    wp_fake dev;
    app a;
    device_up(&dev, &a, 0, 0);
    uint8_t good[256];
    size_t len = make_line(good, sizeof good, 5, "f", 1);
    uint64_t before = app_tx(&a);

    bool valid = false;
    wp_err e = wp_readpass_apply_line(&a.store, good, len, &valid);
    bool found = false;
    vec_check(e == WP_ERR_OK && valid, NULL, "1.3", "a valid line was not valid (error %d)",
              (int)e);
    vec_check(entry_is(&a, "f", 1, &found), NULL, "1.5", "a valid line was not applied");
    vec_check(app_tx(&a) - before == 1, NULL, "1.5", "one line took %" PRIu64 " transactions",
              app_tx(&a) - before);
    uint64_t pos;
    uint32_t head;
    vec_check(!position_of(&a, a.store.own, &pos, &head) && !position_of(&a, OTHER, &pos, &head),
              NULL, "1.7", "apply_line recorded a log position");

    /* An invalid line is not an error: *valid false, nothing begun, nothing changed. */
    uint8_t bad[256];
    memcpy(bad, good, len);
    bad[0] = bad[0] == '0' ? '1' : '0'; /* its CRC no longer matches */
    before = app_tx(&a);
    valid = true;
    e = wp_readpass_apply_line(&a.store, bad, len, &valid);
    vec_check(e == WP_ERR_OK && !valid, NULL, "1.3", "a line with a wrong CRC was valid");
    vec_check(app_tx(&a) == before, NULL, "1.3", "an invalid line began a transaction");
    valid = true;
    e = wp_readpass_apply_line(&a.store, (const uint8_t *)"{}", 2, &valid);
    vec_check(e == WP_ERR_OK && !valid, NULL, "1.3", "bytes with no newline were a valid line");
    vec_check(damaged_of(&a) == 0, NULL, "1.9", "apply_line counted a damaged line");

    /* A newer line replaces, an older one does not (1.5, through the same entry). */
    len = make_line(good, sizeof good, 9, "f", 2);
    e = wp_readpass_apply_line(&a.store, good, len, &valid);
    vec_check(e == WP_ERR_OK && valid && entry_is(&a, "f", 2, &found), NULL, "1.5",
              "a newer line did not replace the entry");
    len = make_line(good, sizeof good, 3, "f", 3);
    e = wp_readpass_apply_line(&a.store, good, len, &valid);
    vec_check(e == WP_ERR_OK && valid && entry_is(&a, "f", 2, &found), NULL, "1.5",
              "an older line replaced the entry");

    /* The transaction fails: WP_ERR_CACHE at once, nothing applied. */
    len = make_line(good, sizeof good, 20, "g", 7);
    app_set_faults(&a, 0, 1);
    e = wp_readpass_apply_line(&a.store, good, len, &valid);
    app_rearm(&a);
    vec_check(e == WP_ERR_CACHE, NULL, "1.9", "a failed transaction gave error %d", (int)e);
    vec_check(!entry_is(&a, "g", 7, &found) && !found, NULL, "1.9",
              "a failed transaction left the line applied");
    device_down(&dev, &a);
}

/* ---- N set to 0 before any log is read (1.9) -------------------------------- */

static void test_counting_reset(void)
{
    wp_fake dev;
    app a;
    uint8_t buf[512], *p = buf;
    uint8_t line1[256];
    size_t n1 = make_line(line1, sizeof line1, 5, "f", 1);

    /* An empty cache whose N is not 0: one transaction sets it to 0, then the lines. */
    device_up(&dev, &a, 0, 0);
    set_damaged(&a, 5);
    p = cat(p, "junk\n", 5);
    p = cat(p, line1, n1);
    wp_fake_deliver(root_of(&dev), OTHER, buf, (size_t)(p - buf));
    uint64_t before = app_tx(&a);
    bool complete = false;
    wp_err e = wp_readpass_logs(&a.store, &complete);
    app_rearm(&a);
    vec_check(e == WP_ERR_OK && complete, NULL, "1.7", "the pass did not complete");
    vec_check(app_tx(&a) - before == 3, NULL, "1.9",
              "N reset and two lines took %" PRIu64 " transactions, expected 3",
              app_tx(&a) - before);
    vec_check(damaged_of(&a) == 1, NULL, "1.9",
              "N is %" PRId64 " after one damaged line, expected 1", damaged_of(&a));
    device_down(&dev, &a);

    /* The same, but the transaction that sets N fails: nothing is read. */
    device_up(&dev, &a, 0, 0);
    set_damaged(&a, 5);
    wp_fake_deliver(root_of(&dev), OTHER, buf, (size_t)(p - buf));
    a.store.fresh = true;
    a.store.rebuilding = false;
    app_set_faults(&a, 0, 1);
    complete = true;
    e = wp_readpass_logs(&a.store, &complete);
    app_rearm(&a);
    uint64_t pos;
    uint32_t head;
    vec_check(e == WP_ERR_CACHE, NULL, "1.9", "the failed reset of N gave error %d", (int)e);
    vec_check(complete, NULL, "1.9", "a failed pass changed *complete");
    vec_check(damaged_of(&a) == 5, NULL, "1.9", "the failed reset changed N");
    vec_check(!position_of(&a, OTHER, &pos, &head), NULL, "1.7",
              "a log was read before N was reset");
    vec_check(a.store.fresh && !a.store.rebuilding, NULL, "1.9",
              "no log was read, but fresh or rebuilding changed");
    device_down(&dev, &a);

    /* A cache that is not empty does not count and does not reset N. */
    device_up(&dev, &a, 0, 0);
    bool valid = false;
    if (wp_readpass_apply_line(&a.store, line1, n1, &valid) != WP_ERR_OK || !valid)
        vec_die("cannot fill the cache");
    set_damaged(&a, 5);
    wp_fake_deliver(root_of(&dev), OTHER, (const uint8_t *)"junk\nmore junk\n", 15);
    before = app_tx(&a);
    e = wp_readpass_logs(&a.store, &complete);
    app_rearm(&a);
    vec_check(e == WP_ERR_OK, NULL, "1.7", "the pass failed");
    vec_check(app_tx(&a) - before == 2, NULL, "1.9",
              "two damaged lines took %" PRIu64 " transactions, expected 2", app_tx(&a) - before);
    vec_check(damaged_of(&a) == 5, NULL, "1.9", "N changed in a pass that did not start empty");
    device_down(&dev, &a);
}

/* ---- fresh and rebuilding (1.9), a missing own log, the pass's outputs ------- */

static void test_fresh(void)
{
    wp_fake dev;
    app a;
    uint8_t line1[256];
    size_t n1 = make_line(line1, sizeof line1, 5, "f", 1);
    bool complete;

    /* The folder cannot be listed: *complete false, no log read. */
    device_up(&dev, &a, 0, 0);
    a.store.fresh = true;
    a.store.rebuilding = false;
    root_of(&dev)->available = false;
    complete = true;
    wp_err e = wp_readpass_logs(&a.store, &complete);
    vec_check(e == WP_ERR_OK && !complete, NULL, "1.10", "a folder that cannot be listed: %d, %d",
              (int)e, (int)complete);
    vec_check(a.store.fresh && !a.store.rebuilding, NULL, "1.9",
              "a pass that read no log changed fresh or rebuilding");
    root_of(&dev)->available = true;

    /* An own-id log cannot be read: *complete false; the logs after it are not read. */
    wp_fake_deliver(root_of(&dev), "00000000000000aa.from-1-0.log", line1, n1);
    wp_fake_deliver(root_of(&dev), OTHER, line1, n1);
    wp_fake_file_at(root_of(&dev), "00000000000000aa.from-1-0.log")->unreadable = true;
    wp_fake_remove(root_of(&dev), a.store.own); /* so that no log is read before it */
    complete = true;
    e = wp_readpass_logs(&a.store, &complete);
    uint64_t pos;
    uint32_t head;
    vec_check(e == WP_ERR_OK && !complete, NULL, "1.10", "an unreadable own-id log: %d, %d", (int)e,
              (int)complete);
    vec_check(!position_of(&a, OTHER, &pos, &head), NULL, "1.7",
              "a log after an unreadable own-id log was read");
    vec_check(a.store.fresh && !a.store.rebuilding, NULL, "1.9",
              "a pass that read no log changed fresh or rebuilding");

    /* Another log that cannot be read is skipped, the own log (missing) is nothing to do. */
    wp_fake_remove(root_of(&dev), "00000000000000aa.from-1-0.log");
    wp_fake_file_at(root_of(&dev), OTHER)->unreadable = true;
    complete = false;
    e = wp_readpass_logs(&a.store, &complete);
    vec_check(e == WP_ERR_OK && complete, NULL, "1.7",
              "an unreadable log of another install, or a missing own log, stopped the pass");
    vec_check(a.store.fresh && !a.store.rebuilding, NULL, "1.9",
              "a pass that read no log changed fresh or rebuilding");

    /* A log is read: fresh false, rebuilding true; the unreadable one is left for the next pass. */
    wp_fake_deliver(root_of(&dev), THIRD, line1, n1);
    e = wp_readpass_logs(&a.store, &complete);
    bool found = false;
    vec_check(e == WP_ERR_OK && complete && !a.store.fresh && a.store.rebuilding, NULL, "1.9",
              "the first read of a log did not set fresh false and rebuilding true");
    vec_check(entry_is(&a, "f", 1, &found), NULL, "1.7", "the readable log was not applied");
    vec_check(!position_of(&a, OTHER, &pos, &head), NULL, "1.7",
              "an unreadable log has a position");
    vec_check(position_of(&a, THIRD, &pos, &head) && pos == n1 && head == wp_crc32(line1, n1), NULL,
              "1.7", "pos and head of a log after its line: %" PRIu64 " %" PRIu32, pos, head);

    /* Readable at the next pass; fresh and rebuilding stay as they were (the caller resets them). */
    wp_fake_file_at(root_of(&dev), OTHER)->unreadable = false;
    e = wp_readpass_logs(&a.store, &complete);
    vec_check(e == WP_ERR_OK && !a.store.fresh && a.store.rebuilding, NULL, "1.9",
              "a later pass changed rebuilding");
    vec_check(position_of(&a, OTHER, &pos, &head) && pos == n1, NULL, "1.7",
              "the log left for the next pass was not read");

    /* The own log (the first of the order) alone is enough to read a log. */
    device_down(&dev, &a);
    device_up(&dev, &a, 0, 0);
    a.store.fresh = true;
    a.store.rebuilding = false;
    wp_fake_deliver(root_of(&dev), a.store.own, line1, n1);
    e = wp_readpass_logs(&a.store, &complete);
    vec_check(e == WP_ERR_OK && !a.store.fresh && a.store.rebuilding, NULL, "1.9",
              "reading the own log did not set fresh false and rebuilding true");
    device_down(&dev, &a);
}

/* ---- every allocation failing in turn --------------------------------------- */

static void each_entry(void *arg, const uint8_t *item, size_t item_len, const uint8_t *field,
                       size_t field_len, const wp_stamp *stamp, const uint8_t *value,
                       size_t value_len)
{
    adapt_entry(&(entry_sink){scn_each_entry, arg}, item, item_len, field, field_len, stamp, value,
                value_len);
}

static const char *const NAMES[] = {"00000000000000aa.log", "00000000000000aa.from-1-0.log", OTHER,
                                    THIRD};

/* What the cache holds, as sorted text: entries, and pos and head of NAMES. */
static void snapshot(app *a, scn_bytes_list *entries, scn_bytes_list *logs)
{
    if (wp_entries_each(a->store.cache, each_entry, entries) != WP_ERR_OK)
        vec_die("cannot read the entries");
    for (size_t i = 0; i < sizeof NAMES / sizeof *NAMES; i++) {
        uint64_t pos;
        uint32_t head;
        if (position_of(a, NAMES[i], &pos, &head))
            scn_each_log(logs, NAMES[i], pos, head);
    }
}

/* Every position in the cache is a real one: after a '\n', with the CRC of the bytes before it. */
static bool positions_hold(app *a, wp_fake *dev)
{
    bool ok = true;
    for (size_t i = 0; i < sizeof NAMES / sizeof *NAMES; i++) {
        uint64_t pos;
        uint32_t head;
        if (!position_of(a, NAMES[i], &pos, &head))
            continue;
        wp_fake_file *f = wp_fake_file_find(root_of(dev), NAMES[i]);
        ok = ok && f && pos <= f->len && (pos == 0 || f->data[pos - 1] == '\n') &&
             head == wp_crc32(f->data, (size_t)pos);
    }
    return ok;
}

static void fill_oom_folder(wp_fake *dev, app *a)
{
    uint8_t buf[1024], l1[256], l2[256], l3[256], l4[256], *p = buf;
    size_t n1 = make_line(l1, sizeof l1, 5, "f", 1);
    size_t n2 = make_line(l2, sizeof l2, 6, "g", 2);
    size_t n3 = make_line(l3, sizeof l3, 7, "f", 3);
    size_t n4 = make_line(l4, sizeof l4, 8, "h", 4);
    p = cat(p, l1, n1);
    p = cat(p, "junk\n", 5);
    p = cat(p, l2, n2);
    p = cat(p, "{\"torn", 6);
    wp_fake_deliver(root_of(dev), OTHER, buf, (size_t)(p - buf));
    p = buf;
    p = cat(p, l3, n3);
    p = cat(p, l4, n4);
    wp_fake_deliver(root_of(dev), THIRD, buf, (size_t)(p - buf));
    wp_fake_deliver(root_of(dev), a->store.own, l4, n4);
    wp_fake_deliver(root_of(dev), "00000000000000aa.from-1-0.log", l3, n3);
}

static void test_out_of_memory(void)
{
    wp_fake dev;
    app a;
    scn_bytes_list want_entries = {0}, want_logs = {0};

    device_up(&dev, &a, 0, 0);
    fill_oom_folder(&dev, &a);
    bool complete = false;
    if (wp_readpass_logs(&a.store, &complete) != WP_ERR_OK || !complete)
        vec_die("the clean pass failed");
    snapshot(&a, &want_entries, &want_logs);
    vec_check(want_entries.count == 3 && want_logs.count == 4, NULL, "1.7",
              "the clean pass left %zu entries and %zu logs, expected 3 and 4", want_entries.count,
              want_logs.count);
    device_down(&dev, &a);

    bool reached_end = false;
    for (long k = 0; k < 400 && !reached_end; k++) {
        device_up(&dev, &a, 0, 0);
        fill_oom_folder(&dev, &a);
        complete = false;
        wp_buf_fail_after(k);
        wp_err e = wp_readpass_logs(&a.store, &complete);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.7",
                  "pass with allocation %ld failing gave error %d", k, (int)e);
        if (e == WP_ERR_NO_MEMORY)
            vec_check(!complete, NULL, "1.7", "a pass out of memory changed *complete (k=%ld)", k);
        else
            reached_end = true;
        vec_check(positions_hold(&a, &dev), NULL, "1.7",
                  "after allocation %ld failed, a pos or head does not match the log", k);
        /* Whatever happened, a pass that is run again leaves what the clean pass left. */
        complete = false;
        e = wp_readpass_logs(&a.store, &complete);
        vec_check(e == WP_ERR_OK && complete, NULL, "1.7", "pass after allocation %ld failed: %d",
                  k, (int)e);
        scn_bytes_list got_entries = {0}, got_logs = {0};
        snapshot(&a, &got_entries, &got_logs);
        scn_compare(&want_entries, &got_entries, NULL, "entries after out of memory", "oom");
        scn_compare(&want_logs, &got_logs, NULL, "logs after out of memory", "oom");
        scn_list_free(&got_entries);
        scn_list_free(&got_logs);
        device_down(&dev, &a);
    }
    vec_check(reached_end, NULL, "1.7", "the pass still failed with 400 allocations allowed");

    /* wp_readpass_apply_line: error or applied, never half. */
    uint8_t line1[256];
    size_t n1 = make_line(line1, sizeof line1, 5, "f", 1);
    reached_end = false;
    for (long k = 0; k < 40 && !reached_end; k++) {
        device_up(&dev, &a, 0, 0);
        bool valid = true, found = false;
        wp_buf_fail_after(k);
        wp_err e = wp_readpass_apply_line(&a.store, line1, n1, &valid);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.5",
                  "apply_line with allocation %ld failing gave error %d", k, (int)e);
        if (e == WP_ERR_NO_MEMORY) {
            vec_check(valid, NULL, "1.5", "apply_line out of memory changed *valid (k=%ld)", k);
            vec_check(!entry_is(&a, "f", 1, &found) && !found, NULL, "1.5",
                      "apply_line out of memory left a line applied (k=%ld)", k);
        } else {
            vec_check(valid && entry_is(&a, "f", 1, &found), NULL, "1.5",
                      "apply_line with allocation %ld surviving gave a wrong cache", k);
            reached_end = true;
        }
        device_down(&dev, &a);
    }
    vec_check(reached_end, NULL, "1.5", "apply_line still failed with 40 allocations allowed");
    scn_list_free(&want_entries);
    scn_list_free(&want_logs);
}

/* ---- SQLite failing in turn ----------------------------------------------------- */

/* The folder of fill_oom_folder, and N of 5 in the empty cache: the pass resets it and counts. */
static void prep_counting(wp_fake *dev, app *a)
{
    fill_oom_folder(dev, a);
    set_damaged(a, 5);
}

/* The same, read once, then the logs change: one is shorter than its position, one has other bytes
   before its position: both are read again from 0. */
static void prep_reset(wp_fake *dev, app *a)
{
    fill_oom_folder(dev, a);
    bool complete = false;
    if (wp_readpass_logs(&a->store, &complete) != WP_ERR_OK || !complete)
        vec_die("the first pass failed");
    uint8_t l1[256], l2[256], buf[512], *p = buf;
    size_t n1 = make_line(l1, sizeof l1, 15, "f", 5);
    size_t n2 = make_line(l2, sizeof l2, 16, "g", 6);
    p = cat(p, l1, n1);
    wp_fake_deliver(root_of(dev), OTHER, buf, (size_t)(p - buf)); /* shorter than its position */
    p = buf;
    p = cat(p, l2, n2);
    p = cat(p, "junk\n", 5);
    wp_fake_deliver(root_of(dev), THIRD, buf,
                    (size_t)(p - buf)); /* other bytes before its position */
}

typedef void (*pass_prep)(wp_fake *dev, app *a);

/* The pass with SQLite failing in turn: an error (WP_ERR_CACHE, or memory), *complete as it was, the
   positions real; and the same pass run again leaves what a clean pass leaves. */
static void sweep_pass(const char *label, pass_prep prep, bool early_positions)
{
    wp_fake dev;
    app a;
    scn_bytes_list want_entries = {0}, want_logs = {0};
    device_up(&dev, &a, 0, 0);
    prep(&dev, &a);
    bool complete = false;
    if (wp_readpass_logs(&a.store, &complete) != WP_ERR_OK || !complete)
        vec_die("the clean pass failed");
    snapshot(&a, &want_entries, &want_logs);
    int64_t want_n = damaged_of(&a);
    device_down(&dev, &a);
    for (int kind = 0; kind < SW_COUNT; kind++) {
        bool reached_end = false;
        for (long k = 0; k < SWEEP_MAX && !reached_end; k++) {
            device_up(&dev, &a, 0, 0);
            prep(&dev, &a);
            complete = false;
            arm(wp_cache_db(a.store.cache), (sweep_kind)kind, k);
            wp_err e = wp_readpass_logs(&a.store, &complete);
            bool fired = disarm(wp_cache_db(a.store.cache), (sweep_kind)kind);
            if (!fired) {
                reached_end = true;
                vec_check(e == WP_ERR_OK && complete, NULL, "1.7",
                          "%s: a pass with nothing failing: %d", label, (int)e);
            } else if (e != WP_ERR_OK) {
                vec_check(error_fits(e, (sweep_kind)kind) || e == WP_ERR_CACHE, NULL, "1.7",
                          "%s: pass with %s %ld failing gave error %d", label,
                          sweep_label((sweep_kind)kind), k, (int)e);
                vec_check(!complete, NULL, "1.7", "%s: a failed pass changed *complete", label);
            }
            vec_check(!early_positions || positions_hold(&a, &dev), NULL, "1.7",
                      "%s: after %s %ld failed, a pos or head does not match the log", label,
                      sweep_label((sweep_kind)kind), k);
            /* an interrupted BEGIN can have begun: the caller of a failed pass rebuilds the cache (1.9) */
            wp_cache_rollback(a.store.cache);
            complete = false;
            e = wp_readpass_logs(&a.store, &complete);
            vec_check(e == WP_ERR_OK && complete, NULL, "1.7",
                      "%s: pass run again after %s %ld: %d", label, sweep_label((sweep_kind)kind),
                      k, (int)e);
            vec_check(positions_hold(&a, &dev), NULL, "1.7",
                      "%s: after the pass run again, a pos or head is wrong", label);
            scn_bytes_list got_entries = {0}, got_logs = {0};
            snapshot(&a, &got_entries, &got_logs);
            scn_compare(&want_entries, &got_entries, NULL, "entries after a failed pass", label);
            scn_compare(&want_logs, &got_logs, NULL, "logs after a failed pass", label);
            /* N is counted only by a pass that starts in an empty cache: not by the second */
            if (e == WP_ERR_OK && fired && kind != SW_ALLOC)
                vec_check(damaged_of(&a) >= 0 && damaged_of(&a) <= want_n, NULL, "1.9",
                          "%s: N is %" PRId64
                          " after a failed pass and a second one (clean: %" PRId64 ")",
                          label, damaged_of(&a), want_n);
            scn_list_free(&got_entries);
            scn_list_free(&got_logs);
            device_down(&dev, &a);
            vec_check(k + 1 < SWEEP_MAX, NULL, "1.7", "%s: the sweep did not end", label);
        }
        vec_check(reached_end, NULL, "1.7", "%s: the pass still failed with %s %d", label,
                  sweep_label((sweep_kind)kind), SWEEP_MAX);
    }
    scn_list_free(&want_entries);
    scn_list_free(&want_logs);
}

/* wp_readpass_apply_line with SQLite failing in turn: an error and nothing applied, or the line. */
static void sweep_apply_line(void)
{
    wp_fake dev;
    app a;
    uint8_t line1[256];
    size_t n1 = make_line(line1, sizeof line1, 5, "f", 1);
    for (int kind = 0; kind < SW_COUNT; kind++) {
        bool reached_end = false;
        for (long k = 0; k < SWEEP_MAX && !reached_end; k++) {
            device_up(&dev, &a, 0, 0);
            bool valid = true, found = false;
            arm(wp_cache_db(a.store.cache), (sweep_kind)kind, k);
            wp_err e = wp_readpass_apply_line(&a.store, line1, n1, &valid);
            bool fired = disarm(wp_cache_db(a.store.cache), (sweep_kind)kind);
            if (e != WP_ERR_OK) {
                vec_check(error_fits(e, (sweep_kind)kind) || e == WP_ERR_CACHE, NULL, "1.5",
                          "apply_line with %s %ld failing gave error %d",
                          sweep_label((sweep_kind)kind), k, (int)e);
                vec_check(
                    valid && (kind != SW_DENY || (!entry_is(&a, "f", 1, &found) && !found)), NULL,
                    "1.5",
                    "apply_line with %s %ld failing: *valid changed or the line is half applied",
                    sweep_label((sweep_kind)kind), k);
            } else {
                vec_check(valid && entry_is(&a, "f", 1, &found), NULL, "1.5",
                          "apply_line with %s %ld surviving gave a wrong cache",
                          sweep_label((sweep_kind)kind), k);
            }
            if (!fired)
                reached_end = true;
            device_down(&dev, &a);
        }
        vec_check(reached_end, NULL, "1.5", "apply_line still failed with %s %d",
                  sweep_label((sweep_kind)kind), SWEEP_MAX);
    }
}

/* The listing fills the pass's arena up to its last block: the array of the logs needs a new one, and
   its allocation can fail. */
static void sweep_arena_edge(void)
{
    wp_fake dev;
    app a;
    for (int n = 293; n <= 303; n++) {
        bool reached_end = false;
        for (long k = 0; k < 60 && !reached_end; k++) {
            device_up(&dev, &a, 0, 0);
            char name[256];
            for (int i = 0; i < n; i++) {
                memset(name, 'x', 199);
                snprintf(name + 199 - 6, sizeof name - 193, "%06d", i);
                name[199] = '\0';
                wp_fake_deliver(root_of(&dev), name, (const uint8_t *)"z", 1);
            }
            bool complete = false;
            wp_buf_fail_after(k);
            wp_err e = wp_readpass_logs(&a.store, &complete);
            wp_buf_fail_after(-1);
            vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.7",
                      "n=%d k=%ld: a pass with allocation failing gave error %d", n, k, (int)e);
            vec_check(e == WP_ERR_NO_MEMORY ? !complete : complete, NULL, "1.7",
                      "n=%d k=%ld: *complete is %d after error %d", n, k, (int)complete, (int)e);
            if (e == WP_ERR_OK)
                reached_end = true;
            device_down(&dev, &a);
        }
        vec_check(reached_end, NULL, "1.7", "n=%d: the pass still failed with 60 allocations", n);
    }
}

/* ---- store->bytes is reused (MEM-7), the pass's last step is not run -------- */

static void test_reuse(void)
{
    wp_fake dev;
    app a;
    device_up(&dev, &a, 0, 0);
    uint8_t big[4096], *p = big;
    for (int i = 0; i < 40; i++)
        p = cat(p, "junk junk junk junk junk junk junk junk junk\n", 45);
    wp_fake_deliver(root_of(&dev), OTHER, big, (size_t)(p - big));
    bool complete = false;
    if (wp_readpass_logs(&a.store, &complete) != WP_ERR_OK || !complete)
        vec_die("the pass failed");
    size_t cap = a.store.bytes.cap;
    wp_fake_deliver(root_of(&dev), THIRD, (const uint8_t *)"x\n", 2);
    if (wp_readpass_logs(&a.store, &complete) != WP_ERR_OK || !complete)
        vec_die("the pass failed");
    vec_check(a.store.bytes.cap >= cap && a.store.bytes.data != NULL, NULL, "1.7",
              "store->bytes was not kept between logs and passes");
    device_down(&dev, &a);
}

int main(int argc, char **argv)
{
    sq_install();
    sqlite3_config(SQLITE_CONFIG_LOOKASIDE, 0,
                   0); /* small allocations go to the hooked allocator too */
    const char *vectors = vec_path(argc, argv, "storage.tsv");
    app a;
    memset(&a, 0, sizeof a);
    scn_driver driver = {
        .ctx = &a,
        .start = app_start,
        .stop = app_stop,
        .read_pass = app_read_pass,
        .thirty = app_thirty,
        .fail_cache = app_fail_cache,
        .exit = app_exit,
        .mode = app_mode,
        .damaged = app_damaged,
        .transactions = app_transactions,
        .entries = app_entries,
        .logs = app_logs,
    };
    scn_run(vectors, "readpass/", &driver, argc > 2 ? argv[2] : argv[1]);
    vec_check(scn_ran > 0, NULL, "S1", "no readpass scenario ran (%ld skipped)", scn_skipped);
    test_apply_line();
    test_counting_reset();
    test_fresh();
    test_out_of_memory();
    sweep_pass("counting", prep_counting, true);
    sweep_pass("reset", prep_reset, false);
    sweep_apply_line();
    sweep_arena_edge();
    test_reuse();
    return vec_done("readpass");
}
