/* Direct checks of core/src/timer.h (the rules reach it through actions.tsv, docs/PLAN.md
   D-M5-10; these are the cases no row of it holds).
   6.5, the snooze in app-private storage (D-M5-5): the stored form is the JSON array
   `[start, minutes]`; any other bytes are no snooze; it is read once; a storage that cannot be read
   gives none; "Still working" keeps it in memory when the put fails.  Out of memory changes
   nothing.
   6.3 rule 3: among the `run` entries of other installs whose effective value is not null and whose
   stamp is greater than the stamp of this install's own `run` entry, the one with the greatest
   stamp, and of two with equal stamps the greater entry in the order of 1.5.  The cache is made
   with wp_cache_create and filled through wp_entries_apply; a value that is not JSON is put there
   with SQL (a cache altered outside the core).  Every allocation failing in turn, and a cache that
   cannot be read (WP_ERR_CACHE, 1.9). */
// covers: 6.3, 6.5, 1.6
#include <inttypes.h>
#include <sqlite3.h>

#include "buf.h"
#include "cache.h"
#include "crc32.h"
#include "entries.h"
#include "fakes.h"
#include "line.h"
#include "store.h"
#include "timer.h"
#include "vec.h"

#define OWN "0123456789abcdef"
#define B "bbbbbbbbbbbbbbbb"
#define C "cccccccccccccccc"
#define D "dddddddddddddddd"
#define MEMORY ":memory:"
#define SENT_START INT64_C(-77)

static wp_arena *new_arena(void)
{
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    return arena;
}

/* ---- 6.5: the snooze ---- */

static wp_snooze parse(const char *text, wp_err *e)
{
    wp_arena *arena = new_arena();
    wp_snooze s = {true, true, 11, 22};
    *e = wp_timer_snooze_parse((const uint8_t *)text, strlen(text), arena, &s);
    wp_arena_free(arena);
    return s;
}

static void test_snooze_parse(void)
{
    static const struct {
        const char *text;
        int64_t start, minutes;
    } good[] = {{"[5, 7]", 5, 7},
                {"[5,7]", 5, 7},
                {" [ 1800000000000 , 150 ] ", INT64_C(1800000000000), 150},
                {"[0, 0]", 0, 0},
                {"[9007199254740991, 9007199254740991]", INT64_C(9007199254740991),
                 INT64_C(9007199254740991)}};
    for (size_t i = 0; i < sizeof good / sizeof good[0]; i++) {
        wp_err e;
        wp_snooze s = parse(good[i].text, &e);
        vec_check(e == WP_ERR_OK && s.set && s.start == good[i].start &&
                      s.minutes == good[i].minutes,
                  NULL, "6.5", "the stored snooze %s: error %d, set %d, (%lld, %lld)", good[i].text,
                  (int)e, s.set, (long long)s.start, (long long)s.minutes);
    }
    static const char *const none[] = {
        "",           "null",       "[",        "[5, 7",       "5, 7",       "{}",
        "7",          "\"[5, 7]\"", "[]",       "[5]",         "[5, 7, 9]",  "[\"5\", 7]",
        "[5, \"7\"]", "[5.5, 7]",   "[5, 7.5]", "[null, 7]",   "[5, null]",  "[true, 7]",
        "[5, [7]]",   "[[5], 7]",   "[5, {}]",  "{\"a\":[5]}", "[5, 7] [5]", "[1e400, 7]",
        "[5, 1e400]", "\xff"};
    for (size_t i = 0; i < sizeof none / sizeof none[0]; i++) {
        wp_err e;
        wp_snooze s = parse(none[i], &e);
        vec_check(e == WP_ERR_OK && !s.set, NULL, "6.5",
                  "the stored bytes %s are a snooze (error %d, set %d)", none[i], (int)e, s.set);
    }
    /* Out of memory: the error, then the value. */
    bool reached_end = false;
    int failed = 0;
    for (long k = 0; k < 100 && !reached_end; k++) {
        wp_arena *arena = new_arena();
        wp_snooze s = {true, false, 0, 0};
        wp_buf_fail_after(k);
        wp_err e = wp_timer_snooze_parse((const uint8_t *)"[5, 7]", 6, arena, &s);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "CONV-4",
                  "snooze parse, allocation %ld failing: error %d", k, (int)e);
        if (e == WP_ERR_NO_MEMORY) {
            failed++;
            vec_check(!s.set, NULL, "CONV-4", "allocation %ld failing gave a snooze", k);
        } else {
            reached_end = true;
            vec_check(s.set && s.start == 5 && s.minutes == 7, NULL, "6.5",
                      "the snooze after %ld failing allocations", k);
        }
        wp_arena_free(arena);
    }
    vec_check(reached_end && failed > 0, NULL, "CONV-4", "snooze parse: %d allocations failed",
              failed);
}

static bool buf_is(const wp_buf *b, const char *text)
{
    return b->len == strlen(text) && memcmp(b->data, text, b->len) == 0;
}

static void test_snooze_format(void)
{
    static const struct {
        int64_t start, minutes;
        const char *text;
    } rows[] = {
        {5, 7, "[5, 7]"}, {INT64_C(1800000000000), 150, "[1800000000000, 150]"}, {0, 0, "[0, 0]"}};
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        wp_buf out;
        wp_buf_init(&out);
        wp_err e = wp_timer_snooze_format(&out, rows[i].start, rows[i].minutes);
        vec_check(e == WP_ERR_OK && buf_is(&out, rows[i].text), NULL, "6.5",
                  "the stored form of (%lld, %lld): error %d, %.*s", (long long)rows[i].start,
                  (long long)rows[i].minutes, (int)e, (int)out.len, (const char *)out.data);
        wp_buf_free(&out);
    }
    /* Appended to what the buffer holds; out of memory at every place. */
    bool reached_end = false;
    int failed = 0;
    for (long k = 0; k < 100 && !reached_end; k++) {
        wp_buf out;
        wp_buf_init(&out);
        wp_buf_fail_after(k);
        wp_err e = wp_timer_snooze_format(&out, INT64_C(1800000000000), INT64_C(123456789012));
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "CONV-4",
                  "snooze format, allocation %ld failing: error %d", k, (int)e);
        if (e == WP_ERR_NO_MEMORY) {
            failed++;
        } else {
            reached_end = true;
            vec_check(buf_is(&out, "[1800000000000, 123456789012]"), NULL, "6.5",
                      "the stored form after %ld failing allocations", k);
        }
        wp_buf_free(&out);
    }
    vec_check(reached_end && failed > 0, NULL, "CONV-4", "snooze format: %d allocations failed",
              failed);
}

/* The form is appended to what the buffer holds.  With room left for 0, 1, 2, ... bytes, each
   append of the form in turn is the one that has to allocate, and that can fail: the bytes there
   before are still there. */
static void test_snooze_format_full_buffer(void)
{
    static const char want[] = "[1800000000000, 150]";
    int failed = 0;
    for (size_t room = 0; room <= sizeof want; room++) {
        for (long k = -1; k < 1; k++) {
            wp_buf out;
            wp_buf_init(&out);
            if (wp_buf_reserve(&out, 1) != WP_ERR_OK)
                vec_die("out of memory");
            const size_t before = out.cap - room;
            for (size_t i = 0; i < before; i++) {
                if (wp_buf_append_byte(&out, 'x') != WP_ERR_OK)
                    vec_die("out of memory");
            }
            wp_buf_fail_after(k);
            wp_err e = wp_timer_snooze_format(&out, INT64_C(1800000000000), 150);
            wp_buf_fail_after(-1);
            bool kept = out.len >= before;
            for (size_t i = 0; kept && i < before; i++)
                kept = out.data[i] == 'x';
            const bool whole = out.len == before + sizeof want - 1 &&
                               memcmp(out.data + before, want, sizeof want - 1) == 0;
            vec_check(kept && (e == WP_ERR_NO_MEMORY ? k == 0 && room < sizeof want - 1
                                                     : e == WP_ERR_OK && whole),
                      NULL, "CONV-4", "snooze format with room for %zu, allocation %ld: error %d",
                      room, k, (int)e);
            failed += e == WP_ERR_NO_MEMORY;
            wp_buf_free(&out);
        }
    }
    vec_check(failed == (int)sizeof want - 1, NULL, "CONV-4",
              "snooze format: %d allocations failed", failed);
}

static void put_text(wp_fake *dev, const char *key, const char *text)
{
    wp_fake_put(dev, key, (const uint8_t *)text, strlen(text));
}

static bool stored_is(const wp_fake *dev, const char *text)
{
    size_t len = 0;
    const uint8_t *v = wp_fake_get(dev, WP_KEY_SNOOZE, &len);
    return text == NULL ? v == NULL : v && len == strlen(text) && memcmp(v, text, len) == 0;
}

static void test_snooze_load(void)
{
    wp_fake dev;
    wp_fake_init(&dev, MEMORY, 1);
    const wp_private *p = &wp_fake_host(&dev)->private_storage;
    wp_arena *arena = new_arena();

    /* never stored: loaded, none */
    wp_snooze s = {false, true, 3, 4};
    wp_err e = wp_timer_snooze_load(&s, p, arena);
    vec_check(e == WP_ERR_OK && s.loaded && !s.set, NULL, "6.5",
              "no stored snooze: error %d, loaded %d, set %d", (int)e, s.loaded, s.set);

    /* stored: read once */
    put_text(&dev, WP_KEY_SNOOZE, "[1800000000000, 150]");
    s = (wp_snooze){false, false, 0, 0};
    e = wp_timer_snooze_load(&s, p, arena);
    vec_check(e == WP_ERR_OK && s.loaded && s.set && s.start == INT64_C(1800000000000) &&
                  s.minutes == 150,
              NULL, "6.5", "the stored snooze: error %d, loaded %d, set %d", (int)e, s.loaded,
              s.set);
    put_text(&dev, WP_KEY_SNOOZE, "[1, 2]");
    const unsigned long gets = dev.calls[WP_FAKE_CALL_GET];
    e = wp_timer_snooze_load(&s, p, arena);
    vec_check(e == WP_ERR_OK && s.set && s.start == INT64_C(1800000000000) && s.minutes == 150 &&
                  dev.calls[WP_FAKE_CALL_GET] == gets,
              NULL, "6.5", "a loaded snooze was read again");

    /* not the form: none */
    put_text(&dev, WP_KEY_SNOOZE, "{\"start\":5}");
    s = (wp_snooze){false, true, 3, 4};
    e = wp_timer_snooze_load(&s, p, arena);
    vec_check(e == WP_ERR_OK && s.loaded && !s.set, NULL, "6.5",
              "stored bytes of another form: error %d, loaded %d, set %d", (int)e, s.loaded, s.set);

    /* a storage that cannot be read: none, and not asked again */
    put_text(&dev, WP_KEY_SNOOZE, "[5, 7]");
    dev.fail_get = 1;
    s = (wp_snooze){false, true, 3, 4};
    e = wp_timer_snooze_load(&s, p, arena);
    vec_check(e == WP_ERR_OK && s.loaded && !s.set && dev.fail_get == 0, NULL, "6.5",
              "a storage that cannot be read: error %d, loaded %d, set %d", (int)e, s.loaded,
              s.set);
    e = wp_timer_snooze_load(&s, p, arena);
    vec_check(e == WP_ERR_OK && s.loaded && !s.set, NULL, "6.5",
              "a snooze that could not be read was read at the next call");

    /* a value longer than the first buffer; out of memory leaves it not loaded and unchanged */
    char big[400];
    memset(big, ' ', sizeof big);
    memcpy(big, "[5,", 3);
    memcpy(big + sizeof big - 3, "7]", 3);
    put_text(&dev, WP_KEY_SNOOZE, big);
    bool reached_end = false;
    int failed = 0;
    for (long k = 0; k < 100 && !reached_end; k++) {
        wp_arena *a = new_arena();
        s = (wp_snooze){false, true, 3, 4};
        wp_buf_fail_after(k);
        e = wp_timer_snooze_load(&s, p, a);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "CONV-4",
                  "snooze load, allocation %ld failing: error %d", k, (int)e);
        if (e == WP_ERR_NO_MEMORY) {
            failed++;
            vec_check(!s.loaded && s.set && s.start == 3 && s.minutes == 4, NULL, "CONV-4",
                      "snooze load, allocation %ld failing changed the snooze", k);
        } else {
            reached_end = true;
            vec_check(s.loaded && s.set && s.start == 5 && s.minutes == 7, NULL, "6.5",
                      "the long stored snooze after %ld failing allocations", k);
        }
        wp_arena_free(a);
    }
    vec_check(reached_end && failed > 1, NULL, "CONV-4", "snooze load: %d allocations failed",
              failed);
    wp_arena_free(arena);
    wp_fake_free(&dev);
}

static void test_snooze_store(void)
{
    wp_fake dev;
    wp_fake_init(&dev, MEMORY, 1);
    const wp_private *p = &wp_fake_host(&dev)->private_storage;

    wp_snooze s = {false, false, 0, 0};
    wp_err e = wp_timer_snooze_store(&s, p, INT64_C(1800000000000), 150);
    vec_check(e == WP_ERR_OK && s.loaded && s.set && s.start == INT64_C(1800000000000) &&
                  s.minutes == 150 && stored_is(&dev, "[1800000000000, 150]"),
              NULL, "6.5", "still working: error %d, set %d, stored %d", (int)e, s.set,
              stored_is(&dev, "[1800000000000, 150]"));
    /* what is stored is what a new process loads */
    wp_arena *arena = new_arena();
    wp_snooze again = {false, false, 0, 0};
    e = wp_timer_snooze_load(&again, p, arena);
    vec_check(e == WP_ERR_OK && again.set && again.start == s.start && again.minutes == s.minutes,
              NULL, "6.5", "the stored snooze is not the one loaded");
    wp_arena_free(arena);

    /* a put that fails: kept in memory, the storage as it was (D-M5-5) */
    dev.fail_put = 1;
    e = wp_timer_snooze_store(&s, p, INT64_C(1800000000000), 290);
    vec_check(e == WP_ERR_OK && s.loaded && s.set && s.minutes == 290 && dev.fail_put == 0 &&
                  stored_is(&dev, "[1800000000000, 150]"),
              NULL, "6.5", "still working with a put that fails: error %d, set %d, minutes %lld",
              (int)e, s.set, (long long)s.minutes);

    /* out of memory: nothing changed, nothing put */
    bool reached_end = false;
    int failed = 0;
    for (long k = 0; k < 100 && !reached_end; k++) {
        s = (wp_snooze){true, true, 3, 4};
        const unsigned long puts = dev.calls[WP_FAKE_CALL_PUT];
        wp_buf_fail_after(k);
        e = wp_timer_snooze_store(&s, p, 60000, 31);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "CONV-4",
                  "snooze store, allocation %ld failing: error %d", k, (int)e);
        if (e == WP_ERR_NO_MEMORY) {
            failed++;
            vec_check(s.loaded && s.set && s.start == 3 && s.minutes == 4 &&
                          dev.calls[WP_FAKE_CALL_PUT] == puts &&
                          stored_is(&dev, "[1800000000000, 150]"),
                      NULL, "CONV-4", "snooze store, allocation %ld failing changed something", k);
        } else {
            reached_end = true;
            vec_check(s.set && s.start == 60000 && s.minutes == 31 &&
                          stored_is(&dev, "[60000, 31]"),
                      NULL, "6.5", "the snooze after %ld failing allocations", k);
        }
    }
    vec_check(reached_end && failed > 0, NULL, "CONV-4", "snooze store: %d allocations failed",
              failed);
    wp_fake_free(&dev);
}

/* 6.5: the snooze counts only while its start equals the run's. */
static void test_snooze_counts(void)
{
    const int64_t start = INT64_C(1800000000000);
    const wp_snooze none = {true, false, start, 5};
    const wp_snooze mine = {true, true, start, 200};
    const wp_snooze other = {true, true, start + 1, 5};
    vec_check(wp_timer_limit(start, 0, &none) == 120 && wp_timer_limit(start, 0, &mine) == 200 &&
                  wp_timer_limit(start, 0, &other) == 120 &&
                  wp_timer_limit(start, 20, &other) == 50,
              NULL, "6.5", "the limit of the question with a snooze");
    vec_check(!wp_timer_question(start, 0, &mine, start + 200 * INT64_C(60000) - 1) &&
                  wp_timer_question(start, 0, &mine, start + 200 * INT64_C(60000)) &&
                  wp_timer_question(start, 0, &other, start + 120 * INT64_C(60000)) &&
                  !wp_timer_question(start, 0, &other, start + 120 * INT64_C(60000) - 1),
              NULL, "6.5", "the question with a snooze");
}

/* ---- 6.3 rule 3 ---- */

typedef struct write3 {
    const char *item, *field, *value;
} write3;

/* One line of device `d` with stamp (l, c) and the writes given, applied to the cache. */
static void apply(wp_cache *cache, int64_t l, int64_t c, const char *d, const write3 *w, size_t n)
{
    char json[2000], line[2100];
    size_t at = (size_t)snprintf(
        json, sizeof json, "{\"l\":%" PRId64 ",\"c\":%" PRId64 ",\"d\":\"%s\",\"w\":[", l, c, d);
    for (size_t i = 0; i < n; i++)
        at += (size_t)snprintf(json + at, sizeof json - at, "%s[\"%s\",\"%s\",%s]", i ? "," : "",
                               w[i].item, w[i].field, w[i].value);
    at += (size_t)snprintf(json + at, sizeof json - at, "]}");
    if (at >= sizeof json)
        vec_die("the line is too long");
    int m = snprintf(line, sizeof line, "%08" PRIx32 " %s\n", wp_crc32((const uint8_t *)json, at),
                     json);
    wp_arena *arena = new_arena();
    wp_edit edit;
    bool valid = false;
    if (wp_line_parse((const uint8_t *)line, (size_t)m, arena, &valid, &edit) != WP_ERR_OK ||
        !valid)
        vec_die("not a valid line: %s", json);
    if (wp_cache_begin(cache) != WP_ERR_OK || wp_entries_apply(cache, &edit) != WP_ERR_OK ||
        wp_cache_commit(cache) != WP_ERR_OK)
        vec_die("cannot apply a line");
    wp_arena_free(arena);
}

static void apply1(wp_cache *cache, int64_t l, int64_t c, const char *d, const char *item,
                   const char *field, const char *value)
{
    const write3 w = {item, field, value};
    apply(cache, l, c, d, &w, 1);
}

/* A value put in the cache from outside the core: bytes that no valid line holds. */
static void put_raw(wp_cache *cache, const char *item, const char *field, int64_t l,
                    const char *value)
{
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(wp_cache_db(cache), "INSERT INTO entries VALUES(?, ?, ?, 0, ?, ?)", -1,
                           &st, NULL) != SQLITE_OK)
        vec_die("cannot prepare the raw insert");
    sqlite3_bind_blob(st, 1, item, (int)strlen(item), SQLITE_STATIC);
    sqlite3_bind_blob(st, 2, field, (int)strlen(field), SQLITE_STATIC);
    sqlite3_bind_int64(st, 3, l);
    sqlite3_bind_text(st, 4, D, -1, SQLITE_STATIC);
    sqlite3_bind_blob(st, 5, value, (int)strlen(value), SQLITE_STATIC);
    if (sqlite3_step(st) != SQLITE_DONE)
        vec_die("cannot store a raw value: %s", sqlite3_errmsg(wp_cache_db(cache)));
    sqlite3_finalize(st);
}

static wp_cache *new_cache(void)
{
    wp_cache *cache = NULL;
    if (wp_cache_create(MEMORY, OWN, NULL, &cache) != WP_ERR_OK || !cache)
        vec_die("cannot make the cache");
    return cache;
}

static wp_store make_store(wp_cache *cache)
{
    wp_store store;
    memset(&store, 0, sizeof store); /* store.arena is NULL: using it would crash */
    memcpy(store.install_id, OWN, sizeof OWN);
    store.cache = cache;
    store.cache_serial = 1;
    return store;
}

typedef struct got {
    wp_err e;
    bool found;
    int64_t start;
} got;

static got newer(wp_cache *cache)
{
    wp_store store = make_store(cache);
    wp_arena *arena = new_arena();
    got g = {WP_ERR_OK, true, SENT_START};
    g.e = wp_timer_newer_run(&store, arena, &g.found, &g.start);
    wp_arena_free(arena);
    return g;
}

/* The answer, and the same answer after every allocation failed in turn. */
static void check_newer(wp_cache *cache, bool found, int64_t start, const char *what)
{
    got g = newer(cache);
    vec_check(g.e == WP_ERR_OK && g.found == found && g.start == (found ? start : SENT_START), NULL,
              "6.3", "%s: error %d, found %d, start %lld (want %d, %lld)", what, (int)g.e, g.found,
              (long long)g.start, found, (long long)start);
    for (long k = 0;; k++) {
        if (k > 400)
            vec_die("%s: still fails with allocation %ld failing", what, k);
        wp_store store = make_store(cache);
        wp_arena *arena = new_arena();
        got f = {WP_ERR_OK, true, SENT_START};
        wp_buf_fail_after(k);
        f.e = wp_timer_newer_run(&store, arena, &f.found, &f.start);
        wp_buf_fail_after(-1);
        wp_arena_free(arena);
        if (f.e == WP_ERR_NO_MEMORY) {
            vec_check(!f.found && f.start == SENT_START, NULL, "CONV-4",
                      "%s: allocation %ld failing gave a run", what, k);
            continue;
        }
        vec_check(f.e == WP_ERR_OK && f.found == found && f.start == (found ? start : SENT_START),
                  NULL, "6.3", "%s, after %ld failing allocations: error %d, found %d, start %lld",
                  what, k, (int)f.e, f.found, (long long)f.start);
        break;
    }
}

#define RUN(task, start) "{\"task\":\"" task "\",\"start\":" #start "}"
#define TASK "t00000000000000aa"

static void test_newer_run(void)
{
    /* no `run` entry of this install: none, whatever the others hold */
    wp_cache *cache = new_cache();
    check_newer(cache, false, 0, "an empty cache");
    apply1(cache, 50, 0, B, "r" B, "run", RUN(TASK, 500));
    apply1(cache, 60, 0, C, "r" C, "run", RUN(TASK, 600));
    check_newer(cache, false, 0, "no own run entry");

    /* own entry newer than every other: none */
    apply1(cache, 100, 5, OWN, "r" OWN, "run", RUN(TASK, 1000));
    check_newer(cache, false, 0, "the other runs are older");

    /* the same l with a smaller c, and the same (l, c) with a smaller d: older */
    apply1(cache, 100, 4, D, "r" D, "run", RUN(TASK, 1004));
    check_newer(cache, false, 0, "a run with a smaller counter");
    wp_cache_close(cache);
    cache = new_cache();
    apply1(cache, 100, 5, "ffffffffffffffff", "r" OWN, "run", RUN(TASK, 1000));
    apply1(cache, 100, 5, D, "r" D, "run", RUN(TASK, 1005));
    check_newer(cache, false, 0, "a run with a smaller device id");
    apply1(cache, 100, 5, "ffffffffffffffff", "r" C, "run", RUN(TASK, 1006));
    check_newer(cache, false, 0, "a run with the stamp of the own entry");
    wp_cache_close(cache);

    /* one newer run: its start; a greater counter or device id at the same l is newer */
    cache = new_cache();
    apply1(cache, 100, 5, OWN, "r" OWN, "run", RUN(TASK, 1000));
    apply1(cache, 100, 5, B, "r" B, "run", RUN("another task", 1100));
    check_newer(cache, true, 1100, "a run with a greater device id");
    wp_cache_close(cache);
    cache = new_cache();
    apply1(cache, 100, 5, OWN, "r" OWN, "run", RUN(TASK, 1000));
    apply1(cache, 100, 6, "0000000000000000", "r" B, "run", RUN(TASK, 1200));
    check_newer(cache, true, 1200, "a run with a greater counter");

    /* several: the greatest stamp, in whatever order the cache gives them */
    apply1(cache, 300, 0, C, "r" C, "run", RUN(TASK, 3000));
    check_newer(cache, true, 3000, "two newer runs");
    apply1(cache, 200, 0, D, "r" D, "run", RUN(TASK, 2000));
    check_newer(cache, true, 3000, "three newer runs");
    apply1(cache, 400, 0, "aaaaaaaaaaaaaaaa", "raaaaaaaaaaaaaaaa", "run", RUN(TASK, 4000));
    check_newer(cache, true, 4000, "four newer runs");

    /* a newer run that is null, and newer values that are not allowed (effective null, 1.6), do
       not count; the own entry may itself be null */
    apply1(cache, 500, 0, B, "r" B, "run", "null");
    check_newer(cache, true, 4000, "the newest run is null");
    apply1(cache, 600, 0, C, "r" C, "run", "{\"task\":7,\"start\":6000}");
    check_newer(cache, true, 4000, "the newest run is not allowed");
    apply1(cache, 700, 0, D, "r" D, "run", "\"running\"");
    check_newer(cache, true, 4000, "the newest run is a string");
    apply1(cache, 800, 0, "aaaaaaaaaaaaaaaa", "raaaaaaaaaaaaaaaa", "run",
           "{\"task\":\"x\",\"start\":1.5}");
    check_newer(cache, false, 0, "every newer run is null or not allowed");
    apply1(cache, 150, 0, OWN, "r" OWN, "run", "null");
    check_newer(cache, false, 0, "an own run entry that is null, the others not allowed");
    apply1(cache, 900, 0, B, "r" B, "run", RUN(TASK, 9000));
    check_newer(cache, true, 9000, "an own run entry that is null");
    wp_cache_close(cache);

    /* other fields of a run item, and a `run` field of items that are no run, are not runs */
    cache = new_cache();
    apply1(cache, 100, 0, OWN, "r" OWN, "run", RUN(TASK, 1000));
    apply1(cache, 200, 0, B, "r" B, "ran", RUN(TASK, 2000));
    apply1(cache, 210, 0, B, "r" B, "runs", RUN(TASK, 2100));
    apply1(cache, 220, 0, B, "r" B, "ru", RUN(TASK, 2200));
    apply1(cache, 230, 0, B, "r" B, "start", "2300");
    apply1(cache, 240, 0, B, TASK, "run", RUN(TASK, 2400));
    apply1(cache, 250, 0, B, "settings", "run", RUN(TASK, 2500));
    apply1(cache, 260, 0, B, "r" B "0", "run", RUN(TASK, 2600));
    apply1(cache, 270, 0, B, "rBBBBBBBBBBBBBBBB", "run", RUN(TASK, 2700));
    apply1(cache, 280, 0, B, "g" B, "run", RUN(TASK, 2800));
    /* a later line of another device writing this install's own item is not another install's run:
       it is the own entry, and nothing is newer than it */
    check_newer(cache, false, 0, "fields and items that are no run");
    apply1(cache, 150, 0, C, "r" C, "run", RUN(TASK, 1500));
    check_newer(cache, true, 1500, "a run among fields and items that are no run");
    apply1(cache, 290, 0, B, "r" OWN, "run", RUN(TASK, 2900));
    check_newer(cache, false, 0, "the own run entry written by another device");
    wp_cache_close(cache);

    /* a stored value that is not JSON (a cache altered outside the core): no run of 6.3 */
    cache = new_cache();
    apply1(cache, 100, 0, OWN, "r" OWN, "run", RUN(TASK, 1000));
    put_raw(cache, "r" B, "run", 200, "{\"task\":");
    check_newer(cache, false, 0, "a newer value that is not JSON");
    apply1(cache, 150, 0, C, "r" C, "run", RUN(TASK, 1500));
    check_newer(cache, true, 1500, "a run older than a value that is not JSON");
    wp_cache_close(cache);
}

/* Two runs of other installs with equal stamps (one line wrote both): the entry that is the
   greater in the order of 1.5, by the bytes of the value, whichever item the cache gives first. */
static void test_equal_stamps(void)
{
    static const struct {
        const char *b, *c; /* the values of r+B and r+C */
        int64_t want;
    } rows[] = {{RUN(TASK, 2001), RUN(TASK, 2002), 2002},
                {RUN(TASK, 2002), RUN(TASK, 2001), 2002},
                {RUN("a", 2009), RUN("b", 2001), 2001},
                {RUN("b", 2001), RUN("a", 2009), 2001},
                /* by bytes, not by number: "20}" is greater than "200}" */
                {RUN(TASK, 20), RUN(TASK, 200), 20},
                {RUN(TASK, 200), RUN(TASK, 20), 20},
                /* the greater entry is null or not allowed: the other one */
                {RUN(TASK, 2001), "null", 2001},
                {"null", RUN(TASK, 2001), 2001},
                {"{\"task\":\"t\",\"start\":2001}", "{\"task\":\"t\",\"start\":\"9\"}", 2001}};
    for (size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        wp_cache *cache = new_cache();
        apply1(cache, 100, 0, OWN, "r" OWN, "run", RUN(TASK, 1000));
        const write3 w[2] = {{"r" B, "run", rows[i].b}, {"r" C, "run", rows[i].c}};
        apply(cache, 200, 3, D, w, 2);
        char what[64];
        snprintf(what, sizeof what, "equal stamps, case %zu", i);
        check_newer(cache, true, rows[i].want, what);
        /* and with an older run and a run of equal l and smaller counter beside them */
        apply1(cache, 200, 2, D, "r" D, "run", RUN(TASK, 7777));
        check_newer(cache, true, rows[i].want, what);
        wp_cache_close(cache);
    }
}

/* 1.9: a cache that cannot be read. */
static void test_newer_run_cache_errors(void)
{
    wp_cache *cache = new_cache();
    apply1(cache, 100, 0, OWN, "r" OWN, "run", RUN(TASK, 1000));
    apply1(cache, 200, 0, B, "r" B, "run", RUN(TASK, 2000));

    char *msg = NULL;
    if (sqlite3_exec(wp_cache_db(cache), "DROP TABLE entries", NULL, NULL, &msg) != SQLITE_OK)
        vec_die("cannot drop the entries: %s", msg ? msg : "?");
    got g = newer(cache);
    vec_check(g.e == WP_ERR_CACHE && !g.found && g.start == SENT_START, NULL, "1.9",
              "a cache without its entries: error %d, found %d", (int)g.e, g.found);
    wp_cache_close(cache);
}

int main(void)
{
    test_snooze_parse();
    test_snooze_format();
    test_snooze_format_full_buffer();
    test_snooze_load();
    test_snooze_store();
    test_snooze_counts();
    test_newer_run();
    test_equal_stamps();
    test_newer_run_cache_errors();
    return vec_done("timer");
}
