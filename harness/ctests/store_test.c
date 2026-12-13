// covers: 1.1, 1.2, 1.7, 1.8, 1.9, 1.10, 1.12, 1.13, 10.1, S1
/* Checks of WO-2.11 (core/src/store.h): start-up, read passes with their
   last step, the rebuild of 1.9, "Folder unavailable" and its attempts, and
   what runs after an action, on the C fakes of H11.  The scenarios of
   harness/vectors storage.tsv (area "store/") are replayed through
   wp_store_open, wp_store_folder_changed and wp_store_thirty_seconds, and
   compare what the reference recorded: entries, pos and head per log, N,
   mode, exit, the folder's files, private storage, the lock and (where no
   injected fault has run out) the count of cache transactions.  Direct
   checks follow: what private storage that fails does (SPEC 1.2, which the
   reference cannot show), keys that need a larger buffer, the host calls
   of every step, the order of the attempt's steps, the last step and its
   "now", due after an action and after the last step, the cache closed
   before it is deleted, and every allocation failing in turn.

   Faults and the last step are set in the zeroed wp_store before
   wp_store_open (the only way to inject a fault into start-up).

   store_test VECTOR_DIR [CACHE_DIR]
   The cache files of the scenarios go to CACHE_DIR (default: VECTOR_DIR); the checks of the logs of the cache need a file, not memory. */
#include "scenario.h"

#include "app_model.h"
#include "crc32.h"
#include "line.h"
#include "sqfail.h"

#define OTHER "00000000000000bb.log"
#define OTHER_ID "00000000000000bb"
#define T ((int64_t)1800000000000)
#define AA "00000000000000aa"

/* ---- The driver: the real store -------------------------------------------- */

static void sapp_close(app *a)
{
    if (a->alive)
        wp_store_close(&a->store);
    memset(&a->store, 0, sizeof a->store);
    a->alive = false;
}

/* An exhausted fault stops the cache counting: note it, then count on. */
static void note_and_rearm(app *a)
{
    a->lost = a->store.faults.good == 0 && a->store.faults.failing == 0;
    app_rearm(a);
}

/* The process ends: the shell releases the lock. */
static void sapp_end(app *a, wp_fake *dev)
{
    sapp_close(a);
    dev->locked = false;
}

/* Open a store on `dev`: zeroed memory, faults and last step set first. */
static wp_err sapp_open_host(app *a, wp_fake *dev, const wp_host *host, size_t good, size_t failing,
                             void (*last_step)(void *, int64_t), void *ctx)
{
    memset(a, 0, sizeof *a);
    a->device = dev;
    a->store.faults.good = BIG;
    a->good0 = BIG;
    app_set_faults(a, good, failing);
    a->store.last_step = last_step;
    a->store.last_step_ctx = ctx;
    wp_err e = wp_store_open(&a->store, host);
    a->alive = true;
    note_and_rearm(a);
    return e;
}

static wp_err sapp_open(app *a, wp_fake *dev, size_t good, size_t failing,
                        void (*last_step)(void *, int64_t), void *ctx)
{
    return sapp_open_host(a, dev, wp_fake_host(dev), good, failing, last_step, ctx);
}

static bool drv_start(void *ctx, wp_fake *device, size_t good, size_t failing)
{
    app *a = ctx;
    wp_err e = sapp_open(a, device, good, failing, NULL, NULL);
    vec_check(e == WP_ERR_OK, NULL, "1.8", "wp_store_open gave error %d", (int)e);
    return true;
}

static void drv_stop(void *ctx)
{
    sapp_close(ctx);
}

#ifdef WP_HAS_CHANGE_TOKEN
/* WO-3.02: with no fault armed and the same cache before and after, the transactions the
   scenario counts as begun (and the reference recorded) are exactly the commits of the
   cache: none of them failed or was rolled back. */
typedef struct commit_mark {
    bool armed;
    uint64_t serial, commits, begun;
} commit_mark;

static commit_mark mark_commits(const app *a)
{
    commit_mark m = {false, 0, 0, 0};
    if (!a->alive || !a->store.cache || a->failing0 != 0 || a->store.faults.failing != 0)
        return m;
    wp_store_token t = wp_store_token_now(&a->store);
    m.armed = true;
    m.serial = t.serial;
    m.commits = t.commits;
    m.begun = app_tx(a);
    return m;
}

static void check_commits(const app *a, const commit_mark *m, const char *what)
{
    if (!m->armed || !a->store.cache || a->store.exit != WP_OK)
        return;
    wp_store_token t = wp_store_token_now(&a->store);
    if (t.serial != m->serial) /* a remade cache counts again from its own start */
        return;
    vec_check(t.commits - m->commits == app_tx(a) - m->begun, NULL, "1.7",
              "%s: %llu transactions begun, %llu committed", what,
              (unsigned long long)(app_tx(a) - m->begun),
              (unsigned long long)(t.commits - m->commits));
}
#endif

static void drv_read_pass(void *ctx)
{
    app *a = ctx;
#ifdef WP_HAS_CHANGE_TOKEN
    commit_mark m = mark_commits(a);
#endif
    wp_err e = wp_store_folder_changed(&a->store);
#ifdef WP_HAS_CHANGE_TOKEN
    check_commits(a, &m, "a read pass");
#endif
    note_and_rearm(a);
    vec_check(e == WP_ERR_OK, NULL, "1.8", "wp_store_folder_changed gave error %d", (int)e);
}

static void drv_thirty(void *ctx)
{
    app *a = ctx;
#ifdef WP_HAS_CHANGE_TOKEN
    commit_mark m = mark_commits(a);
#endif
    wp_err e = wp_store_thirty_seconds(&a->store);
#ifdef WP_HAS_CHANGE_TOKEN
    check_commits(a, &m, "thirty seconds");
#endif
    note_and_rearm(a);
    vec_check(e == WP_ERR_OK, NULL, "1.8", "wp_store_thirty_seconds gave error %d", (int)e);
}

/* The count of transactions is only known while no injected fault has run out
   in the operation (an exhausted fault stops the cache counting). */
static bool drv_transactions(void *ctx, uint64_t *n)
{
    app *a = ctx;
    if (a->lost)
        return false;
    *n = app_tx(a);
    return true;
}

/* ---- Helpers ----------------------------------------------------------------- */

static size_t make_line(uint8_t *out, size_t cap, int64_t l, const char *field, int value)
{
    char json[256];
    int n = snprintf(json, sizeof json,
                     "{\"l\":%" PRId64 ",\"c\":0,\"d\":\"" OTHER_ID "\",\"w\":[[\"t\",\"%s\",%d]]}",
                     l, field, value);
    if (n < 0 || (size_t)n >= sizeof json)
        vec_die("line too long");
    uint32_t crc = wp_crc32((const uint8_t *)json, (size_t)n);
    int m = snprintf((char *)out, cap, "%08" PRIx32 " %s\n", crc, json);
    if (m < 0 || (size_t)m >= cap)
        vec_die("line too long");
    return (size_t)m;
}

static void put_text(wp_fake *dev, const char *key, const char *text)
{
    wp_fake_put(dev, key, (const uint8_t *)text, strlen(text));
}

static const char *g_dir = NULL; /* where cache files go; NULL: memory */

/* A new device whose cache is ":memory:", or a file in g_dir when `file`. */
static wp_fake *new_device_at(wp_fake *dev, bool file)
{
    static const uint8_t id[8] = {0, 0, 0, 0, 0, 0, 0, 0xaa};
    static char path[4096];
    static int n;
    if (file && g_dir)
        snprintf(path, sizeof path, "%s/store-direct-%d.sqlite", g_dir, n++);
    else
        snprintf(path, sizeof path, ":memory:");
    wp_fake_init(dev, path, 7);
    wp_fake_force(dev, id, sizeof id);
    return dev;
}

static wp_fake *new_device(wp_fake *dev, const char *cache_path)
{
    (void)cache_path;
    return new_device_at(dev, false);
}

static void deliver_other(wp_fake *dev)
{
    uint8_t buf[1024], *p = buf;
    p += make_line(p, 256, T, "f", 1);
    memcpy(p, "junk\n", 5);
    p += 5;
    p += make_line(p, 256, T + 1, "g", 2);
    wp_fake_deliver(root_of(dev), OTHER, buf, (size_t)(p - buf));
}

static bool has_entry(app *a, const char *field)
{
    wp_arena *arena = a->store.arena;
    bool found = false;
    wp_stamp st;
    const uint8_t *v;
    size_t n;
    wp_arena_reset(arena);
    if (wp_entries_get(a->store.cache, (const uint8_t *)"t", 1, (const uint8_t *)field,
                       strlen(field), arena, &found, &st, &v, &n) != WP_ERR_OK)
        vec_die("wp_entries_get failed");
    return found;
}

static int64_t damaged_n(app *a)
{
    int64_t n = -1;
    if (wp_cache_damaged(a->store.cache, &n) != WP_ERR_OK)
        vec_die("cannot read N");
    return n;
}

typedef struct calls {
    unsigned long n[WP_FAKE_CALL_COUNT];
} calls;

static calls calls_now(const wp_fake *dev)
{
    calls c;
    memcpy(c.n, dev->calls, sizeof c.n);
    return c;
}

static unsigned long since(const wp_fake *dev, const calls *c, int which)
{
    return dev->calls[which] - c->n[which];
}

/* Host calls on the folder, all kinds. */
static unsigned long folder_since(const wp_fake *dev, const calls *c)
{
    return since(dev, c, WP_FAKE_CALL_LIST) + since(dev, c, WP_FAKE_CALL_CREATE) +
           since(dev, c, WP_FAKE_CALL_CAN_WRITE) + since(dev, c, WP_FAKE_CALL_SIZE) +
           since(dev, c, WP_FAKE_CALL_READ) + since(dev, c, WP_FAKE_CALL_APPEND) +
           since(dev, c, WP_FAKE_CALL_FLUSH);
}

static unsigned long all_since(const wp_fake *dev, const calls *c)
{
    unsigned long n = 0;
    for (int i = 0; i < WP_FAKE_CALL_COUNT; i++)
        n += since(dev, c, i);
    return n;
}

/* A last step that notes what it sees. */
typedef struct seen {
    app *a;
    wp_fake *dev;
    int calls;
    int64_t now[4];
    bool in_last_step[4], unavailable[4], rebuilding[4], fresh[4];
    wp_store_due due[4];
    bool pass_in_progress_elsewhere;
    /* Optional action inside the last step. */
    wp_store_due set_due;
    bool armed;             /* the next last step sets due (once) */
    bool call_after_action; /* ... and calls wp_store_after_action */
    unsigned long host_calls_in_after_action;
    int64_t advance;
} seen;

static void seen_last_step(void *ctx, int64_t now)
{
    seen *s = ctx;
    int i = s->calls < 4 ? s->calls : 3;
    s->now[i] = now;
    s->in_last_step[i] = s->a->store.in_last_step;
    s->unavailable[i] = s->a->store.unavailable;
    s->rebuilding[i] = s->a->store.rebuilding;
    s->fresh[i] = s->a->store.fresh;
    s->due[i] = s->a->store.due;
    s->calls++;
    if (s->armed) {
        s->armed = false;
        s->a->store.due = s->set_due;
        if (s->call_after_action) {
            calls before = calls_now(s->dev);
            wp_err e = wp_store_after_action(&s->a->store);
            vec_check(e == WP_ERR_OK, NULL, "1.12", "wp_store_after_action in the last step: %d",
                      (int)e);
            s->host_calls_in_after_action = all_since(s->dev, &before);
        }
    }
    s->dev->now_ms += s->advance;
}

/* ---- the host calls of start-up (1.13, 10.1, 1.2, 1.8) ---------------------- */

static void test_lock(void)
{
    wp_fake dev;
    app a;
    new_device(&dev, ":memory:");
    dev.locked = true;
    calls before = calls_now(&dev);
    wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_EXIT_ALREADY_RUNNING, NULL, "1.13",
              "lock held: error %d, exit %d", (int)e, (int)a.store.exit);
    vec_check(since(&dev, &before, WP_FAKE_CALL_TAKE_LOCK) == 1 && all_since(&dev, &before) == 1 &&
                  dev.value_count == 0 && dev.folder_count == 0,
              NULL, "1.13", "a second process did something besides asking for the lock");
    unsigned long n = all_since(&dev, &before);
    vec_check(wp_store_read_pass(&a.store) == WP_ERR_OK &&
                  wp_store_folder_changed(&a.store) == WP_ERR_OK &&
                  wp_store_thirty_seconds(&a.store) == WP_ERR_OK &&
                  wp_store_after_action(&a.store) == WP_ERR_OK && all_since(&dev, &before) == n,
              NULL, "1.13", "a store that exited did something");
    sapp_close(&a);
    wp_fake_free(&dev);

    /* Closing a store that was never opened (zeroed memory) is allowed (CONV-5). */
    wp_store zero;
    memset(&zero, 0, sizeof zero);
    wp_store_close(&zero);
}

static void test_first_run_calls(void)
{
    wp_fake dev;
    app a;
    new_device(&dev, ":memory:");
    calls before = calls_now(&dev);
    wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && !a.store.unavailable, NULL, "10.1",
              "first run: error %d, exit %d", (int)e, (int)a.store.exit);
    vec_check(since(&dev, &before, WP_FAKE_CALL_BYTES) == 1, NULL, "1.2",
              "a first run draws once (8 bytes), drew %lu times",
              since(&dev, &before, WP_FAKE_CALL_BYTES));
    size_t len;
    const uint8_t *id = wp_fake_get(&dev, WP_KEY_INSTALL_ID, &len);
    vec_check(id && len == 16 && memcmp(id, AA, 16) == 0 && strcmp(a.store.install_id, AA) == 0 &&
                  strcmp(a.store.own, AA ".log") == 0,
              NULL, "1.2", "the install id is not stored, or not the drawn one");
    const uint8_t *folder = wp_fake_get(&dev, WP_KEY_FOLDER, &len);
    vec_check(folder && len == strlen(ROOT) && memcmp(folder, ROOT, len) == 0 &&
                  strcmp(app_folder(&a), ROOT) == 0,
              NULL, "10.1", "the default folder's path is not stored and used");
    vec_check(wp_fake_folder_find(&dev, ROOT) != NULL &&
                  wp_fake_file_find(root_of(&dev), AA ".log") != NULL,
              NULL, "1.1", "the default folder and the own log were not created");
    vec_check(a.store.arena != NULL, NULL, "1.8", "store->arena is not made at open");
    vec_check(since(&dev, &before, WP_FAKE_CALL_NOW) == 1, NULL, "1.8",
              "the start's read pass read the clock %lu times, expected once",
              since(&dev, &before, WP_FAKE_CALL_NOW));
    sapp_end(&a, &dev);

    /* The second start: no draw, no put; the default folder is made again only if it is missing. */
    before = calls_now(&dev);
    e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK, NULL, "1.8", "second start: %d", (int)e);
    vec_check(since(&dev, &before, WP_FAKE_CALL_BYTES) == 0 &&
                  since(&dev, &before, WP_FAKE_CALL_PUT) == 0,
              NULL, "1.2", "a start with an id and a folder drew or stored");
    vec_check(since(&dev, &before, WP_FAKE_CALL_CREATE) == 1, NULL, "1.1",
              "the default folder is created at every start (create asked %lu times)",
              since(&dev, &before, WP_FAKE_CALL_CREATE));
    sapp_close(&a);

    /* An id and no folder: the default folder, its path stored; no draw. */
    wp_fake_free(&dev);
    new_device(&dev, ":memory:");
    put_text(&dev, WP_KEY_INSTALL_ID, "00000000000000ab");
    before = calls_now(&dev);
    e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
    const uint8_t *path = wp_fake_get(&dev, WP_KEY_FOLDER, &len);
    vec_check(e == WP_ERR_OK && since(&dev, &before, WP_FAKE_CALL_BYTES) == 0 && path &&
                  len == strlen(ROOT) && strcmp(a.store.install_id, "00000000000000ab") == 0,
              NULL, "10.1", "an id and no folder: no draw, the id kept, the default path stored");
    sapp_close(&a);
    wp_fake_free(&dev);
}

static void test_odd_keys(void)
{
    static const struct {
        const char *what;
        const char *key;
        const char *value;
        size_t len;
        bool bad_id; /* the install id is bad: a first run */
    } cases[] = {
        {"empty folder path", WP_KEY_FOLDER, "", 0, false},
        {"folder path with a NUL byte", WP_KEY_FOLDER, "/priv\0ate", 9, false},
        {"empty install id", WP_KEY_INSTALL_ID, "", 0, true},
        {"upper case id", WP_KEY_INSTALL_ID, "00000000000000AB", 16, true},
        {"15 digits", WP_KEY_INSTALL_ID, "00000000000000a", 15, true},
        {"17 digits", WP_KEY_INSTALL_ID, "000000000000000ab", 17, true},
        {"id with a NUL byte", WP_KEY_INSTALL_ID, "0000000000000a\0b", 16, true},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        wp_fake dev;
        app a;
        new_device(&dev, ":memory:");
        if (!cases[i].bad_id)
            put_text(&dev, WP_KEY_INSTALL_ID, "00000000000000ab");
        else
            put_text(&dev, WP_KEY_FOLDER, "/elsewhere");
        wp_fake_put(&dev, cases[i].key, (const uint8_t *)cases[i].value, cases[i].len);
        wp_fake_mkdir(&dev, "/elsewhere");
        calls before = calls_now(&dev);
        wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
        size_t len;
        const uint8_t *path = wp_fake_get(&dev, WP_KEY_FOLDER, &len);
        vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && !a.store.unavailable, NULL, "1.2",
                  "%s: error %d, exit %d", cases[i].what, (int)e, (int)a.store.exit);
        vec_check(path && len == strlen(ROOT) && memcmp(path, ROOT, len) == 0 &&
                      strcmp(app_folder(&a), ROOT) == 0,
                  NULL, "10.1", "%s: the default folder is not used and stored", cases[i].what);
        vec_check((since(&dev, &before, WP_FAKE_CALL_BYTES) == 1) == cases[i].bad_id, NULL, "1.2",
                  "%s: %lu draws", cases[i].what, since(&dev, &before, WP_FAKE_CALL_BYTES));
        const uint8_t *id = wp_fake_get(&dev, WP_KEY_INSTALL_ID, &len);
        vec_check(id && len == 16 && memcmp(id, a.store.install_id, 16) == 0 &&
                      wp_id_is_hex16(id, len),
                  NULL, "1.2", "%s: the install id stored is not the one in use", cases[i].what);
        sapp_close(&a);
        wp_fake_free(&dev);
    }
}

static void test_long_values(void)
{
    /* The interface never cuts a value: a longer one needs a larger buffer and a second ask. */
    wp_fake dev;
    app a;
    new_device(&dev, ":memory:");
    put_text(&dev, WP_KEY_INSTALL_ID, "00000000000000ab");
    char path[5001];
    path[0] = '/';
    memset(path + 1, 'p', sizeof path - 2);
    path[sizeof path - 1] = '\0';
    put_text(&dev, WP_KEY_FOLDER, path);
    wp_fake_mkdir(&dev, path);
    wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && !a.store.unavailable &&
                  strcmp(app_folder(&a), path) == 0,
              NULL, "1.2", "a folder path of 5000 bytes: error %d, exit %d", (int)e,
              (int)a.store.exit);
    vec_check(wp_fake_file_find(wp_fake_folder_find(&dev, path), "00000000000000ab.log") != NULL &&
                  wp_fake_folder_find(&dev, ROOT) == NULL,
              NULL, "1.1", "a folder that is not the default was created, or the log is elsewhere");
    sapp_close(&a);
    wp_fake_free(&dev);

    /* An install id value of 3000 bytes is not an id: a first run, and the draw is used. */
    new_device(&dev, ":memory:");
    char big[3001];
    memset(big, 'a', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    put_text(&dev, WP_KEY_INSTALL_ID, big);
    e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && strcmp(a.store.install_id, AA) == 0, NULL,
              "1.2", "a long install id value: error %d, id %s", (int)e, a.store.install_id);
    sapp_close(&a);
    wp_fake_free(&dev);
}

/* ---- private storage that fails (SPEC 1.2: the reference cannot show it) ---- */

static void test_storage_fails(void)
{
    static const struct {
        const char *what;
        bool id, folder; /* stored before the start */
        long fail_get, fail_put;
    } cases[] = {
        {"the first get (the install id) of a first run", false, false, 1, 0},
        {"the put of the new install id", false, false, 0, 1},
        {"the put of the default folder's path at a first run", false, false, 0, 2},
        {"the put of the folder path of an id and no folder", true, false, 0, 1},
        {"the get of the install id", true, true, 1, 0},
        {"the get of the folder path", true, true, 2, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        wp_fake dev;
        app a;
        new_device(&dev, ":memory:");
        if (cases[i].id)
            put_text(&dev, WP_KEY_INSTALL_ID, "00000000000000ab");
        if (cases[i].folder)
            put_text(&dev, WP_KEY_FOLDER, ROOT);
        dev.fail_get = cases[i].fail_get;
        dev.fail_put = cases[i].fail_put;
        calls before = calls_now(&dev);
        wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
        vec_check(e == WP_ERR_OK && a.store.exit == WP_EXIT_NO_LOCAL_DATA, NULL, "1.2",
                  "%s failed: error %d, exit %d, expected NO_LOCAL_DATA", cases[i].what, (int)e,
                  (int)a.store.exit);
        vec_check(since(&dev, &before, WP_FAKE_CALL_LIST) == 0 &&
                      since(&dev, &before, WP_FAKE_CALL_APPEND) == 0 &&
                      since(&dev, &before, WP_FAKE_CALL_CREATE) == 0 &&
                      since(&dev, &before, WP_FAKE_CALL_NOW) == 0,
                  NULL, "1.2", "%s failed and the app went on", cases[i].what);
        unsigned long n = all_since(&dev, &before);
        vec_check(wp_store_read_pass(&a.store) == WP_ERR_OK &&
                      wp_store_thirty_seconds(&a.store) == WP_ERR_OK &&
                      all_since(&dev, &before) == n,
                  NULL, "1.2", "%s failed and a pass ran after the exit", cases[i].what);
        sapp_close(&a);
        wp_fake_free(&dev);
    }
}

/* ---- the cache: found missing, junk, deleted, remade (1.9) ------------------ */

/* delete_cache of the host, watched: the store's cache must be closed (NULL) when it is asked. */
static wp_store *g_watch;
static int g_deletes, g_deletes_with_open_cache;
static bool (*g_real_delete)(void *ctx);

static bool watch_delete_cache(void *ctx)
{
    g_deletes++;
    if (g_watch && g_watch->cache != NULL)
        g_deletes_with_open_cache++;
    return g_real_delete(ctx);
}

static wp_err open_watched(app *a, wp_fake *dev, size_t good, size_t failing)
{
    static wp_host host;
    host = *wp_fake_host(dev);
    g_real_delete = host.private_storage.delete_cache;
    host.private_storage.delete_cache = watch_delete_cache;
    g_watch = &a->store;
    g_deletes = g_deletes_with_open_cache = 0;
    return sapp_open_host(a, dev, &host, good, failing, NULL, NULL);
}

static void test_cache_closed_before_delete(void)
{
    /* Close the cache before delete_cache (Windows cannot delete an open file), in every way a
       cache is deleted: found junk at start, found for another install, a failed transaction
       (the store's host copy is the watched one), and a rebuild due after an action. */
    wp_fake dev;
    app a;
    new_device_at(&dev, true);
    wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
    sapp_end(&a, &dev);
    wp_fake_cache_junk(&dev);
    e = open_watched(&a, &dev, 0, 0);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && g_deletes == 1 &&
                  g_deletes_with_open_cache == 0,
              NULL, "1.9", "a junk cache at start: %d deletes, %d with the cache open", g_deletes,
              g_deletes_with_open_cache);
    deliver_other(&dev);
    app_set_faults(&a, 0, 1);
    g_deletes = 0;
    e = wp_store_folder_changed(&a.store);
    app_rearm(&a);
    vec_check(e == WP_ERR_OK && g_deletes == 1 && g_deletes_with_open_cache == 0 &&
                  a.store.cache != NULL && has_entry(&a, "g"),
              NULL, "1.9", "a failed transaction: %d deletes, %d with the cache open", g_deletes,
              g_deletes_with_open_cache);
    a.store.due = WP_DUE_REBUILD;
    g_deletes = 0;
    e = wp_store_after_action(&a.store);
    app_rearm(&a);
    vec_check(e == WP_ERR_OK && g_deletes == 1 && g_deletes_with_open_cache == 0 &&
                  a.store.cache != NULL && has_entry(&a, "g"),
              NULL, "1.9", "a rebuild after an action: %d deletes, %d with the cache open",
              g_deletes, g_deletes_with_open_cache);
    sapp_end(&a, &dev);
    wp_fake_cache_delete(&dev);

    /* The cache of another install. */
    put_text(&dev, WP_KEY_INSTALL_ID, "00000000000000ab");
    e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
    sapp_end(&a, &dev);
    put_text(&dev, WP_KEY_INSTALL_ID, "00000000000000ac");
    e = open_watched(&a, &dev, 0, 0);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && g_deletes == 1 &&
                  g_deletes_with_open_cache == 0 &&
                  strcmp(a.store.install_id, "00000000000000ac") == 0,
              NULL, "1.9", "a cache of another install id: %d deletes, %d with the cache open",
              g_deletes, g_deletes_with_open_cache);
    sapp_close(&a);
    wp_fake_cache_delete(&dev);
    wp_fake_free(&dev);
    g_watch = NULL;
}

static void test_cache_cases(void)
{
    wp_fake dev;
    app a;

    /* Missing, with a folder that cannot be listed: the new cache stays "fresh", no pass ran. */
    new_device(&dev, ":memory:");
    wp_fake_mkdir(&dev, ROOT)->available = false;
    wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && a.store.unavailable && a.store.fresh &&
                  !a.store.rebuilding && a.store.cache != NULL,
              NULL, "1.9", "cache missing, folder unavailable: unavailable %d, fresh %d",
              (int)a.store.unavailable, (int)a.store.fresh);
    vec_check(a.store.due == WP_DUE_NONE, NULL, "1.10", "start-up in the mode left due set");
    /* thirty seconds with the folder still bad: an attempt that fails, nothing after its step. */
    calls before = calls_now(&dev);
    e = wp_store_thirty_seconds(&a.store);
    vec_check(e == WP_ERR_OK && a.store.unavailable && a.store.fresh, NULL, "1.10",
              "an attempt on a folder that cannot be used ended the mode or the fresh flag");
    vec_check(
        since(&dev, &before, WP_FAKE_CALL_CREATE) == 1 &&
            since(&dev, &before, WP_FAKE_CALL_NOW) == 0,
        NULL, "1.10",
        "the attempt asked for create %lu times and read the clock %lu times before it failed",
        since(&dev, &before, WP_FAKE_CALL_CREATE), since(&dev, &before, WP_FAKE_CALL_NOW));
    /* A folder change in the mode does no read pass. */
    before = calls_now(&dev);
    root_of(&dev)->available = true;
    e = wp_store_folder_changed(&a.store);
    vec_check(e == WP_ERR_OK && all_since(&dev, &before) == 0 && a.store.unavailable, NULL, "1.10",
              "a file changed in the mode: the store did something (%lu calls)",
              all_since(&dev, &before));
    /* The attempt that succeeds: the mode ends, fresh ends with the pass that reads a log. */
    e = wp_store_thirty_seconds(&a.store);
    vec_check(e == WP_ERR_OK && !a.store.unavailable && !a.store.fresh && a.store.exit == WP_OK,
              NULL, "1.10", "the attempt did not end the mode (unavailable %d, fresh %d)",
              (int)a.store.unavailable, (int)a.store.fresh);
    sapp_close(&a);
    wp_fake_free(&dev);
}

/* ---- the last step, its "now", the rebuild a new pass ------------------------ */

static void test_last_step(void)
{
    wp_fake dev;
    app a;
    seen s;
    new_device(&dev, ":memory:");
    memset(&s, 0, sizeof s);
    s.a = &a;
    s.dev = &dev;
    dev.now_ms = T + 123;
    calls before = calls_now(&dev);
    wp_err e = sapp_open(&a, &dev, 0, 0, seen_last_step, &s);
    vec_check(e == WP_ERR_OK && s.calls == 1 && s.now[0] == T + 123, NULL, "1.8",
              "the start's read pass: last step %d times with now %" PRId64, s.calls, s.now[0]);
    vec_check(s.in_last_step[0] && !s.unavailable[0] && s.due[0] == WP_DUE_NONE, NULL, "1.8",
              "in the last step: in_last_step %d, unavailable %d", (int)s.in_last_step[0],
              (int)s.unavailable[0]);
    vec_check(!a.store.in_last_step && a.store.last_step == seen_last_step, NULL, "1.8",
              "in_last_step stays set after the pass, or last_step was changed");
    /* The own log was read by the first pass: it is the pass that read a log. */
    vec_check(s.rebuilding[0] && !s.fresh[0], NULL, "1.9",
              "the start's pass read a log of a new cache: rebuilding %d, fresh %d",
              (int)s.rebuilding[0], (int)s.fresh[0]);
    (void)before;

    /* A clock reading out of range is 0 (0.1); one reading per pass. */
    dev.now_ms = -5;
    before = calls_now(&dev);
    e = wp_store_read_pass(&a.store);
    vec_check(e == WP_ERR_OK && s.calls == 2 && s.now[1] == 0 &&
                  since(&dev, &before, WP_FAKE_CALL_NOW) == 1,
              NULL, "0.1", "a clock below 0: last step now %" PRId64 ", %lu clock readings",
              s.now[1], since(&dev, &before, WP_FAKE_CALL_NOW));
    vec_check(!s.rebuilding[1], NULL, "1.9", "rebuilding is still set in the next pass");
    dev.now_ms = T + 500;

    /* A cache error in a pass that is not the rebuilding one: the pass ends without its last
       step, the rebuild is a new pass with its own "now" run at once (1.9). */
    deliver_other(&dev);
    app_set_faults(&a, 1, 1); /* the second transaction of the pass fails */
    before = calls_now(&dev);
    int last_before = s.calls;
    e = wp_store_folder_changed(&a.store);
    app_rearm(&a);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK, NULL, "1.9",
              "a failed transaction in a pass: error %d, exit %d", (int)e, (int)a.store.exit);
    vec_check(s.calls - last_before == 1 && since(&dev, &before, WP_FAKE_CALL_NOW) == 2, NULL,
              "1.9",
              "the failed pass and its rebuild: %d last steps (expected 1, the rebuild's), %lu "
              "clock readings (expected 2)",
              s.calls - last_before, since(&dev, &before, WP_FAKE_CALL_NOW));
    vec_check(s.rebuilding[s.calls - 1 < 4 ? s.calls - 1 : 3] && has_entry(&a, "f") &&
                  has_entry(&a, "g") && damaged_n(&a) == 1,
              NULL, "1.9", "the rebuild did not read the logs again into an empty cache");
    uint64_t pos;
    uint32_t head;
    vec_check(position_of(&a, OTHER, &pos, &head) && pos > 0 && !a.store.fresh, NULL, "1.9",
              "the rebuild left no position for the log it read");

    sapp_close(&a);
    wp_fake_free(&dev);
}

static void test_rebuilding_pass_exit(void)
{
    /* The cache found missing at start; a log in the folder; the first transaction after the
       cache was made fails (reading that log): the pass that rebuilds the cache hit a cache
       error: "Cannot open local data" (1.9). */
    wp_fake dev;
    app a;
    new_device(&dev, ":memory:");
    wp_fake_mkdir(&dev, ROOT);
    deliver_other(&dev);
    wp_err e = sapp_open(&a, &dev, 1, 1, NULL, NULL); /* create is transaction 0; the next fails */
    vec_check(e == WP_ERR_OK && a.store.exit == WP_EXIT_NO_LOCAL_DATA, NULL, "1.9",
              "a cache error in the rebuilding pass: error %d, exit %d", (int)e, (int)a.store.exit);
    calls before = calls_now(&dev);
    vec_check(wp_store_thirty_seconds(&a.store) == WP_ERR_OK &&
                  wp_store_after_action(&a.store) == WP_ERR_OK && all_since(&dev, &before) == 0,
              NULL, "1.9", "a store that exited went on");
    sapp_close(&a);
    wp_fake_free(&dev);

    /* An ordinary pass (cache found good) that meets a cache error does not exit. */
    new_device(&dev, ":memory:");
    wp_fake_mkdir(&dev, ROOT);
    e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
    deliver_other(&dev);
    app_set_faults(&a, 0, 1);
    e = wp_store_folder_changed(&a.store);
    app_rearm(&a);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && has_entry(&a, "f"), NULL, "1.9",
              "an ordinary pass with a failed transaction: exit %d", (int)a.store.exit);
    sapp_close(&a);
    wp_fake_free(&dev);

    /* A cache that cannot be deleted, or made: "Cannot open local data". */
    new_device_at(&dev, true);
    e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
    sapp_end(&a, &dev);
    wp_fake_cache_junk(&dev);
    dev.fail_delete_cache = true;
    e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_EXIT_NO_LOCAL_DATA, NULL, "1.9",
              "delete_cache failing: error %d, exit %d", (int)e, (int)a.store.exit);
    sapp_close(&a);
    wp_fake_cache_delete(&dev);
    wp_fake_free(&dev);
}

/* ---- the attempt: each step, nothing after the step that fails ------------------ */

static void test_attempt_steps(void)
{
    wp_fake dev;
    app a;
    seen s;

    /* Step 1: the default folder cannot be created: nothing after it (no repair, no listing). */
    new_device(&dev, ":memory:");
    dev.fail_create = true;
    calls before = calls_now(&dev);
    wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && a.store.unavailable, NULL, "1.10",
              "a default folder that cannot be created: error %d, unavailable %d", (int)e,
              (int)a.store.unavailable);
    vec_check(since(&dev, &before, WP_FAKE_CALL_CREATE) == 1 && folder_since(&dev, &before) == 1 &&
                  since(&dev, &before, WP_FAKE_CALL_NOW) == 0,
              NULL, "1.10", "start-up went on after the default folder could not be created");
    before = calls_now(&dev);
    e = wp_store_thirty_seconds(&a.store);
    vec_check(e == WP_ERR_OK && a.store.unavailable &&
                  since(&dev, &before, WP_FAKE_CALL_CREATE) == 1 &&
                  folder_since(&dev, &before) == 1,
              NULL, "1.10", "an attempt went on after the default folder could not be created");
    sapp_close(&a);
    wp_fake_free(&dev);

    new_device(&dev, ":memory:");
    memset(&s, 0, sizeof s);
    s.a = &a;
    s.dev = &dev;
    e = sapp_open(&a, &dev, 0, 0, seen_last_step, &s);
    if (e != WP_ERR_OK || s.calls != 1)
        vec_die("setup of the attempt checks");
    int steps = s.calls;

    /* Into the mode: the folder cannot be listed. */
    root_of(&dev)->available = false;
    e = wp_store_folder_changed(&a.store);
    vec_check(e == WP_ERR_OK && a.store.unavailable && s.calls == steps, NULL, "1.10",
              "a folder that cannot be listed: unavailable %d, a last step ran",
              (int)a.store.unavailable);
    root_of(&dev)->available = true;

    /* Step 2: the repair fails (the own log cannot be opened): no listing, no pass. */
    wp_fake_file_at(root_of(&dev), a.store.own)->unopenable = true;
    before = calls_now(&dev);
    e = wp_store_thirty_seconds(&a.store);
    vec_check(e == WP_ERR_OK && a.store.unavailable && s.calls == steps, NULL, "1.10",
              "attempt: the repair failed but the mode ended or a last step ran");
    vec_check(since(&dev, &before, WP_FAKE_CALL_CREATE) == 1 &&
                  since(&dev, &before, WP_FAKE_CALL_LIST) == 0 &&
                  since(&dev, &before, WP_FAKE_CALL_NOW) == 0,
              NULL, "1.10", "an attempt went on after its repair failed (%lu lists, %lu readings)",
              since(&dev, &before, WP_FAKE_CALL_LIST), since(&dev, &before, WP_FAKE_CALL_NOW));
    wp_fake_file_at(root_of(&dev), a.store.own)->unopenable = false;

    /* Step 3: the pass stops at an own-id log it cannot read: no last step, the mode stays. */
    uint8_t line[256];
    size_t n = make_line(line, sizeof line, T, "f", 1);
    wp_fake_deliver(root_of(&dev), AA ".from-1-0.log", line, n);
    wp_fake_file_at(root_of(&dev), AA ".from-1-0.log")->unreadable = true;
    e = wp_store_thirty_seconds(&a.store);
    vec_check(e == WP_ERR_OK && a.store.unavailable && s.calls == steps, NULL, "1.10",
              "attempt: an unreadable own-id log ended the mode or ran a last step");

    /* Success: the mode ends before the pass's last step, so 6.3 is evaluated in that pass. */
    wp_fake_file_at(root_of(&dev), AA ".from-1-0.log")->unreadable = false;
    dev.now_ms = T + 777;
    e = wp_store_thirty_seconds(&a.store);
    vec_check(e == WP_ERR_OK && !a.store.unavailable && s.calls == steps + 1 &&
                  !s.unavailable[steps] && s.now[steps] == T + 777,
              NULL, "1.10",
              "the attempt that succeeds: the mode must be over, with the pass's now, in the "
              "last step (last steps %d)",
              s.calls - steps);
    vec_check(has_entry(&a, "f"), NULL, "1.10", "the attempt's pass did not read the log");

    /* A file that changes in the mode starts nothing. */
    a.store.unavailable = true;
    before = calls_now(&dev);
    vec_check(wp_store_folder_changed(&a.store) == WP_ERR_OK && all_since(&dev, &before) == 0, NULL,
              "1.10", "a changed file in the mode started a pass");
    a.store.unavailable = false;
    /* Out of the mode, 30 seconds are a read pass: no create, no repair. */
    before = calls_now(&dev);
    e = wp_store_thirty_seconds(&a.store);
    vec_check(e == WP_ERR_OK && since(&dev, &before, WP_FAKE_CALL_CREATE) == 0 &&
                  since(&dev, &before, WP_FAKE_CALL_APPEND) == 0 &&
                  since(&dev, &before, WP_FAKE_CALL_LIST) == 1 && s.calls == steps + 2,
              NULL, "1.8", "30 seconds outside the mode: %lu creates, %lu lists",
              since(&dev, &before, WP_FAKE_CALL_CREATE), since(&dev, &before, WP_FAKE_CALL_LIST));
    sapp_close(&a);
    wp_fake_free(&dev);
}

/* ---- due: after an action and after the last step ---------------------------------- */

static void test_due(void)
{
    wp_fake dev;
    app a;
    seen s;

    /* Nothing due: after_action does nothing. */
    new_device(&dev, ":memory:");
    memset(&s, 0, sizeof s);
    s.a = &a;
    s.dev = &dev;
    wp_err e = sapp_open(&a, &dev, 0, 0, seen_last_step, &s);
    calls before = calls_now(&dev);
    vec_check(e == WP_ERR_OK && wp_store_after_action(&a.store) == WP_ERR_OK &&
                  all_since(&dev, &before) == 0,
              NULL, "1.12", "after an action with nothing due the store did something");

    /* CATCH_UP: the own log is repaired (a torn line ends with a newline), then a read pass, due
       cleared before it runs. */
    uint8_t line[256];
    size_t n = make_line(line, sizeof line, T, "f", 1);
    uint8_t torn[300];
    memcpy(torn, line, n);
    memcpy(torn + n, "0000 {\"l\":", 10);
    wp_fake_deliver(root_of(&dev), a.store.own, torn, n + 10);
    a.store.due = WP_DUE_CATCH_UP;
    int steps = s.calls;
    e = wp_store_after_action(&a.store);
    const wp_fake_file *own = wp_fake_file_find(root_of(&dev), a.store.own);
    vec_check(e == WP_ERR_OK && a.store.due == WP_DUE_NONE && s.calls == steps + 1 &&
                  s.due[s.calls - 1 < 4 ? s.calls - 1 : 3] == WP_DUE_NONE,
              NULL, "1.12",
              "catch-up: error %d, due %d, last steps %d (expected 1, with due cleared)", (int)e,
              (int)a.store.due, s.calls - steps);
    vec_check(own && own->len == n + 11 && own->data[own->len - 1] == '\n' && has_entry(&a, "f"),
              NULL, "1.8", "the catch-up did not repair the own log and read it");
    uint64_t pos;
    uint32_t head;
    vec_check(position_of(&a, a.store.own, &pos, &head) && pos == n + 11 &&
                  head == wp_crc32(own->data, own->len),
              NULL, "1.7", "the read pass after the catch-up left a wrong pos or head");

    /* CATCH_UP with a repair that fails: the mode, no pass. */
    wp_fake_file_at(root_of(&dev), a.store.own)->unopenable = true;
    a.store.due = WP_DUE_CATCH_UP;
    steps = s.calls;
    e = wp_store_after_action(&a.store);
    vec_check(e == WP_ERR_OK && a.store.unavailable && a.store.due == WP_DUE_NONE &&
                  s.calls == steps,
              NULL, "1.12", "a failed repair after an action: unavailable %d, last steps %d",
              (int)a.store.unavailable, s.calls - steps);
    wp_fake_file_at(root_of(&dev), a.store.own)->unopenable = false;
    wp_store_thirty_seconds(&a.store);
    vec_check(!a.store.unavailable, NULL, "1.10", "the attempt did not end the mode");

    /* REBUILD: the cache is deleted and remade, a read pass rebuilds it from empty (N counted). */
    deliver_other(&dev);
    wp_store_folder_changed(&a.store);
    vec_check(has_entry(&a, "g"), NULL, "1.7", "setup: the log was not read");
    a.store.due = WP_DUE_REBUILD;
    steps = s.calls;
    before = calls_now(&dev);
    e = wp_store_after_action(&a.store);
    app_rearm(&a);
    vec_check(e == WP_ERR_OK && a.store.due == WP_DUE_NONE && a.store.exit == WP_OK &&
                  s.calls == steps + 1 && since(&dev, &before, WP_FAKE_CALL_DELETE_CACHE) == 1 &&
                  since(&dev, &before, WP_FAKE_CALL_NOW) == 1,
              NULL, "1.9", "rebuild after an action: error %d, deletes %lu, last steps %d", (int)e,
              since(&dev, &before, WP_FAKE_CALL_DELETE_CACHE), s.calls - steps);
    /* Two damaged lines: the junk line of the other log and the torn line of the own log. */
    vec_check(has_entry(&a, "f") && has_entry(&a, "g") && damaged_n(&a) == 2 && a.store.cache, NULL,
              "1.9", "the rebuild did not read every log into an empty cache");

    /* Due set inside the last step: after_action does nothing there; the pass runs it when it
       ends, as a new pass. */
    s.set_due = WP_DUE_CATCH_UP;
    s.call_after_action = true;
    s.armed = true;
    steps = s.calls;
    before = calls_now(&dev);
    e = wp_store_folder_changed(&a.store);
    vec_check(e == WP_ERR_OK && s.host_calls_in_after_action == 0, NULL, "1.12",
              "after_action inside the last step did something (%lu host calls)",
              s.host_calls_in_after_action);
    vec_check(s.calls == steps + 2 && a.store.due == WP_DUE_NONE &&
                  since(&dev, &before, WP_FAKE_CALL_NOW) == 2,
              NULL, "1.12",
              "the pass did not run due when it ended: %d last steps, due %d, %lu readings",
              s.calls - steps, (int)a.store.due, since(&dev, &before, WP_FAKE_CALL_NOW));
    sapp_close(&a);
    wp_fake_free(&dev);

    /* REBUILD set in a last step of the rebuilding pass cannot be run as a second rebuild: the
       store only runs due when the app has not ended. */
    new_device(&dev, ":memory:");
    memset(&s, 0, sizeof s);
    s.a = &a;
    s.dev = &dev;
    s.set_due = WP_DUE_REBUILD;
    s.armed = true;
    e = sapp_open(&a, &dev, 0, 0, seen_last_step, &s);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && s.calls == 2 && a.store.due == WP_DUE_NONE,
              NULL, "1.9", "a rebuild due after the start's last step: exit %d, %d last steps",
              (int)a.store.exit, s.calls);
    sapp_close(&a);
    wp_fake_free(&dev);
}

#ifdef WP_HAS_CHANGE_TOKEN
/* ---- the change token (WO-3.02) ------------------------------------------------------ */

static void check_token(wp_store_token a, wp_store_token b, bool want_equal, const char *what)
{
    vec_check(wp_store_token_equal(a, b) == want_equal, NULL, "1.7",
              "%s: tokens (%llu, %llu) and (%llu, %llu) are %s", what, (unsigned long long)a.serial,
              (unsigned long long)a.commits, (unsigned long long)b.serial,
              (unsigned long long)b.commits, want_equal ? "not equal" : "equal");
}

static void test_token(void)
{
    /* Equality compares both members, and equal is symmetric. */
    wp_store_token x = {1, 2};
    check_token(x, (wp_store_token){1, 2}, true, "same");
    check_token(x, (wp_store_token){1, 3}, false, "commits differ");
    check_token(x, (wp_store_token){2, 2}, false, "serial differs");
    check_token((wp_store_token){2, 2}, x, false, "serial differs, reversed");

    /* A store with no cache: (cache_serial, 0).  Zeroed memory has no serial yet. */
    wp_store zero;
    memset(&zero, 0, sizeof zero);
    wp_store_token none = wp_store_token_now(&zero);
    vec_check(none.serial == 0 && none.commits == 0, NULL, "1.7", "no cache: token (%llu, %llu)",
              (unsigned long long)none.serial, (unsigned long long)none.commits);
    zero.cache_serial = 7;
    none = wp_store_token_now(&zero);
    vec_check(none.serial == 7 && none.commits == 0, NULL, "1.7", "no cache: token (%llu, %llu)",
              (unsigned long long)none.serial, (unsigned long long)none.commits);

    wp_fake dev;
    app a;
    new_device(&dev, ":memory:");
    wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && a.store.cache, NULL, "1.7",
              "setup: error %d, exit %d", (int)e, (int)a.store.exit);
    wp_store_token start = wp_store_token_now(&a.store);
    vec_check(start.serial >= 1 && start.commits >= 1, NULL, "1.7",
              "after start-up: token (%llu, %llu): the cache was made and committed once at least",
              (unsigned long long)start.serial, (unsigned long long)start.commits);

    /* A read pass that found nothing new, 30 seconds, an action with nothing due: equal. */
    wp_store_folder_changed(&a.store);
    wp_store_token t = wp_store_token_now(&a.store);
    check_token(t, wp_store_token_now(&a.store), true, "asked twice");
    wp_store_folder_changed(&a.store);
    check_token(t, wp_store_token_now(&a.store), true, "a read pass that found nothing new");
    wp_store_thirty_seconds(&a.store);
    check_token(t, wp_store_token_now(&a.store), true, "30 seconds with nothing new");
    vec_check(wp_store_after_action(&a.store) == WP_ERR_OK, NULL, "1.12", "after_action");
    check_token(t, wp_store_token_now(&a.store), true, "after an action with nothing due");

    /* A read pass that applied a line: the commits move, the serial does not. */
    deliver_other(&dev); /* a line, a damaged line, a line */
    wp_store_folder_changed(&a.store);
    wp_store_token applied = wp_store_token_now(&a.store);
    check_token(t, applied, false, "a read pass that applied lines");
    vec_check(applied.serial == t.serial && applied.commits > t.commits, NULL, "1.7",
              "a read pass: token (%llu, %llu) after (%llu, %llu)", (unsigned long long)t.serial,
              (unsigned long long)t.commits, (unsigned long long)applied.serial,
              (unsigned long long)applied.commits);
    wp_store_folder_changed(&a.store);
    check_token(applied, wp_store_token_now(&a.store), true, "the next pass found nothing new");

    /* A damaged line alone: its log's pos moves, that is a commit. */
    wp_fake_deliver(root_of(&dev), "00000000000000cc.log", (const uint8_t *)"junk\n", 5);
    wp_store_folder_changed(&a.store);
    wp_store_token damaged = wp_store_token_now(&a.store);
    vec_check(damaged.serial == applied.serial, NULL, "1.7", "a read pass changed the serial");
    check_token(applied, damaged, false, "a read pass that counted a damaged line");
    wp_store_folder_changed(&a.store);
    check_token(damaged, wp_store_token_now(&a.store), true, "after the damaged line was counted");

    /* A rebuild remakes the cache: the serial moves, whatever the commits are. */
    a.store.due = WP_DUE_REBUILD;
    e = wp_store_after_action(&a.store);
    app_rearm(&a);
    wp_store_token rebuilt = wp_store_token_now(&a.store);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && a.store.cache, NULL, "1.9",
              "rebuild: error %d exit %d", (int)e, (int)a.store.exit);
    vec_check(rebuilt.serial > damaged.serial, NULL, "1.9", "rebuild: serial %llu after %llu",
              (unsigned long long)rebuilt.serial, (unsigned long long)damaged.serial);
    check_token(damaged, rebuilt, false, "after a rebuild");
    /* A remade cache counts from its own start: the same commits as an older cache is possible,
       so the serial alone tells them apart.  Whatever the count, a token with the old serial
       and the new commits is not this cache's. */
    check_token(rebuilt, (wp_store_token){damaged.serial, rebuilt.commits}, false,
                "the old serial with the new commits");

    /* Closing assigns the cache: the serial moves again, and no cache has no commits. */
    uint64_t before_close = a.store.cache_serial;
    wp_store_close(&a.store);
    wp_store_token closed = wp_store_token_now(&a.store);
    vec_check(a.store.cache_serial > before_close && closed.serial == a.store.cache_serial &&
                  closed.commits == 0,
              NULL, "1.7", "after close: serial %llu (was %llu), commits %llu",
              (unsigned long long)a.store.cache_serial, (unsigned long long)before_close,
              (unsigned long long)closed.commits);
    memset(&a.store, 0, sizeof a.store);
    a.alive = false;
    wp_fake_free(&dev);
}
#endif

/* ---- everything does nothing once the app has ended -------------------------------- */

static void test_ended(void)
{
    wp_fake dev;
    app a;
    new_device(&dev, ":memory:");
    wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
    a.store.exit = WP_RESTART;
    a.store.due = WP_DUE_REBUILD;
    calls before = calls_now(&dev);
    e = wp_store_read_pass(&a.store);
    e = e == WP_ERR_OK ? wp_store_folder_changed(&a.store) : e;
    e = e == WP_ERR_OK ? wp_store_thirty_seconds(&a.store) : e;
    e = e == WP_ERR_OK ? wp_store_after_action(&a.store) : e;
    vec_check(e == WP_ERR_OK && all_since(&dev, &before) == 0, NULL, "1.9",
              "a store whose exit is set did something (%lu calls)", all_since(&dev, &before));
    a.store.exit = WP_OK;
    a.store.due = WP_DUE_NONE;
    sapp_close(&a);
    wp_fake_free(&dev);
}

/* ---- every allocation failing in turn ------------------------------------------------ */

static void test_out_of_memory(void)
{
    wp_fake dev;
    app a;
    bool reached_end = false;
    for (long k = 0; k < 300 && !reached_end; k++) {
        new_device(&dev, ":memory:");
        put_text(&dev, WP_KEY_INSTALL_ID, "00000000000000ab");
        put_text(&dev, WP_KEY_FOLDER, "/some/folder/for/the/oom/sweep");
        wp_fake_mkdir(&dev, "/some/folder/for/the/oom/sweep");
        wp_buf_fail_after(k);
        wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.8",
                  "wp_store_open with allocation %ld failing gave error %d", k, (int)e);
        /* An allocation that fails inside the cache's creation may be reported as the exit of 1.9
           (WO-2.11 req 3 does not say): both ends are allowed; the sweep ends at a clean start. */
        vec_check(e == WP_ERR_NO_MEMORY || a.store.exit == WP_OK ||
                      a.store.exit == WP_EXIT_NO_LOCAL_DATA,
                  NULL, "1.8", "k=%ld: error %d, exit %d", k, (int)e, (int)a.store.exit);
        if (e == WP_ERR_OK && a.store.exit == WP_OK) {
            reached_end = true;
            vec_check(!a.store.unavailable, NULL, "1.8",
                      "k=%ld: the start that survived is in the mode", k);
        }
        sapp_close(&a); /* a failed open is closed without a leak (ASan) */
        wp_fake_free(&dev);
    }
    vec_check(reached_end, NULL, "1.8", "wp_store_open still failed with 300 allocations allowed");

    /* A read pass out of memory: error or done, then a pass that is run again gives the same cache. */
    reached_end = false;
    for (long k = 0; k < 300 && !reached_end; k++) {
        new_device(&dev, ":memory:");
        wp_fake_mkdir(&dev, ROOT);
        deliver_other(&dev);
        wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
        if (e != WP_ERR_OK)
            vec_die("setup of the out of memory sweep");
        wp_fake_deliver(root_of(&dev), "00000000000000cc.log", (const uint8_t *)"x\n", 2);
        wp_buf_fail_after(k);
        e = wp_store_read_pass(&a.store);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.8",
                  "a read pass with allocation %ld failing gave error %d", k, (int)e);
        if (e == WP_ERR_OK)
            reached_end = true;
        e = wp_store_read_pass(&a.store);
        vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && has_entry(&a, "f") &&
                      has_entry(&a, "g"),
                  NULL, "1.8", "k=%ld: a pass run again did not read the logs", k);
        sapp_close(&a);
        wp_fake_free(&dev);
    }
    vec_check(reached_end, NULL, "1.8", "a read pass still failed with 300 allocations allowed");
}

/* ---- more memory failing, the storage that fails, a core without a cache ------------------- */

static bool g_get_fails_for_folder;
static const wp_private *g_real_private;

/* The host's get, except that the folder key cannot be read. */
static bool get_without_folder(void *ctx, const char *key, uint8_t *out, size_t cap, size_t *len)
{
    (void)ctx;
    if (g_get_fails_for_folder && strcmp(key, WP_KEY_FOLDER) == 0) {
        *len = 0;
        return false;
    }
    return g_real_private->get(g_real_private->ctx, key, out, cap, len);
}

/* 1.2: the folder key cannot be read after the install id could: Cannot open local data. */
static void test_folder_key_unreadable(void)
{
    wp_fake dev;
    app a;
    new_device(&dev, ":memory:");
    put_text(&dev, WP_KEY_INSTALL_ID, "00000000000000ab");
    put_text(&dev, WP_KEY_FOLDER, ROOT);
    wp_host host = *wp_fake_host(&dev);
    g_real_private = &wp_fake_host(&dev)->private_storage;
    host.private_storage.get = get_without_folder;
    g_get_fails_for_folder = true;
    calls before = calls_now(&dev);
    wp_err e = sapp_open_host(&a, &dev, &host, 0, 0, NULL, NULL);
    g_get_fails_for_folder = false;
    vec_check(e == WP_ERR_OK && a.store.exit == WP_EXIT_NO_LOCAL_DATA &&
                  since(&dev, &before, WP_FAKE_CALL_LIST) == 0 &&
                  since(&dev, &before, WP_FAKE_CALL_APPEND) == 0,
              NULL, "1.2", "an unreadable folder key: error %d, exit %d", (int)e,
              (int)a.store.exit);
    sapp_close(&a);
    wp_fake_free(&dev);
}

/* A path longer than the first buffer of a value (64 bytes), as the folder key or as the default
   folder: growing the buffer can run out of memory, and the start then says so. */
static void test_identity_memory(void)
{
    static char longpath[300];
    memset(longpath, 'p', sizeof longpath - 1);
    longpath[0] = '/';
    longpath[sizeof longpath - 1] = '\0';
    for (int how = 0; how < 3; how++) {
        bool reached_end = false;
        for (long k = 0; k < 300 && !reached_end; k++) {
            wp_fake dev;
            app a;
            new_device(&dev, ":memory:");
            wp_host host = *wp_fake_host(&dev);
            if (how == 0) { /* an id and a long folder key */
                put_text(&dev, WP_KEY_INSTALL_ID, "00000000000000ab");
                put_text(&dev, WP_KEY_FOLDER, longpath);
                wp_fake_mkdir(&dev, longpath);
            } else if (how == 1) { /* a first run with a long default folder */
                host.private_storage.default_folder = longpath;
                wp_fake_mkdir(&dev, longpath);
            } else { /* an id, an empty folder key and a long default folder */
                put_text(&dev, WP_KEY_INSTALL_ID, "00000000000000ab");
                put_text(&dev, WP_KEY_FOLDER, "");
                host.private_storage.default_folder = longpath;
                wp_fake_mkdir(&dev, longpath);
            }
            wp_buf_fail_after(k);
            wp_err e = sapp_open_host(&a, &dev, &host, 0, 0, NULL, NULL);
            wp_buf_fail_after(-1);
            vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.8",
                      "case %d: open with allocation %ld failing gave error %d", how, k, (int)e);
            if (e == WP_ERR_OK && a.store.exit == WP_OK) {
                reached_end = true;
                vec_check(strcmp(app_folder(&a), longpath) == 0, NULL, "1.2",
                          "case %d: the folder in use is not the long path", how);
            }
            sapp_close(&a);
            wp_fake_free(&dev);
        }
        vec_check(reached_end, NULL, "1.8", "case %d: the open still failed with 300 allocations",
                  how);
    }
}

/* wp_store_copy_host: the strings are copied into the store's own memory; a host without a default
   folder or a cache path is copied as it is, and running out of memory is reported. */
static void test_copy_host(void)
{
    wp_fake dev;
    new_device(&dev, ":memory:");
    wp_host host = *wp_fake_host(&dev);
    static const struct {
        bool folder, cache;
    } have[] = {{true, true}, {false, true}, {true, false}, {false, false}};
    for (size_t i = 0; i < 4; i++) {
        wp_store store;
        memset(&store, 0, sizeof store);
        wp_host h = host;
        h.private_storage.default_folder = have[i].folder ? "/the/default/folder" : NULL;
        h.private_storage.cache_path = have[i].cache ? ":memory:" : NULL;
        wp_err e = wp_store_copy_host(&store, &h);
        const wp_private *p = &store.host.private_storage;
        vec_check(e == WP_ERR_OK &&
                      (have[i].folder ? p->default_folder &&
                                            p->default_folder != h.private_storage.default_folder &&
                                            strcmp(p->default_folder, "/the/default/folder") == 0
                                      : p->default_folder == NULL) &&
                      (have[i].cache ? p->cache_path && strcmp(p->cache_path, ":memory:") == 0
                                     : p->cache_path == NULL),
                  NULL, "1.1", "copy of a host (folder %d, cache %d): error %d",
                  (int)have[i].folder, (int)have[i].cache, (int)e);
        wp_arena_free(store.keep);
    }
    /* out of memory in turn; the default folder is longer than a block, so that the cache path needs
       a block of its own */
    static char huge[70000];
    memset(huge, 'h', sizeof huge - 1);
    for (int how = 0; how < 2; how++) {
        bool reached_end = false;
        for (long k = 0; k < 20 && !reached_end; k++) {
            wp_store store;
            memset(&store, 0, sizeof store);
            wp_host h = host;
            h.private_storage.default_folder = how == 0 ? "/the/default/folder" : huge;
            h.private_storage.cache_path = ":memory:";
            wp_buf_fail_after(k);
            wp_err e = wp_store_copy_host(&store, &h);
            wp_buf_fail_after(-1);
            vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.8",
                      "copy of a host with allocation %ld failing gave error %d", k, (int)e);
            if (e == WP_ERR_OK) {
                reached_end = true;
                vec_check(strcmp(store.host.private_storage.cache_path, ":memory:") == 0, NULL,
                          "1.8", "the copy of the cache path is wrong");
            }
            wp_arena_free(store.keep); /* what wp_store_close does */
        }
        vec_check(reached_end, NULL, "1.8", "the copy of a host still failed with 20 allocations");
    }
    wp_fake_free(&dev);
}

/* SQLite running out of memory in turn: at the start (the cache file is opened), in a pass, and in
   the rebuild that an action leaves due.  An error, or done; and the same call run again works. */
static void test_sqlite_memory(void)
{
    wp_fake dev;
    app a;
    bool reached_end = false;
    for (long k = 0; k < 4000 && !reached_end; k++) {
        new_device_at(&dev, true);
        put_text(&dev, WP_KEY_INSTALL_ID, "00000000000000aa");
        put_text(&dev, WP_KEY_FOLDER, ROOT);
        wp_fake_mkdir(&dev, ROOT);
        deliver_other(&dev);
        wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL); /* makes the cache file */
        if (e != WP_ERR_OK)
            vec_die("setup of the SQLite memory sweep");
        sapp_end(&a, &dev);
        sq_fail_after(k);
        e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
        bool fired = sq_countdown < 0;
        sq_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.8",
                  "open with SQLite allocation %ld failing gave error %d", k, (int)e);
        if (e == WP_ERR_OK && a.store.exit == WP_OK && !fired)
            reached_end = true;
        if (e == WP_ERR_OK && a.store.exit == WP_OK)
            vec_check(has_entry(&a, "g") || a.store.unavailable, NULL, "1.8",
                      "k=%ld: the open that went on did not read the log", k);
        sapp_end(&a, &dev);
        wp_fake_cache_delete(&dev);
        wp_fake_free(&dev);
    }
    vec_check(reached_end, NULL, "1.8", "the open still failed with 4000 SQLite allocations");

    for (int what = 0; what < 2; what++) { /* a read pass; the rebuild that is due */
        reached_end = false;
        for (long k = 0; k < 4000 && !reached_end; k++) {
            new_device_at(&dev, true);
            wp_fake_mkdir(&dev, ROOT);
            wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
            if (e != WP_ERR_OK)
                vec_die("setup of the SQLite memory sweep");
            deliver_other(&dev);
            if (what == 1)
                a.store.due = WP_DUE_REBUILD;
            sq_fail_after(k);
            e = what == 0 ? wp_store_read_pass(&a.store) : wp_store_after_action(&a.store);
            bool fired = sq_countdown < 0;
            sq_fail_after(-1);
            vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.8",
                      "case %d: SQLite allocation %ld failing gave error %d", what, k, (int)e);
            if (e == WP_ERR_OK && !fired)
                reached_end = true;
            if (a.store.exit == WP_OK) {
                e = what == 0 ? wp_store_read_pass(&a.store) : wp_store_after_action(&a.store);
                if (what == 1 && e == WP_ERR_OK && a.store.cache)
                    e = wp_store_read_pass(&a.store);
                vec_check(e == WP_ERR_OK && a.store.cache && has_entry(&a, "f") &&
                              has_entry(&a, "g"),
                          NULL, "1.8", "case %d, k=%ld: the call run again did not read the logs",
                          what, k);
            }
            sapp_end(&a, &dev);
            wp_fake_cache_delete(&dev);
            wp_fake_free(&dev);
        }
        vec_check(reached_end, NULL, "1.8", "case %d: still failing with 4000 SQLite allocations",
                  what);
    }
}

/* The rebuild that is due, run out of memory (core memory this time). */
static void test_rebuild_memory(void)
{
    wp_fake dev;
    app a;
    bool reached_end = false;
    for (long k = 0; k < 300 && !reached_end; k++) {
        new_device_at(&dev, true);
        wp_fake_mkdir(&dev, ROOT);
        wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
        if (e != WP_ERR_OK)
            vec_die("setup of the rebuild sweep");
        deliver_other(&dev);
        a.store.due = WP_DUE_REBUILD;
        wp_buf_fail_after(k);
        e = wp_store_after_action(&a.store);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.9",
                  "a rebuild with allocation %ld failing gave error %d", k, (int)e);
        if (e == WP_ERR_OK)
            reached_end = true;
        else
            vec_check(a.store.due == WP_DUE_REBUILD || a.store.cache != NULL, NULL, "1.9",
                      "k=%ld: out of memory in the rebuild, and nothing is due", k);
        e = wp_store_after_action(&a.store);
        if (e == WP_ERR_OK && a.store.cache == NULL && a.store.exit == WP_OK)
            e = wp_store_ensure_cache(&a.store);
        if (a.store.exit == WP_OK && a.store.cache)
            e = wp_store_read_pass(&a.store);
        vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && a.store.cache && has_entry(&a, "f") &&
                      has_entry(&a, "g"),
                  NULL, "1.9", "k=%ld: the rebuild run again did not read the logs: error %d", k,
                  (int)e);
        sapp_end(&a, &dev);
        wp_fake_cache_delete(&dev);
        wp_fake_free(&dev);
    }
    vec_check(reached_end, NULL, "1.9", "the rebuild still failed with 300 allocations");
}

typedef enum { ENTRY_READ_PASS, ENTRY_FOLDER_CHANGED, ENTRY_THIRTY, ENTRY_COUNT } entry_point;

static wp_err call_entry(app *a, entry_point which)
{
    switch (which) {
    case ENTRY_READ_PASS:
        return wp_store_read_pass(&a->store);
    case ENTRY_FOLDER_CHANGED:
        return wp_store_folder_changed(&a->store);
    default:
        return wp_store_thirty_seconds(&a->store);
    }
}

/* 1.9: an entry point of a store with no cache makes one first (wp_store_ensure_cache): when the old
   file cannot be deleted the app ends; when memory runs out the call says so and the rebuild stays due. */
static void test_entry_points_without_cache(void)
{
    for (entry_point which = 0; which < ENTRY_COUNT; which++) {
        wp_fake dev;
        app a;
        new_device_at(&dev, true);
        wp_fake_mkdir(&dev, ROOT);
        deliver_other(&dev);
        wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
        if (e != WP_ERR_OK)
            vec_die("setup");
        wp_cache_close(a.store.cache);
        a.store.cache = NULL;
        dev.fail_delete_cache = true;
        calls before = calls_now(&dev);
        e = call_entry(&a, which);
        vec_check(e == WP_ERR_OK && a.store.exit == WP_EXIT_NO_LOCAL_DATA &&
                      since(&dev, &before, WP_FAKE_CALL_NOW) == 0,
                  NULL, "1.9", "entry %d, no cache, no delete: error %d, exit %d", (int)which,
                  (int)e, (int)a.store.exit);
        dev.fail_delete_cache = false;
        sapp_end(&a, &dev);
        wp_fake_cache_delete(&dev);
        wp_fake_free(&dev);

        bool reached_end = false;
        for (long k = 0; k < 200 && !reached_end; k++) {
            new_device_at(&dev, true);
            wp_fake_mkdir(&dev, ROOT);
            deliver_other(&dev);
            e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
            if (e != WP_ERR_OK)
                vec_die("setup");
            wp_cache_close(a.store.cache);
            a.store.cache = NULL;
            wp_buf_fail_after(k);
            e = call_entry(&a, which);
            wp_buf_fail_after(-1);
            vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.9",
                      "entry %d, no cache, allocation %ld failing: error %d", (int)which, k,
                      (int)e);
            if (e == WP_ERR_NO_MEMORY) {
                vec_check((a.store.cache != NULL || a.store.due == WP_DUE_REBUILD) &&
                              a.store.exit == WP_OK,
                          NULL, "1.9", "entry %d, k=%ld: out of memory, but no rebuild is due",
                          (int)which, k);
                e = call_entry(&a, which);
            } else {
                reached_end = true;
            }
            vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && a.store.cache &&
                          has_entry(&a, "g"),
                      NULL, "1.9", "entry %d, k=%ld: the call run again: error %d", (int)which, k,
                      (int)e);
            sapp_end(&a, &dev);
            wp_fake_cache_delete(&dev);
            wp_fake_free(&dev);
        }
        vec_check(reached_end, NULL, "1.9", "entry %d: still failing with 200 allocations",
                  (int)which);
    }
}

/* A last step that ends the app (an exit set in it): the store does not run what is due after it. */
static void exit_in_last_step(void *ctx, int64_t now)
{
    app *a = ctx;
    (void)now;
    a->store.exit = WP_RESTART;
    a->store.due = WP_DUE_REBUILD;
}

static void test_exit_in_last_step(void)
{
    wp_fake dev;
    app a;
    new_device(&dev, ":memory:");
    wp_fake_mkdir(&dev, ROOT);
    wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
    if (e != WP_ERR_OK)
        vec_die("setup");
    a.store.last_step = exit_in_last_step;
    a.store.last_step_ctx = &a;
    calls before = calls_now(&dev);
    e = wp_store_read_pass(&a.store);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_RESTART &&
                  since(&dev, &before, WP_FAKE_CALL_DELETE_CACHE) == 0 && a.store.cache != NULL,
              NULL, "1.12",
              "a pass whose last step ended the app ran what was due: error %d, exit %d", (int)e,
              (int)a.store.exit);
    sapp_close(&a);
    wp_fake_free(&dev);
}

/* 1.9: a transaction of the pass fails, the cache is remade, and memory runs out in the remake or
   after it: an error (the rebuild stays due) or done; the same call run again rebuilds. */
static void test_cache_error_then_memory(void)
{
    wp_fake dev;
    app a;
    bool reached_end = false;
    for (long k = 0; k < 400 && !reached_end; k++) {
        new_device(&dev, ":memory:");
        wp_fake_mkdir(&dev, ROOT);
        wp_err e = sapp_open(&a, &dev, 0, 0, NULL, NULL);
        if (e != WP_ERR_OK)
            vec_die("setup");
        deliver_other(&dev);
        app_set_faults(&a, 1, 1); /* the second transaction of the pass fails */
        wp_buf_fail_after(k);
        e = wp_store_folder_changed(&a.store);
        wp_buf_fail_after(-1);
        app_rearm(&a);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.9",
                  "a failed transaction and allocation %ld failing: error %d", k, (int)e);
        if (e == WP_ERR_OK && a.store.exit == WP_OK)
            reached_end = true;
        if (e == WP_ERR_NO_MEMORY)
            vec_check(a.store.cache != NULL || a.store.due == WP_DUE_REBUILD, NULL, "1.9",
                      "k=%ld: out of memory after the cache failed, and no rebuild is due", k);
        if (a.store.exit == WP_OK) {
            e = wp_store_folder_changed(&a.store);
            if (e == WP_ERR_OK && a.store.due != WP_DUE_NONE)
                e = wp_store_after_action(&a.store);
            vec_check(e == WP_ERR_OK && a.store.cache && has_entry(&a, "f") && has_entry(&a, "g"),
                      NULL, "1.9", "k=%ld: the pass run again did not read the logs: error %d", k,
                      (int)e);
        }
        sapp_close(&a);
        wp_fake_free(&dev);
    }
    vec_check(reached_end, NULL, "1.9", "still failing with 400 allocations");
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
        .start = drv_start,
        .stop = drv_stop,
        .read_pass = drv_read_pass,
        .thirty = drv_thirty,
        .fail_cache = app_fail_cache,
        .exit = app_exit,
        .mode = app_mode,
        .damaged = app_damaged,
        .transactions = drv_transactions,
        .entries = app_entries,
        .logs = app_logs,
    };
    g_dir = argc > 2 ? argv[2] : argv[1];
    scn_run(vectors, "store/", &driver, g_dir);
    vec_check(scn_ran > 0, NULL, "1.8", "no store scenario ran (%ld skipped)", scn_skipped);
    vec_check(scn_skipped == 0, NULL, "H11", "%ld store scenarios were skipped", scn_skipped);
    test_lock();
    test_first_run_calls();
    test_odd_keys();
    test_long_values();
    test_storage_fails();
    test_cache_closed_before_delete();
    test_cache_cases();
    test_last_step();
    test_rebuilding_pass_exit();
    test_attempt_steps();
    test_due();
    test_ended();
#ifdef WP_HAS_CHANGE_TOKEN
    test_token();
#endif
    test_out_of_memory();
    test_folder_key_unreadable();
    test_identity_memory();
    test_copy_host();
    test_sqlite_memory();
    test_rebuild_memory();
    test_entry_points_without_cache();
    test_exit_in_last_step();
    test_cache_error_then_memory();
    return vec_done("store");
}
