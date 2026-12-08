/* Self-test of the C fakes (H11): they behave as harness/fakes/interfaces.py
 * does (harness/tests/test_fakes.py, the same cases), the death of the app
 * keeps the cache as it was, and storage.tsv holds only rows the runner
 * of harness/ctests/scenario.h knows.
 *
 *   fakes_test VECTOR_DIR
 */
#include "scenario.h"

#include <sqlite3.h>

#define CHECK(ok, ...) vec_check((ok), NULL, "H11", __VA_ARGS__)

static const char *const P = "/f";

static bool bytes_are(const wp_fake *f, const char *name, const char *want)
{
    wp_fake_folder *d = wp_fake_folder_find(f, P);
    wp_fake_file *file = d ? wp_fake_file_find(d, name) : NULL;
    size_t n = strlen(want);
    return file && file->exists && file->len == n && (n == 0 || memcmp(file->data, want, n) == 0);
}

static bool append(wp_fake *f, const char *name, const char *data)
{
    const wp_folder *h = &wp_fake_host(f)->folder;
    return h->append(h->ctx, P, name, (const uint8_t *)data, strlen(data));
}

static bool flush(wp_fake *f, const char *name)
{
    const wp_folder *h = &wp_fake_host(f)->folder;
    return h->flush(h->ctx, P, name);
}

static bool read_ok(wp_fake *f, const char *name, uint64_t offset, size_t len, const char *want)
{
    const wp_folder *h = &wp_fake_host(f)->folder;
    uint8_t buf[64];
    size_t got = 99;
    if (!h->read(h->ctx, P, name, offset, buf, len, &got))
        return false;
    return got == strlen(want) && (got == 0 || memcmp(buf, want, got) == 0);
}

static bool read_fails(wp_fake *f, const char *name, uint64_t offset, size_t len)
{
    const wp_folder *h = &wp_fake_host(f)->folder;
    uint8_t buf[64];
    size_t got;
    return !h->read(h->ctx, P, name, offset, buf, len, &got);
}

static void each_name(void *arg, const char *name)
{
    char *out = arg;
    strcat(out, name);
    strcat(out, ";");
}

static void test_clock(void)
{
    wp_fake f;
    wp_fake_init(&f, ":memory:", 1);
    const wp_clock *c = &wp_fake_host(&f)->clock;
    int y, m, d;
    CHECK(c->now_ms(c->ctx) == INT64_C(1800000000000), "the clock starts at 1.8e12");
    f.now_ms = 86400000 - 60000;
    c->local_date(c->ctx, &y, &m, &d);
    CHECK(y == 1970 && m == 1 && d == 1, "1970-01-01 23:59");
    f.now_ms += 60000;
    c->local_date(c->ctx, &y, &m, &d);
    CHECK(y == 1970 && m == 1 && d == 2, "1970-01-02 00:00");
    f.now_ms = 0;
    f.utc_offset_min = -1;
    c->local_date(c->ctx, &y, &m, &d);
    CHECK(y == 1969 && m == 12 && d == 31, "one minute west of UTC at 0 is 1969-12-31");
    f.now_ms = INT64_C(1765065600000); /* 2025-12-07 00:00 UTC */
    f.utc_offset_min = 60;
    c->local_date(c->ctx, &y, &m, &d);
    CHECK(y == 2025 && m == 12 && d == 7, "2025-12-07, got %d-%d-%d", y, m, d);
    f.now_ms = INT64_C(253402300799999); /* 9999-12-31 23:59:59.999 */
    f.utc_offset_min = 0;
    c->local_date(c->ctx, &y, &m, &d);
    CHECK(y == 9999 && m == 12 && d == 31, "9999-12-31");
    f.now_ms = INT64_MAX;
    f.utc_offset_min = 1440;
    c->local_date(c->ctx, &y, &m, &d); /* no overflow (UBSan) */
    CHECK(y > 9999, "far future");
    wp_fake_free(&f);
}

static void test_random(void)
{
    wp_fake a, b, c;
    wp_fake_init(&a, ":memory:", 7);
    wp_fake_init(&b, ":memory:", 7);
    wp_fake_init(&c, ":memory:", 8);
    uint8_t x[8], y[8], z[8], forced[8];
    const wp_random *ra = &wp_fake_host(&a)->random;
    const wp_random *rb = &wp_fake_host(&b)->random;
    const wp_random *rc = &wp_fake_host(&c)->random;
    ra->bytes(ra->ctx, x, 8);
    rb->bytes(rb->ctx, y, 8);
    rc->bytes(rc->ctx, z, 8);
    CHECK(memcmp(x, y, 8) == 0, "the same seed gives the same bytes");
    CHECK(memcmp(x, z, 8) != 0, "another seed gives other bytes");
    memset(forced, 1, 8);
    wp_fake_force(&a, forced, 8);
    ra->bytes(ra->ctx, x, 8);
    CHECK(memcmp(x, forced, 8) == 0, "forced bytes come first");
    rb->bytes(rb->ctx, y, 8);
    ra->bytes(ra->ctx, x, 8);
    CHECK(memcmp(x, y, 8) == 0, "then the generator goes on");
    CHECK(a.calls[WP_FAKE_CALL_BYTES] == 3, "calls are counted");
    wp_fake_free(&a);
    wp_fake_free(&b);
    wp_fake_free(&c);
}

static void test_private(void)
{
    wp_fake f;
    wp_fake_init(&f, ":memory:", 1);
    const wp_private *p = &wp_fake_host(&f)->private_storage;
    uint8_t buf[8];
    size_t len = 99;
    CHECK(p->get(p->ctx, "id", buf, sizeof buf, &len) && len == 0, "a key never put is empty");
    CHECK(p->put(p->ctx, "id", (const uint8_t *)"abcdefghij", 10), "put");
    CHECK(!p->get(p->ctx, "id", buf, sizeof buf, &len) && len == 10,
          "a value that does not fit: false, and the length it needs");
    uint8_t big[16];
    CHECK(p->get(p->ctx, "id", big, sizeof big, &len) && len == 10 &&
              memcmp(big, "abcdefghij", 10) == 0,
          "get");
    f.fail_get = 1;
    CHECK(!p->get(p->ctx, "id", big, sizeof big, &len), "fail_get");
    CHECK(p->get(p->ctx, "id", big, sizeof big, &len), "fail_get is used up");
    f.fail_put = 1;
    CHECK(!p->put(p->ctx, "id", (const uint8_t *)"x", 1), "fail_put");
    CHECK(p->take_lock(p->ctx) && !p->take_lock(p->ctx), "the lock");
    f.locked = false;
    CHECK(p->take_lock(p->ctx), "released");
    CHECK(strcmp(p->default_folder, "/private/logs") == 0, "the default folder");
    CHECK(p->delete_cache(p->ctx), "delete_cache of :memory:");
    wp_fake_free(&f);
}

static void test_folder(void)
{
    wp_fake f;
    wp_fake_init(&f, ":memory:", 1);
    const wp_folder *h = &wp_fake_host(&f)->folder;
    char names[256] = "";
    CHECK(!h->list(h->ctx, P, each_name, names), "no such folder");
    CHECK(h->create(h->ctx, P), "create the folder");
    CHECK(h->append(h->ctx, P, "b.log", NULL, 0) && bytes_are(&f, "b.log", ""),
          "append of 0 bytes creates");
    CHECK(append(&f, "a.log", "hello\n") && flush(&f, "a.log"), "append and flush");
    CHECK(h->list(h->ctx, P, each_name, names) && strcmp(names, "a.log;b.log;") == 0,
          "list in byte order: %s", names);
    uint64_t size = 0;
    CHECK(h->size(h->ctx, P, "a.log", &size) && size == 6, "size");
    CHECK(read_ok(&f, "a.log", 2, 3, "llo") && read_ok(&f, "a.log", 6, 10, "") &&
              read_ok(&f, "a.log", 4, 10, "o\n"),
          "read, also past the end");
    CHECK(h->can_write(h->ctx, P), "can_write");
    f.fail_create = true;
    CHECK(h->create(h->ctx, P), "create of a folder that exists succeeds");
    CHECK(!h->create(h->ctx, "/g"), "fail_create");
    wp_fake_free(&f);
}

static void test_folder_faults(void)
{
    wp_fake f;
    wp_fake_init(&f, ":memory:", 1);
    wp_fake_folder *d = wp_fake_mkdir(&f, P);
    const wp_folder *h = &wp_fake_host(&f)->folder;
    append(&f, "a.log", "");
    d->fail_append = 1;
    CHECK(!append(&f, "a.log", "x\n") && bytes_are(&f, "a.log", ""), "fail_append");
    d->has_tear_append = true;
    d->tear_append = 1;
    CHECK(!append(&f, "a.log", "xy\n") && bytes_are(&f, "a.log", "x"), "tear_append");
    d->fail_flush = 1;
    CHECK(!flush(&f, "a.log") && flush(&f, "a.log"), "fail_flush once");
    wp_fake_file_at(d, "a.log")->unreadable = true;
    CHECK(read_fails(&f, "a.log", 0, 1), "unreadable");
    wp_fake_file_at(d, "a.log")->unreadable = false;
    d->read_only = true;
    CHECK(!h->can_write(h->ctx, P) && !append(&f, "a.log", "z"), "read_only");
    CHECK(!h->append(h->ctx, P, "a.log", NULL, 0), "read_only: create fails too");
    d->read_only = false;
    d->available = false;
    char names[64] = "";
    uint64_t size;
    CHECK(!h->list(h->ctx, P, each_name, names) && !h->size(h->ctx, P, "a.log", &size) &&
              !h->can_write(h->ctx, P),
          "unavailable");
    wp_fake_free(&f);
}

static void test_sync_side(void)
{
    wp_fake f;
    wp_fake_init(&f, ":memory:", 1);
    wp_fake_folder *d = wp_fake_mkdir(&f, P);
    wp_fake_deliver(d, "a.log", (const uint8_t *)"one\ntwo\n", 8);
    wp_fake_file_at(d, "a.log")->has_unreadable_from = true;
    wp_fake_file_at(d, "a.log")->unreadable_from = 4;
    CHECK(read_ok(&f, "a.log", 0, 4, "one\n"), "the first line can be read");
    CHECK(read_fails(&f, "a.log", 0, 5) && read_fails(&f, "a.log", 4, 1) &&
              read_fails(&f, "a.log", 7, 1),
          "unreadable_from");
    CHECK(read_ok(&f, "a.log", 8, 10, ""), "nothing at the end is no byte after it");
    wp_fake_file_at(d, "a.log")->has_unreadable_from = false;
    wp_fake_damage(d, "a.log", 0, 'X');
    CHECK(read_ok(&f, "a.log", 0, 3, "Xne"), "damage");
    wp_fake_remove(d, "a.log");
    char names[64] = "";
    const wp_folder *h = &wp_fake_host(&f)->folder;
    CHECK(h->list(h->ctx, P, each_name, names) && names[0] == '\0', "remove");
    wp_fake_free(&f);
}

static void test_unopenable(void)
{
    wp_fake f;
    wp_fake_init(&f, ":memory:", 1);
    wp_fake_folder *d = wp_fake_mkdir(&f, P);
    const wp_folder *h = &wp_fake_host(&f)->folder;
    append(&f, "a.log", "x\n");
    append(&f, "b.log", "");
    wp_fake_file_at(d, "a.log")->unopenable = true;
    char names[64] = "";
    uint64_t size;
    CHECK(h->list(h->ctx, P, each_name, names) && strcmp(names, "a.log;b.log;") == 0,
          "list still names it");
    CHECK(!h->append(h->ctx, P, "a.log", NULL, 0) && !h->size(h->ctx, P, "a.log", &size) &&
              read_fails(&f, "a.log", 0, 1) && !append(&f, "a.log", "y") && !flush(&f, "a.log"),
          "every call on it fails");
    CHECK(append(&f, "b.log", "y\n"), "other files are not touched");
    wp_fake_clear_faults(d);
    CHECK(read_ok(&f, "a.log", 0, 9, "x\n"), "cleared");
    wp_fake_free(&f);
}

static void test_dying(void)
{
    wp_fake f;
    wp_fake_init(&f, ":memory:", 1);
    wp_fake_folder *d = wp_fake_mkdir(&f, P);
    append(&f, "a.log", "");
    d->has_tear_append = true;
    d->tear_append = 2;
    CHECK(!append(&f, "a.log", "abc\n") && bytes_are(&f, "a.log", "ab") && !d->has_tear_append,
          "a short write; the app lives on");
    CHECK(!f.dead, "not dead");
    d->has_die_in_append = true;
    d->die_in_append = 1;
    CHECK(!append(&f, "a.log", "cde\n") && bytes_are(&f, "a.log", "abc") && f.dead,
          "dies in an append");
    CHECK(!append(&f, "a.log", "z") && !flush(&f, "a.log") && bytes_are(&f, "a.log", "abc"),
          "a dead app touches nothing");
    wp_fake_restart(&f);
    d->has_die_in_append = true;
    d->die_in_append = -1;
    CHECK(!append(&f, "a.log", "de\n") && bytes_are(&f, "a.log", "abcde"), "all but the last");
    wp_fake_restart(&f);
    d->has_die_in_append = true;
    d->die_in_append = 0;
    CHECK(!append(&f, "a.log", "f\n") && bytes_are(&f, "a.log", "abcde") && !d->has_die_in_append,
          "before anything is written");
    wp_fake_restart(&f);
    append(&f, "a.log", "\n");
    d->die_after_flush = true;
    CHECK(!flush(&f, "a.log") && f.dead, "dies after a flush");
    CHECK(wp_fake_file_find(d, "a.log")->flushed == 6 && !d->die_after_flush, "it was flushed");
    wp_fake_restart(&f);
    CHECK(flush(&f, "a.log"), "the next process flushes");
    /* Die at a point. */
    f.die_at_call = 1;
    uint64_t size;
    const wp_folder *h = &wp_fake_host(&f)->folder;
    CHECK(h->size(h->ctx, P, "a.log", &size) && !h->size(h->ctx, P, "a.log", &size) && f.dead,
          "die_at_call 1: the second call dies");
    wp_fake_restart(&f);
    wp_fake_free(&f);
}

static void test_power_cut(void)
{
    wp_fake f;
    wp_fake_init(&f, ":memory:", 1);
    wp_fake_folder *d = wp_fake_mkdir(&f, P);
    size_t len;
    append(&f, "a.log", "one\n");
    flush(&f, "a.log");
    append(&f, "a.log", "two\n");
    const uint8_t *nf = wp_fake_not_flushed(d, "a.log", &len);
    CHECK(len == 4 && memcmp(nf, "two\n", 4) == 0, "not_flushed");
    d->has_tear_append = true;
    d->tear_append = 2;
    append(&f, "a.log", "three\n");
    wp_fake_not_flushed(d, "a.log", &len);
    CHECK(len == 0, "the app was told it failed");
    wp_fake_deliver(d, "b.log", (const uint8_t *)"synced\n", 7);
    CHECK(bytes_are(&f, "a.log", "one\ntwo\nth"), "before the cut");
    wp_fake_power_cut(d);
    CHECK(bytes_are(&f, "a.log", "one\n") && bytes_are(&f, "b.log", "synced\n"),
          "flushed and synced bytes stay");
    append(&f, "a.log", "four\n");
    flush(&f, "a.log");
    wp_fake_power_cut(d);
    CHECK(bytes_are(&f, "a.log", "one\nfour\n"), "flushed after the cut");
    wp_fake_free(&f);
}

/* The cache of a dead app: what was committed before the death stays,
   nothing after it does; delete_cache removes the side files. */
static int count_rows(const char *path)
{
    sqlite3 *db = NULL;
    sqlite3_stmt *st = NULL;
    int n = -1;
    if (sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK &&
        sqlite3_prepare_v2(db, "SELECT count(*) FROM t", -1, &st, NULL) == SQLITE_OK &&
        sqlite3_step(st) == SQLITE_ROW)
        n = sqlite3_column_int(st, 0);
    sqlite3_finalize(st);
    sqlite3_close(db);
    return n;
}

static void test_cache_and_death(const char *dir)
{
    char path[4096];
    snprintf(path, sizeof path, "%s/fakes-test-cache.sqlite", dir);
    wp_fake f;
    wp_fake_init(&f, path, 1);
    sqlite3 *db = NULL;
    CHECK(sqlite3_open(path, &db) == SQLITE_OK, "open the cache");
    CHECK(sqlite3_exec(db,
                       "PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL;"
                       "CREATE TABLE t(x); INSERT INTO t VALUES(1);",
                       NULL, NULL, NULL) == SQLITE_OK,
          "write");
    wp_fake_die(&f);
    CHECK(sqlite3_exec(db, "INSERT INTO t VALUES(2);", NULL, NULL, NULL) == SQLITE_OK,
          "the dead process's core writes on");
    sqlite3_close(db); /* the dead core is dropped: a checkpoint */
    CHECK(count_rows(path) == 2, "two rows before the restart");
    wp_fake_restart(&f);
    CHECK(count_rows(path) == 1, "the row written after the death is gone");
    CHECK(wp_fake_cache_exists(&f), "the cache exists");
    const wp_private *p = &wp_fake_host(&f)->private_storage;
    f.fail_delete_cache = true;
    CHECK(!p->delete_cache(p->ctx) && wp_fake_cache_exists(&f), "fail_delete_cache");
    f.fail_delete_cache = false;
    CHECK(p->delete_cache(p->ctx) && !wp_fake_cache_exists(&f), "delete_cache");
    char side[4200];
    snprintf(side, sizeof side, "%s-wal", path);
    FILE *fp = fopen(side, "rb");
    CHECK(fp == NULL, "no -wal left");
    if (fp)
        fclose(fp);
    wp_fake_cache_junk(&f);
    CHECK(count_rows(path) == -1, "junk is no database");
    wp_fake_cache_delete(&f);
    wp_fake_free(&f);
}

/* ---- The runner of scenario.h, on a mock app ------------------------------ */

typedef struct mock {
    wp_fake *device;
    uint64_t tx;
    bool has_edit;
} mock;

static bool mock_start(void *ctx, wp_fake *device, size_t good, size_t failing)
{
    mock *m = ctx;
    (void)good;
    (void)failing;
    m->device = device;
    m->tx = 1;
    const wp_private *p = &wp_fake_host(device)->private_storage;
    p->take_lock(p->ctx);
    const wp_folder *h = &wp_fake_host(device)->folder;
    h->create(h->ctx, "/private/logs");
    h->append(h->ctx, "/private/logs", "own.log", NULL, 0);
    return true;
}

static void mock_stop(void *ctx)
{
    ((mock *)ctx)->device = NULL;
}

static void mock_edit(void *ctx, int64_t now, const scn_write *writes, size_t count,
                      const char **outcome, int64_t *l, int64_t *c)
{
    mock *m = ctx;
    const wp_folder *h = &wp_fake_host(m->device)->folder;
    bool ok = count == 1 && writes[0].value_len == 3 && memcmp(writes[0].value, "\"a\"", 3) == 0;
    ok = ok && h->append(h->ctx, "/private/logs", "own.log", (const uint8_t *)"x\n", 2) &&
         h->flush(h->ctx, "/private/logs", "own.log");
    *outcome = ok ? "written" : "failed";
    *l = now;
    *c = 2;
    m->tx++;
    m->has_edit = ok;
}

static bool mock_exit(void *ctx, const char **word)
{
    (void)ctx;
    *word = "none";
    return true;
}

static bool mock_tx(void *ctx, uint64_t *n)
{
    *n = ((mock *)ctx)->tx;
    return true;
}

static bool mock_entries(void *ctx, void (*each)(void *arg, const scn_entry *e), void *arg)
{
    mock *m = ctx;
    if (m->has_edit) {
        scn_entry e = {
            (const uint8_t *)"t1",    2, (const uint8_t *)"title", 5, 5, 2, "00000000000000aa",
            (const uint8_t *)"\"a\"", 3};
        each(arg, &e);
    }
    return true;
}

static bool mock_logs(void *ctx,
                      void (*each)(void *arg, const char *name, uint64_t pos, uint32_t head),
                      void *arg)
{
    (void)ctx;
    each(arg, "own.log", 0, 0);
    return true;
}

/* Rows of a scenario file the test writes; `bad` puts in wrong
   expectations, which must all be caught. */
static void write_rows(const char *path, bool bad)
{
    FILE *fp = fopen(path, "wb");
    if (!fp)
        vec_die("cannot write %s", path);
    fputs("scenario\tmock/one\n"
          "put\tinstall id\t6161\n"
          "start\n"
          "x\texit\tnone\n"
          "x\ttransactions\t1\n"
          "x\tlocked\t1\n"
          "edit\t5\t1\n"
          "write\t7431\t7469746c65\t226122\n",
          fp);
    fputs(bad ? "x\toutcome\twritten\t5\t3\n" : "x\toutcome\twritten\t5\t2\n", fp);
    fputs(bad ? "x\ttransactions\t2\n" : "x\ttransactions\t1\n", fp);
    fputs("x\tentries\t1\n", fp);
    fputs(bad ? "x\tentry\t7431\t7469746c65\t5\t2\t00000000000000aa\t226222\n"
              : "x\tentry\t7431\t7469746c65\t5\t2\t00000000000000aa\t226122\n",
          fp);
    fputs("x\tlogs\t1\n"
          "x\tlog\town.log\t0\t0\n",
          fp);
    fputs(bad ? "x\tfile\t/private/logs\town.log\t7879\n"
              : "x\tfile\t/private/logs\town.log\t780a\n",
          fp);
    fputs(bad ? "x\tfiles\t/private/logs\t2\n" : "x\tfiles\t/private/logs\t1\n", fp);
    fputs(bad ? "x\tprivate\tinstall id\t6162\n" : "x\tprivate\tinstall id\t6161\n", fp);
    fputs("stop\n", fp);
    fputs(bad ? "x\tlocked\t1\n" : "x\tlocked\t0\n", fp);
    fputs("mkdir\t/d\n"
          "deliver\t/d\ta\t6869\n"
          "fault\t/d\tdie_in_append\t1\n",
          fp);
    fputs(bad ? "x\tdied\n" : "", fp); /* no app operation died */
    fputs("end\n"
          "scenario\tother/skipped by prefix\n"
          "bogus\n"
          "end\n"
          "scenario\tmock/needs read_pass\n"
          "start\n"
          "read_pass\n"
          "x\texit\tnone\n"
          "end\n",
          fp);
    fclose(fp);
}

static void test_runner(const char *dir)
{
    char path[4096];
    snprintf(path, sizeof path, "%s/fakes-test-scenarios.tsv", dir);
    mock m = {0};
    scn_driver d = {0};
    d.ctx = &m;
    d.start = mock_start;
    d.stop = mock_stop;
    d.edit = mock_edit;
    d.exit = mock_exit;
    d.transactions = mock_tx;
    d.entries = mock_entries;
    d.logs = mock_logs;

    write_rows(path, false);
    long failures = vec_failures, checks = vec_checks;
    scn_run(path, "mock/", &d, dir);
    CHECK(vec_failures == failures, "the runner passes a right scenario");
    CHECK(vec_checks - checks >= 12, "the runner checked the rows (%ld)", vec_checks - checks);
    CHECK(scn_ran == 1 && scn_skipped == 1, "one ran, one skipped (no read_pass): %ld, %ld",
          scn_ran, scn_skipped);

    write_rows(path, true);
    printf("The runner on wrong expectations; these 8 FAIL lines are expected:\n");
    failures = vec_failures;
    m = (mock){0};
    scn_run(path, "mock/", &d, NULL);
    long caught = vec_failures - failures;
    /* outcome, transactions, entries, file, files, private, locked, died */
    vec_failures = failures;
    CHECK(caught == 8, "the runner catches every wrong expectation: %ld of 8", caught);
    remove(path);
}

int main(int argc, char **argv)
{
    test_clock();
    test_random();
    test_private();
    test_folder();
    test_folder_faults();
    test_sync_side();
    test_unopenable();
    test_dying();
    test_power_cut();
    test_cache_and_death(argc > 1 ? argv[1] : ".");
    test_runner(argc > 1 ? argv[1] : ".");
    scn_check_file(vec_path(argc, argv, "storage.tsv"));
    return vec_done("fakes");
}
