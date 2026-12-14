// covers: 1.1, 1.2, 1.7, 1.9, 1.10, 3.10
/* Checks of WO-2.12 (core/src/folderchange.h): changing the folder (3.10) on
   the C fakes of H11.  The scenarios of harness/vectors storage.tsv (area
   "folderchange/") are replayed through the model of WO-2.11 (app_model.h)
   with the change done by wp_folderchange_run, and compare what the
   reference recorded: the result (restart, cannot_use, none), the exit, and
   the files of every folder: which logs were copied, under which name, with
   which bytes, and what stays after a copy that failed.  Each scenario's
   restart is a new process on the same fakes, so the cache that was kept
   (or deleted) is the one the next start finds.  Direct checks follow:
   the host calls of each step and their order, copies in the order of the
   names (not the order of 1.7), whole logs in one append, empty logs,
   names taken in this run, same-name files that differ only in length,
   private storage that fails (SPEC 1.2), the cache after the forget
   succeeded and failed, and every allocation failing in turn.

   folderchange_test VECTOR_DIR [CACHE_DIR]
   The cache files of the scenarios go to CACHE_DIR (default: VECTOR_DIR); a restart needs a cache file, not memory. */
#include "scenario.h"

#include "app_model.h"
#include "crc32.h"
#include "folderchange.h"
#include "logname.h"
#include "sqfail.h"

#define OTHER "00000000000000bb.log"
#define EARLY "0000000000000011.log"
#define T ((int64_t)1800000000000)
#define NEW "/new"
/* rich_setup's long log: it sorts before the others, so that a copy that runs out of memory
   reading it has logs left to copy (folderchange.c stops at once). */
#define LONG_LOG "0000000000000022.log"
#define AA "00000000000000aa"

/* ---- The driver: the change of folder -------------------------------------- */

static void drv_change(void *ctx, const char *path, const char **result)
{
    app *a = ctx;
    a->store.folder_error = false; /* the next action clears it (WO-2.13) */
    int64_t now = wp_hlc_now(a->store.host.clock.now_ms(a->store.host.clock.ctx));
    wp_err e = wp_folderchange_run(&a->store, path, now);
    a->lost = a->store.faults.good == 0 && a->store.faults.failing == 0;
    app_rearm(a);
    vec_check(e == WP_ERR_OK, NULL, "3.10", "wp_folderchange_run gave error %d", (int)e);
    *result = a->store.exit == WP_RESTART ? "restart"
              : a->store.folder_error     ? "cannot_use"
                                          : "none";
}

/* ---- Helpers ------------------------------------------------------------------ */

static const char *g_dir = NULL;

static void new_device_at(wp_fake *dev, bool file)
{
    static const uint8_t id[8] = {0, 0, 0, 0, 0, 0, 0, 0xaa};
    static char path[4096];
    static int n;
    if (file && g_dir)
        snprintf(path, sizeof path, "%s/folderchange-direct-%d.sqlite", g_dir, n++);
    else
        snprintf(path, sizeof path, ":memory:");
    wp_fake_init(dev, path, 7);
    wp_fake_force(dev, id, sizeof id);
}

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

/* A device, started, with logs in the default folder (the own log, another log that sorts before
   it by name, and a third), an empty folder NEW, and the logs read. */
static void setup(wp_fake *dev, app *a, bool file)
{
    new_device_at(dev, file);
    memset(a, 0, sizeof *a);
    if (!app_start(a, dev, 0, 0))
        vec_die("start failed");
    uint8_t line[256];
    size_t n = make_line(line, sizeof line, T, "f", 1);
    wp_fake_deliver(root_of(dev), a->store.own, line, n);
    n = make_line(line, sizeof line, T + 1, "g", 2);
    wp_fake_deliver(root_of(dev), EARLY, line, n);
    n = make_line(line, sizeof line, T + 2, "h", 3);
    wp_fake_deliver(root_of(dev), OTHER, line, n);
    wp_fake_deliver(root_of(dev), "notes.txt", (const uint8_t *)"not a log\n", 10);
    app_read_pass(a);
    wp_fake_mkdir(dev, NEW);
}

static void end_setup(wp_fake *dev, app *a)
{
    app_free(a);
    wp_fake_cache_delete(dev);
    wp_fake_free(dev);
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

static unsigned long all_since(const wp_fake *dev, const calls *c)
{
    unsigned long n = 0;
    for (int i = 0; i < WP_FAKE_CALL_COUNT; i++)
        n += since(dev, c, i);
    return n;
}

/* The appends the host was asked for, in order; the nth (1-based) can be made to fail. */
typedef struct rec {
    int n;
    char folder[8][64];
    char name[8][96];
    size_t len[8];
    int fail_nth;
    bool (*real)(void *ctx, const char *folder, const char *name, const uint8_t *data, size_t len);
} rec;

static rec g_rec;

static bool rec_append(void *ctx, const char *folder, const char *name, const uint8_t *data,
                       size_t len)
{
    int i = g_rec.n++;
    if (i < 8) {
        snprintf(g_rec.folder[i], sizeof g_rec.folder[i], "%s", folder);
        snprintf(g_rec.name[i], sizeof g_rec.name[i], "%s", name);
        g_rec.len[i] = len;
    }
    if (g_rec.fail_nth == i + 1)
        return false;
    return g_rec.real(ctx, folder, name, data, len);
}

static void record_appends(app *a, int fail_nth)
{
    memset(&g_rec, 0, sizeof g_rec);
    g_rec.fail_nth = fail_nth;
    g_rec.real = a->store.host.folder.append;
    a->store.host.folder.append = rec_append;
}

static const wp_fake_file *file_in(wp_fake *dev, const char *folder, const char *name)
{
    wp_fake_folder *d = wp_fake_folder_find(dev, folder);
    wp_fake_file *f = d ? wp_fake_file_find(d, name) : NULL;
    return f && f->exists ? f : NULL;
}

static size_t count_files(wp_fake *dev, const char *folder)
{
    wp_fake_folder *d = wp_fake_folder_find(dev, folder);
    size_t n = 0;
    for (size_t i = 0; d && i < d->count; i++)
        n += d->files[i]->exists;
    return n;
}

static bool same_bytes(const wp_fake_file *x, const wp_fake_file *y)
{
    return x && y && x->len == y->len && (x->len == 0 || memcmp(x->data, y->data, x->len) == 0);
}

static bool private_is(wp_fake *dev, const char *key, const char *text)
{
    size_t len;
    const uint8_t *v = wp_fake_get(dev, key, &len);
    return v && len == strlen(text) && memcmp(v, text, len) == 0;
}

static void count_log(void *arg, const char *name, uint64_t pos, uint32_t head)
{
    (void)name;
    (void)pos;
    (void)head;
    ++*(size_t *)arg;
}

/* Logs with a position in the cache file (the cache must be a file). */
static size_t logs_in_cache(app *a)
{
    size_t n = 0;
    bool exists = false;
    uint64_t generation = 0;
    if (wp_cache_peek(a->store.host.private_storage.cache_path, &exists, &generation, count_log,
                      &n) != WP_ERR_OK)
        vec_die("cannot peek at the cache");
    return exists ? n : (size_t)-1; /* -1: no cache file */
}

static wp_err run(app *a, const char *path, int64_t now)
{
    wp_err e = wp_folderchange_run(&a->store, path, now);
    app_rearm(a);
    return e;
}

static void copy_name(char *out, size_t cap, const char *name, int64_t now, int k)
{
    snprintf(out, cap, "%.16s.from-%" PRId64 "-%d.log", name, now, k);
}

/* ---- step 1: the folder in use, a folder that cannot be used ------------------------ */

static void test_step1(void)
{
    wp_fake dev;
    app a;
    setup(&dev, &a, true);
    calls before = calls_now(&dev);
    wp_err e = run(&a, ROOT, T);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && !a.store.folder_error &&
                  all_since(&dev, &before) == 0,
              NULL, "3.10", "the folder in use: nothing may be done (error %d, %lu calls)", (int)e,
              all_since(&dev, &before));

    /* "Compared as text": another spelling of the same folder is another folder (here one that
       cannot be listed). */
    before = calls_now(&dev);
    e = run(&a, ROOT "/", T);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && a.store.folder_error &&
                  since(&dev, &before, WP_FAKE_CALL_APPEND) == 0,
              NULL, "3.10", "a path that differs as text is not the folder in use");
    a.store.folder_error = false;

    /* Not listable: a folder that does not exist, one whose calls fail. */
    static const char *const bad[] = {"/missing", NEW};
    for (int k = 0; k < 4; k++) {
        const char *path = k % 2 == 0 ? bad[0] : bad[1];
        wp_fake_folder *d = wp_fake_folder_find(&dev, NEW);
        d->available = k >= 2 ? true : k == 1 ? false : true;
        if (k == 3)
            d->read_only = true;
        before = calls_now(&dev);
        e = run(&a, path, T + 5);
        vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && a.store.folder_error, NULL, "3.10",
                  "new folder %s (case %d) cannot be used: error %d, exit %d, folder_error %d",
                  path, k, (int)e, (int)a.store.exit, (int)a.store.folder_error);
        vec_check(since(&dev, &before, WP_FAKE_CALL_APPEND) == 0 &&
                      since(&dev, &before, WP_FAKE_CALL_PUT) == 0 &&
                      private_is(&dev, WP_KEY_FOLDER, ROOT) && count_files(&dev, NEW) == 0 &&
                      logs_in_cache(&a) == 3,
                  NULL, "3.10",
                  "case %d: something was copied, stored or forgotten in a folder that cannot be "
                  "used (%zu logs in the cache)",
                  k, logs_in_cache(&a));
        a.store.folder_error = false;
        d->available = true;
        d->read_only = false;
    }
    end_setup(&dev, &a);
}

/* ---- step 2: what is copied, under which name ---------------------------------------- */

static void test_copies(void)
{
    wp_fake dev;
    app a;
    setup(&dev, &a, true);
    record_appends(&a, 0);
    calls before = calls_now(&dev);
#ifdef WP_HAS_CHANGE_TOKEN
    wp_store_token token_before = wp_store_token_now(&a.store);
#endif
    wp_err e = run(&a, NEW, T + 9);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_RESTART && !a.store.folder_error, NULL, "3.10",
              "the change: error %d, exit %d, folder_error %d", (int)e, (int)a.store.exit,
              (int)a.store.folder_error);
#ifdef WP_HAS_CHANGE_TOKEN
    /* The forget is one committed transaction on the same cache: the commits grow, the serial
       does not (WO-3.02). */
    wp_store_token token_after = wp_store_token_now(&a.store);
    vec_check(token_after.serial == token_before.serial &&
                  token_after.commits == token_before.commits + 1 &&
                  !wp_store_token_equal(token_before, token_after),
              NULL, "3.10", "the forget: token (%llu, %llu) after (%llu, %llu)",
              (unsigned long long)token_before.serial, (unsigned long long)token_before.commits,
              (unsigned long long)token_after.serial, (unsigned long long)token_after.commits);
#endif
    /* In the order of the names (strcmp), not the order of 1.7 (the own log first), and the logs
       only; every log whole in one append, then a flush. */
    vec_check(g_rec.n == 3 && strcmp(g_rec.name[0], EARLY) == 0 &&
                  strcmp(g_rec.name[1], AA ".log") == 0 && strcmp(g_rec.name[2], OTHER) == 0 &&
                  strcmp(g_rec.folder[0], NEW) == 0,
              NULL, "3.10",
              "the copies were made as %d appends (%s %s %s), expected 3 in the order of the names",
              g_rec.n, g_rec.name[0], g_rec.name[1], g_rec.name[2]);
    vec_check(since(&dev, &before, WP_FAKE_CALL_FLUSH) == 3, NULL, "3.10",
              "%lu flushes for 3 copies", since(&dev, &before, WP_FAKE_CALL_FLUSH));
    const char *names[] = {EARLY, AA ".log", OTHER};
    for (int i = 0; i < 3; i++) {
        const wp_fake_file *from = file_in(&dev, ROOT, names[i]);
        const wp_fake_file *to = file_in(&dev, NEW, names[i]);
        vec_check(same_bytes(from, to) && from && g_rec.len[i] == from->len, NULL, "3.10",
                  "%s was not copied whole under its name in one append", names[i]);
    }
    vec_check(count_files(&dev, NEW) == 3 && file_in(&dev, ROOT, "notes.txt") &&
                  count_files(&dev, ROOT) == 4,
              NULL, "3.10", "a file that is not a log was copied, or the old folder changed");
    /* Step 3: the path is stored, the positions are forgotten, the cache is kept. */
    vec_check(private_is(&dev, WP_KEY_FOLDER, NEW), NULL, "3.10", "the new folder was not stored");
    vec_check(logs_in_cache(&a) == 0, NULL, "3.10",
              "pos and head were not forgotten (%zu logs in the cache)", logs_in_cache(&a));
    vec_check(since(&dev, &before, WP_FAKE_CALL_DELETE_CACHE) == 0 && wp_fake_cache_exists(&dev),
              NULL, "3.10", "the cache was deleted although forgetting the positions worked");
    vec_check(a.store.cache != NULL, NULL, "3.10", "the cache was closed by the change of folder");
    bool empty = true;
    vec_check(wp_cache_is_empty(a.store.cache, &empty) == WP_ERR_OK && !empty, NULL, "3.10",
              "the cache, which is kept, lost its entries");
    /* Nothing after exit != OK (req 4). */
    before = calls_now(&dev);
    vec_check(run(&a, "/elsewhere", T) == WP_ERR_OK && all_since(&dev, &before) == 0, NULL, "3.10",
              "a store that restarts went on to change the folder again");
    end_setup(&dev, &a);
}

static void test_same_names(void)
{
    wp_fake dev;
    app a;
    setup(&dev, &a, true);
    const char *own = a.store.own;
    const wp_fake_file *src_own = file_in(&dev, ROOT, own);
    const wp_fake_file *src_other = file_in(&dev, ROOT, OTHER);
    const wp_fake_file *src_early = file_in(&dev, ROOT, EARLY);

    /* OTHER: equal bytes, skipped.  own: a prefix of the source (a different length): different.
       EARLY: unreadable in the new folder: counts as different. */
    wp_fake_deliver(wp_fake_folder_find(&dev, NEW), OTHER, src_other->data, src_other->len);
    wp_fake_deliver(wp_fake_folder_find(&dev, NEW), own, src_own->data, src_own->len - 1);
    wp_fake_deliver(wp_fake_folder_find(&dev, NEW), EARLY, src_early->data, src_early->len);
    wp_fake_file_at(wp_fake_folder_find(&dev, NEW), EARLY)->unreadable = true;
    /* The names the copies would take are taken: the smallest free k is used. */
    char taken0[64], taken1[64], want_own[64], want_early[64];
    int64_t now = T + 4000;
    copy_name(taken0, sizeof taken0, own, now, 0);
    copy_name(taken1, sizeof taken1, own, now, 1);
    wp_fake_deliver(wp_fake_folder_find(&dev, NEW), taken0, (const uint8_t *)"taken\n", 6);
    wp_fake_deliver(wp_fake_folder_find(&dev, NEW), taken1, (const uint8_t *)"taken\n", 6);
    copy_name(want_own, sizeof want_own, own, now, 2);
    copy_name(want_early, sizeof want_early, EARLY, now, 0);
    record_appends(&a, 0);
    wp_err e = run(&a, NEW, now);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_RESTART, NULL, "3.10", "the change: %d, exit %d",
              (int)e, (int)a.store.exit);
    vec_check(g_rec.n == 2, NULL, "3.10", "%d appends, expected 2 (the equal log is skipped)",
              g_rec.n);
    vec_check(same_bytes(file_in(&dev, NEW, want_own), src_own) && src_own->len > 0, NULL, "3.10",
              "a log of a different length was not copied as %s", want_own);
    vec_check(same_bytes(file_in(&dev, NEW, want_early), src_early), NULL, "3.10",
              "an unreadable same-name file was not counted as different (%s)", want_early);
    vec_check(file_in(&dev, NEW, own) && file_in(&dev, NEW, own)->len == src_own->len - 1, NULL,
              "3.10", "the file that was there was changed");
    vec_check(file_in(&dev, NEW, taken0)->len == 6 && file_in(&dev, NEW, taken1)->len == 6, NULL,
              "3.10", "a taken .from- name was overwritten");
    end_setup(&dev, &a);

    /* Same length, different bytes: different (memcmp only after the lengths). */
    setup(&dev, &a, true);
    own = a.store.own;
    src_own = file_in(&dev, ROOT, own);
    uint8_t *flipped = malloc(src_own->len);
    memcpy(flipped, src_own->data, src_own->len);
    flipped[src_own->len - 2] ^= 1;
    wp_fake_deliver(wp_fake_folder_find(&dev, NEW), own, flipped, src_own->len);
    free(flipped);
    record_appends(&a, 0);
    now = T + 8;
    e = run(&a, NEW, now);
    copy_name(want_own, sizeof want_own, own, now, 0);
    vec_check(e == WP_ERR_OK && file_in(&dev, NEW, want_own) &&
                  same_bytes(file_in(&dev, NEW, want_own), file_in(&dev, ROOT, own)),
              NULL, "3.10",
              "a same-name file of the same length with other bytes was taken as equal");
    end_setup(&dev, &a);

    /* Two logs whose copies would both be <first 16>.from-<now>-0.log: the names copied in this run
       are in the listing, so the second gets k = 1. */
    setup(&dev, &a, true);
    own = a.store.own;
    const char *conflict = AA ".sync-conflict-1.log";
    wp_fake_deliver(root_of(&dev), conflict, (const uint8_t *)"conflict\n", 9);
    wp_fake_deliver(wp_fake_folder_find(&dev, NEW), own, (const uint8_t *)"x\n", 2);
    wp_fake_deliver(wp_fake_folder_find(&dev, NEW), conflict, (const uint8_t *)"y\n", 2);
    now = T + 99;
    e = run(&a, NEW, now);
    char c0[64], c1[64];
    copy_name(c0, sizeof c0, own, now, 0);
    copy_name(c1, sizeof c1, own, now, 1);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_RESTART && file_in(&dev, NEW, c0) &&
                  file_in(&dev, NEW, c1),
              NULL, "3.10", "two copies of one install did not get .from-%" PRId64 "-0 and -1",
              now);
    vec_check(same_bytes(file_in(&dev, NEW, c0), file_in(&dev, ROOT, own)) &&
                  same_bytes(file_in(&dev, NEW, c1), file_in(&dev, ROOT, conflict)),
              NULL, "3.10",
              "the copies under .from- names have the wrong bytes (two logs, one name)");
    end_setup(&dev, &a);

    /* An empty log is copied: the file is created empty. */
    new_device_at(&dev, true);
    memset(&a, 0, sizeof a);
    app_start(&a, &dev, 0, 0);
    wp_fake_mkdir(&dev, NEW);
    vec_check(file_in(&dev, ROOT, a.store.own) && file_in(&dev, ROOT, a.store.own)->len == 0, NULL,
              "1.8", "setup: the own log is not empty");
    e = run(&a, NEW, T);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_RESTART && file_in(&dev, NEW, a.store.own) &&
                  file_in(&dev, NEW, a.store.own)->len == 0,
              NULL, "3.10", "an empty log was not carried over");
    end_setup(&dev, &a);

    /* An empty log whose name F already has with other bytes: copied under its .from- name, as an
       empty file (3.10 step 2: every log is copied, also an empty one). */
    new_device_at(&dev, true);
    memset(&a, 0, sizeof a);
    app_start(&a, &dev, 0, 0);
    wp_fake_mkdir(&dev, NEW);
    wp_fake_deliver(wp_fake_folder_find(&dev, NEW), a.store.own, (const uint8_t *)"x\n", 2);
    {
        char e0[64];
        copy_name(e0, sizeof e0, a.store.own, T, 0);
        e = run(&a, NEW, T);
        vec_check(e == WP_ERR_OK && a.store.exit == WP_RESTART && file_in(&dev, NEW, e0) &&
                      file_in(&dev, NEW, e0)->len == 0,
                  NULL, "3.10", "an empty log under a .from- name was not carried over");
        vec_check(file_in(&dev, NEW, a.store.own) && file_in(&dev, NEW, a.store.own)->len == 2,
                  NULL, "3.10", "the same-name file of F was changed");
    }
    end_setup(&dev, &a);
}

/* ---- a source that cannot be read ---------------------------------------------------------- */

static void test_source_problems(void)
{
    wp_fake dev;
    app a;

    /* A log that cannot be read to its end is left out and nothing of it is written. */
    for (int k = 0; k < 2; k++) {
        setup(&dev, &a, true);
        wp_fake_file *f = wp_fake_file_at(root_of(&dev), OTHER);
        if (k == 0)
            f->unreadable = true;
        else {
            f->has_unreadable_from = true;
            f->unreadable_from = 5; /* the first bytes can be read, not the end */
        }
        record_appends(&a, 0);
        wp_err e = run(&a, NEW, T);
        vec_check(e == WP_ERR_OK && a.store.exit == WP_RESTART && !a.store.folder_error, NULL,
                  "3.10", "an unreadable source log (case %d): error %d, exit %d", k, (int)e,
                  (int)a.store.exit);
        vec_check(g_rec.n == 2 && !wp_fake_file_find(wp_fake_folder_find(&dev, NEW), OTHER) &&
                      count_files(&dev, NEW) == 2,
                  NULL, "3.10", "case %d: the unreadable log was written (%d appends, %zu files)",
                  k, g_rec.n, count_files(&dev, NEW));
        vec_check(private_is(&dev, WP_KEY_FOLDER, NEW), NULL, "3.10",
                  "case %d: the folder was not changed after a log was left out", k);
        end_setup(&dev, &a);
    }

    /* The current folder cannot be listed: nothing is copied; the folder is changed all the same. */
    setup(&dev, &a, true);
    root_of(&dev)->available = false;
    record_appends(&a, 0);
    wp_err e = run(&a, NEW, T);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_RESTART && !a.store.folder_error &&
                  g_rec.n == 0 && count_files(&dev, NEW) == 0 &&
                  private_is(&dev, WP_KEY_FOLDER, NEW),
              NULL, "3.10", "the source cannot be listed: %d appends, exit %d", g_rec.n,
              (int)a.store.exit);
    end_setup(&dev, &a);

    /* Allowed in "Folder unavailable" mode. */
    setup(&dev, &a, true);
    a.store.unavailable = true;
    e = run(&a, NEW, T);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_RESTART && count_files(&dev, NEW) == 3, NULL,
              "3.10", "a change of folder in the mode did not work (exit %d)", (int)a.store.exit);
    end_setup(&dev, &a);
}

/* ---- a copy that fails, storing the path that fails (SPEC 1.2) ----------------------------------- */

static void test_failures(void)
{
    wp_fake dev;
    app a;
    size_t logs;

    /* The second copy fails: the first stays; the old folder stays in use. */
    setup(&dev, &a, true);
    logs = logs_in_cache(&a);
    record_appends(&a, 2);
    wp_err e = run(&a, NEW, T);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && a.store.folder_error, NULL, "3.10",
              "a failing copy: error %d, exit %d, folder_error %d", (int)e, (int)a.store.exit,
              (int)a.store.folder_error);
    vec_check(g_rec.n == 2 && file_in(&dev, NEW, EARLY) && count_files(&dev, NEW) == 1 &&
                  same_bytes(file_in(&dev, NEW, EARLY), file_in(&dev, ROOT, EARLY)),
              NULL, "3.10",
              "what was written before the failing copy was not left there (%d appends)", g_rec.n);
    vec_check(private_is(&dev, WP_KEY_FOLDER, ROOT) && logs_in_cache(&a) == logs &&
                  strcmp(app_folder(&a), ROOT) == 0,
              NULL, "3.10", "a failed copy changed the folder in use or forgot positions");
    end_setup(&dev, &a);

    /* A short write leaves an incomplete copy there; a failing flush leaves the whole copy. */
    for (int k = 0; k < 2; k++) {
        setup(&dev, &a, true);
        wp_fake_folder *d = wp_fake_folder_find(&dev, NEW);
        if (k == 0) {
            d->has_tear_append = true;
            d->tear_append = 5;
        } else
            d->fail_flush = 1;
        e = run(&a, NEW, T);
        const wp_fake_file *copy = file_in(&dev, NEW, EARLY);
        vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && a.store.folder_error, NULL, "3.10",
                  "case %d: error %d, exit %d, folder_error %d", k, (int)e, (int)a.store.exit,
                  (int)a.store.folder_error);
        vec_check(copy && copy->len == (k == 0 ? 5u : file_in(&dev, ROOT, EARLY)->len) &&
                      count_files(&dev, NEW) == 1,
                  NULL, "3.10", "case %d: the incomplete copy is not left, or more was written", k);
        vec_check(private_is(&dev, WP_KEY_FOLDER, ROOT), NULL, "3.10",
                  "case %d: the folder was changed after a failed copy", k);
        end_setup(&dev, &a);
    }

    /* Storing the path fails (SPEC 1.2: "Cannot use this folder"): the copies stay, no restart. */
    setup(&dev, &a, true);
    logs = logs_in_cache(&a);
    dev.fail_put = 1;
    e = run(&a, NEW, T);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_OK && a.store.folder_error, NULL, "1.2",
              "storing the folder path failed: error %d, exit %d, folder_error %d", (int)e,
              (int)a.store.exit, (int)a.store.folder_error);
    vec_check(count_files(&dev, NEW) == 3 && private_is(&dev, WP_KEY_FOLDER, ROOT) &&
                  logs_in_cache(&a) == logs && a.store.cache != NULL,
              NULL, "1.2",
              "after a failed put the copies stay, the positions too, nothing is forgotten");
    end_setup(&dev, &a);

    /* Forgetting fails and the host cannot delete the cache either (1.9): the app ends with
       "Cannot open local data", it does not restart. */
    setup(&dev, &a, true);
    app_set_faults(&a, 0, 1);
    dev.fail_delete_cache = true;
#ifdef WP_HAS_CHANGE_TOKEN
    uint64_t serial = a.store.cache_serial;
#endif
    e = run(&a, NEW, T);
#ifdef WP_HAS_CHANGE_TOKEN
    vec_check(a.store.cache_serial > serial && wp_store_token_now(&a.store).commits == 0, NULL,
              "3.10", "the cache was closed but cache_serial is %llu (was %llu)",
              (unsigned long long)a.store.cache_serial, (unsigned long long)serial);
#endif
    vec_check(e == WP_ERR_OK && a.store.exit == WP_EXIT_NO_LOCAL_DATA, NULL, "1.9",
              "forgetting and delete_cache failed: error %d, exit %d (want %d)", (int)e,
              (int)a.store.exit, (int)WP_EXIT_NO_LOCAL_DATA);
    a.store.cache = NULL; /* closed by the core */
    dev.fail_delete_cache = false;
    end_setup(&dev, &a);

    /* Forgetting the positions fails: the cache is closed and deleted, the app restarts all the same. */
    setup(&dev, &a, true);
    app_set_faults(&a, 0, 1);
    calls before = calls_now(&dev);
#ifdef WP_HAS_CHANGE_TOKEN
    serial = a.store.cache_serial;
#endif
    e = run(&a, NEW, T);
#ifdef WP_HAS_CHANGE_TOKEN
    vec_check(a.store.cache_serial > serial &&
                  !wp_store_token_equal(wp_store_token_now(&a.store), (wp_store_token){serial, 0}),
              NULL, "3.10", "the cache was closed but cache_serial is %llu (was %llu)",
              (unsigned long long)a.store.cache_serial, (unsigned long long)serial);
#endif
    vec_check(e == WP_ERR_OK && a.store.exit == WP_RESTART && !a.store.folder_error, NULL, "3.10",
              "forgetting failed: error %d, exit %d, folder_error %d", (int)e, (int)a.store.exit,
              (int)a.store.folder_error);
    vec_check(
        since(&dev, &before, WP_FAKE_CALL_DELETE_CACHE) == 1 && !wp_fake_cache_exists(&dev) &&
            private_is(&dev, WP_KEY_FOLDER, NEW) && count_files(&dev, NEW) == 3,
        NULL, "3.10",
        "forgetting failed: the cache must be deleted once, the folder stored, the logs copied");
    vec_check(a.store.cache == NULL, NULL, "3.10",
              "the cache was closed and deleted but store->cache still points at it");
    a.store.cache = NULL; /* so that the model's free does not close it again */
    /* The restart: a new process finds no cache and rebuilds from the logs of the new folder. */
    app_free(&a);
    dev.locked = false;
    memset(&a, 0, sizeof a);
    app_start(&a, &dev, 0, 0);
    vec_check(a.store.exit == WP_OK && !a.store.unavailable && strcmp(app_folder(&a), NEW) == 0,
              NULL, "3.10", "the start after the change: exit %d, folder %s", (int)a.store.exit,
              app_folder(&a));
    end_setup(&dev, &a);

    /* After a successful change, the restart reads the logs of the new folder from 0. */
    setup(&dev, &a, true);
    e = run(&a, NEW, T);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_RESTART, NULL, "3.10", "setup");
    app_free(&a);
    dev.locked = false;
    memset(&a, 0, sizeof a);
    app_start(&a, &dev, 0, 0);
    vec_check(a.store.exit == WP_OK && logs_in_cache(&a) == 3, NULL, "3.10",
              "the restart did not read the three logs of the new folder (%zu in the cache)",
              logs_in_cache(&a));
    end_setup(&dev, &a);
}

/* ---- every allocation failing in turn ------------------------------------------------------------ */

static void test_out_of_memory(void)
{
    wp_fake dev;
    app a;
    bool reached_end = false;
    for (long k = 0; k < 300 && !reached_end; k++) {
        setup(&dev, &a, true);
        const char *names[] = {EARLY, AA ".log", OTHER};
        wp_buf_fail_after(k);
        wp_err e = run(&a, NEW, T + 3);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "3.10",
                  "a change with allocation %ld failing gave error %d", k, (int)e);
        if (e == WP_ERR_OK)
            reached_end = true;
        else
            vec_check(a.store.exit == WP_OK && private_is(&dev, WP_KEY_FOLDER, ROOT) &&
                          !a.store.folder_error,
                      NULL, "3.10",
                      "k=%ld: out of memory, but the folder in use changed (exit %d) or the error "
                      "of 3.10 is shown",
                      k, (int)a.store.exit);
        /* Whatever happened, a change that is run again (the user taps again) carries every log over. */
        if (a.store.exit == WP_OK) {
            e = run(&a, NEW, T + 4);
            vec_check(e == WP_ERR_OK && a.store.exit == WP_RESTART && !a.store.folder_error, NULL,
                      "3.10", "k=%ld: the change run again: error %d, exit %d", k, (int)e,
                      (int)a.store.exit);
        }
        for (int i = 0; i < 3; i++) {
            const wp_fake_file *from = file_in(&dev, ROOT, names[i]);
            bool found = false;
            wp_fake_folder *d = wp_fake_folder_find(&dev, NEW);
            for (size_t j = 0; d && j < d->count && from; j++)
                found = found || (d->files[j]->exists && same_bytes(d->files[j], from));
            vec_check(found, NULL, "3.10", "k=%ld: the bytes of %s are not in the new folder", k,
                      names[i]);
        }
        end_setup(&dev, &a);
    }
    vec_check(reached_end, NULL, "3.10", "the change still failed with 300 allocations allowed");
}

/* ---- names of different lengths, and what fails with more in the folders ---------------------------- */

/* The copy of the first log (EARLY) takes k = 10 (its names for k = 0 to 9 are taken), the copy of the
   second (the own log) takes k = 0: a name copied in this run is in the listing of the names taken, and
   a shorter name is not it. */
static void test_names_of_other_lengths(void)
{
    wp_fake dev;
    app a;
    setup(&dev, &a, true);
    const char *own = a.store.own;
    const wp_fake_file *src_own = file_in(&dev, ROOT, own);
    const wp_fake_file *src_early = file_in(&dev, ROOT, EARLY);
    const int64_t now = T + 5000;
    wp_fake_folder *nf = wp_fake_folder_find(&dev, NEW);
    wp_fake_deliver(nf, EARLY, (const uint8_t *)"x\n", 2);
    wp_fake_deliver(nf, own, (const uint8_t *)"y\n", 2);
    for (int k = 0; k < 10; k++) {
        char taken[64];
        copy_name(taken, sizeof taken, EARLY, now, k);
        wp_fake_deliver(nf, taken, (const uint8_t *)"taken\n", 6);
    }
    wp_err e = run(&a, NEW, now);
    char want_early[64], want_own[64];
    copy_name(want_early, sizeof want_early, EARLY, now, 10);
    copy_name(want_own, sizeof want_own, own, now, 0);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_RESTART, NULL, "3.10", "the change: %d, exit %d",
              (int)e, (int)a.store.exit);
    vec_check(same_bytes(file_in(&dev, NEW, want_early), src_early) &&
                  same_bytes(file_in(&dev, NEW, want_own), src_own),
              NULL, "3.10", "copies under %s and %s are missing or wrong", want_early, want_own);
    end_setup(&dev, &a);
}

/* A folder with logs that differ from the same names in the new folder, and a log longer than any the
   read pass met: a copy that needs every kind of memory. */
static void rich_setup(wp_fake *dev, app *a)
{
    setup(dev, a, true);
    wp_fake_folder *nf = wp_fake_folder_find(dev, NEW);
    const wp_fake_file *src_early = file_in(dev, ROOT, EARLY);
    const wp_fake_file *src_other = file_in(dev, ROOT, OTHER);
    wp_fake_deliver(nf, OTHER, src_other->data, src_other->len); /* equal: not copied */
    wp_fake_deliver(nf, EARLY, (const uint8_t *)"not the same, and longer than a copy name\n", 42);
    wp_fake_deliver(nf, a->store.own, src_early->data, src_early->len);
    uint8_t big[3000];
    for (size_t i = 0; i < sizeof big; i++)
        big[i] = (uint8_t)(i % 26 == 25 ? '\n' : 'a' + i % 26);
    wp_fake_deliver(root_of(dev), LONG_LOG, big, sizeof big);
    wp_fake_deliver(nf, LONG_LOG, big, sizeof big - 1);
}

typedef enum { FAIL_BUF, FAIL_SQLITE } fail_what;

/* Run the change with the k-th allocation failing, then again: what ran out of memory changed nothing
   that matters, and the second run does the change. */
static void sweep_change(const char *label, void (*make)(wp_fake *, app *), fail_what what)
{
    bool reached_end = false;
    for (long k = 0; k < 600 && !reached_end; k++) {
        wp_fake dev;
        app a;
        make(&dev, &a);
        if (what == FAIL_BUF)
            wp_buf_fail_after(k);
        else
            sq_fail_after(k);
        wp_err e = run(&a, NEW, T + 3);
        wp_buf_fail_after(-1);
        sq_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "3.10",
                  "%s: a change with allocation %ld failing gave error %d", label, k, (int)e);
        if (e == WP_ERR_OK && a.store.exit == WP_RESTART)
            reached_end = true;
        else if (e == WP_ERR_NO_MEMORY) {
            vec_check(a.store.exit == WP_OK && !a.store.folder_error, NULL, "3.10",
                      "%s: k=%ld: out of memory, but exit is %d or the error of 3.10 is shown",
                      label, k, (int)a.store.exit);
            a.store.folder_error = false;
            e = run(&a, NEW, T + 4);
            vec_check(e == WP_ERR_OK && a.store.exit == WP_RESTART && !a.store.folder_error, NULL,
                      "3.10", "%s: k=%ld: the change run again: error %d, exit %d", label, k,
                      (int)e, (int)a.store.exit);
        }
        if (a.store.exit == WP_RESTART) {
            static const char *const names[] = {EARLY, AA ".log", OTHER, LONG_LOG};
            for (int i = 0; i < 4; i++) {
                const wp_fake_file *from = file_in(&dev, ROOT, names[i]);
                bool found = false;
                wp_fake_folder *d = wp_fake_folder_find(&dev, NEW);
                for (size_t j = 0; d && j < d->count && from; j++)
                    found = found || (d->files[j]->exists && same_bytes(d->files[j], from));
                vec_check(found || !from, NULL, "3.10",
                          "%s: k=%ld: the bytes of %s are not in the new folder", label, k,
                          names[i]);
            }
        }
        end_setup(&dev, &a);
    }
    vec_check(reached_end, NULL, "3.10", "%s: the change still failed with 600 allocations allowed",
              label);
}

static void plain_setup(wp_fake *dev, app *a)
{
    setup(dev, a, true);
}

static void test_out_of_memory_more(void)
{
    sweep_change("rich, core memory", rich_setup, FAIL_BUF);
    sweep_change("rich, SQLite memory", rich_setup, FAIL_SQLITE);
    sweep_change("plain, SQLite memory", plain_setup, FAIL_SQLITE);
}

/* The listings fill the arena up to its last block: the array of the logs is the allocation that
   needs a new block, and it can fail. */
static void test_out_of_memory_arena_edge(void)
{
    for (int n = 293; n <= 303; n++) {
        bool reached_end = false;
        for (long k = 0; k < 80 && !reached_end; k++) {
            wp_fake dev;
            app a;
            setup(&dev, &a, true);
            wp_fake_folder *root = root_of(&dev);
            char name[256];
            for (int i = 0; i < n - 4; i++) { /* the folder holds 4 files already */
                memset(name, 'x', 199);
                snprintf(name + 199 - 6, sizeof name - 193, "%06d", i);
                name[199] = '\0';
                wp_fake_deliver(root, name, (const uint8_t *)"z", 1);
            }
            wp_arena_reset(a.store.arena);
            wp_buf_fail_after(k);
            wp_err e = run(&a, NEW, T + 3);
            wp_buf_fail_after(-1);
            vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "3.10",
                      "n=%d k=%ld: a change with allocation failing gave error %d", n, k, (int)e);
            if (e == WP_ERR_OK)
                reached_end = true;
            else
                vec_check(a.store.exit == WP_OK && private_is(&dev, WP_KEY_FOLDER, ROOT), NULL,
                          "3.10", "n=%d k=%ld: out of memory, but the folder in use changed", n, k);
            end_setup(&dev, &a);
        }
        vec_check(reached_end, NULL, "3.10", "n=%d: the change still failed with 80 allocations",
                  n);
    }
}

/* 1.9, 3.10 step 3 needs the cache: a core without one makes it first. */
static void test_without_cache(void)
{
    wp_fake dev;
    app a;
    /* the host cannot delete the old cache file: the app ends, nothing is copied or stored */
    setup(&dev, &a, true);
    wp_cache_close(a.store.cache);
    a.store.cache = NULL;
    dev.fail_delete_cache = true;
    wp_err e = run(&a, NEW, T);
    vec_check(e == WP_ERR_OK && a.store.exit == WP_EXIT_NO_LOCAL_DATA &&
                  count_files(&dev, NEW) == 0 && private_is(&dev, WP_KEY_FOLDER, ROOT),
              NULL, "1.9", "no cache and no delete: error %d, exit %d, %zu files in the new folder",
              (int)e, (int)a.store.exit, count_files(&dev, NEW));
    dev.fail_delete_cache = false;
    end_setup(&dev, &a);

    /* out of memory when the cache is made again: the change is not made, the next one is */
    bool reached_end = false;
    for (long k = 0; k < 200 && !reached_end; k++) {
        setup(&dev, &a, true);
        wp_cache_close(a.store.cache);
        a.store.cache = NULL;
        wp_buf_fail_after(k);
        e = run(&a, NEW, T);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.9",
                  "no cache, allocation %ld failing: error %d", k, (int)e);
        if (e == WP_ERR_NO_MEMORY) {
            vec_check(a.store.exit == WP_OK && count_files(&dev, NEW) == 0 &&
                          private_is(&dev, WP_KEY_FOLDER, ROOT),
                      NULL, "1.9", "k=%ld: out of memory, but the change went on", k);
            e = run(&a, NEW, T);
            vec_check(e == WP_ERR_OK && a.store.exit == WP_RESTART, NULL, "1.9",
                      "k=%ld: the change after the cache could be made: error %d, exit %d", k,
                      (int)e, (int)a.store.exit);
        } else {
            reached_end = true;
            vec_check(a.store.exit == WP_RESTART, NULL, "1.9", "k=%ld: no restart", k);
        }
        end_setup(&dev, &a);
    }
    vec_check(reached_end, NULL, "1.9", "the change without a cache still failed for 200");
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
        .change_folder = drv_change,
        .fail_cache = app_fail_cache,
        .exit = app_exit,
        .mode = app_mode,
        .damaged = app_damaged,
        .transactions = app_transactions,
        .entries = app_entries,
        .logs = app_logs,
    };
    g_dir = argc > 2 ? argv[2] : argv[1];
    scn_run(vectors, "folderchange/", &driver, g_dir);
    vec_check(scn_ran > 0, NULL, "3.10", "no folderchange scenario ran (%ld skipped)", scn_skipped);
    vec_check(scn_skipped == 0, NULL, "H11", "%ld folderchange scenarios were skipped",
              scn_skipped);
    test_step1();
    test_copies();
    test_same_names();
    test_source_problems();
    test_failures();
    test_out_of_memory();
    test_names_of_other_lengths();
    test_out_of_memory_more();
    test_out_of_memory_arena_edge();
    test_without_cache();
    return vec_done("folderchange");
}
