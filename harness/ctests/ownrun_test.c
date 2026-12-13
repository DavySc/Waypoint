/* Checks of WO-4.03 (core/src/ownrun.h) against harness/vectors ownrun.tsv, all from the
   reference's Install.own_run: a cache made with wp_cache_create and filled through
   wp_entries_apply with the lines of a row (no entry; null; a run on a task id, on a string that
   is not one, on "" and on a string with U+0000; a value that is not allowed, which is the
   default null; a run of another install id).  Then a cache read failing (WP_ERR_CACHE, the
   out-parameters untouched) and every allocation failing in turn.  The store has no arena of its
   own (NULL): the module may use only the arena it is given.  Row:
     ownrun LINES WANT       (LINES hex joined by ';' or "-"; WANT "null" or "run:HEXTASK:START") */
// covers: 2.4, 1.6
#include <inttypes.h>
#include <sqlite3.h>

#include "buf.h"
#include "cache.h"
#include "crc32.h"
#include "entries.h"
#include "line.h"
#include "ownrun.h"
#include "store.h"
#include "vec.h"

#define ID "0123456789abcdef"
#define MEMORY ":memory:"

static char *dup_text(const char *s)
{
    char *c = malloc(strlen(s) + 1);
    if (!c)
        vec_die("out of memory");
    strcpy(c, s);
    return c;
}

static uint8_t *unhex(const char *s, size_t *len)
{
    size_t n = strlen(s);
    *len = 0;
    if (strcmp(s, "-") == 0)
        n = 0;
    uint8_t *out = malloc(n / 2 + 1);
    if (!out || n % 2)
        vec_die("bad hex in vector");
    for (size_t k = 0; k < n / 2; k++) {
        int hi = vec_hexdigit(s[2 * k]), lo = vec_hexdigit(s[2 * k + 1]);
        if (hi < 0 || lo < 0)
            vec_die("bad hex in vector");
        out[k] = (uint8_t)(hi * 16 + lo);
    }
    *len = n / 2;
    return out;
}

static wp_cache *make_cache(const vec_file *v)
{
    wp_cache *cache = NULL;
    if (wp_cache_create(MEMORY, ID, NULL, &cache) != WP_ERR_OK || !cache)
        vec_die("cannot make the cache");
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    const char *lines = vec_str(v, 1);
    if (strcmp(lines, "-") != 0) {
        char *copy = dup_text(lines);
        for (char *p = copy; p;) {
            char *next = strchr(p, ';');
            if (next)
                *next++ = '\0';
            size_t len;
            uint8_t *line = unhex(p, &len);
            wp_edit edit;
            bool valid = false;
            wp_arena_reset(arena);
            if (wp_line_parse(line, len, arena, &valid, &edit) != WP_ERR_OK || !valid)
                vec_die("%s:%ld: a line of the row is not valid", v->path, v->number);
            if (wp_cache_begin(cache) != WP_ERR_OK || wp_entries_apply(cache, &edit) != WP_ERR_OK ||
                wp_cache_commit(cache) != WP_ERR_OK)
                vec_die("%s:%ld: cannot apply a line", v->path, v->number);
            free(line);
            p = next;
        }
        free(copy);
    }
    wp_arena_free(arena);
    return cache;
}

static wp_store make_store(wp_cache *cache)
{
    wp_store store;
    memset(&store, 0, sizeof store); /* store.arena is NULL: using it would crash */
    memcpy(store.install_id, ID, sizeof ID);
    store.cache = cache;
    store.cache_serial = 1;
    return store;
}

static const uint8_t *const SENT_TASK = (const uint8_t *)"sentinel";

typedef struct got {
    wp_err e;
    bool running;
    const uint8_t *task;
    size_t task_len;
    int64_t start;
} got;

static got call(wp_store *store, wp_arena *arena)
{
    got g = {WP_ERR_OK, true, SENT_TASK, 777, -7};
    g.e = wp_ownrun_get(store, arena, &g.running, &g.task, &g.task_len, &g.start);
    return g;
}

static bool untouched(const got *g)
{
    return g->running && g->task == SENT_TASK && g->task_len == 777 && g->start == -7;
}

static void check_got(const vec_file *v, const got *g, const char *want)
{
    if (strcmp(want, "null") == 0) {
        vec_check(g->e == WP_ERR_OK && !g->running, v, "2.4", "run is %d (error %d), want null",
                  g->running, (int)g->e);
        return;
    }
    char *copy = dup_text(want);
    char *colon = strchr(copy + 4, ':');
    if (strncmp(copy, "run:", 4) != 0 || !colon)
        vec_die("%s:%ld: bad WANT", v->path, v->number);
    *colon = '\0';
    size_t len;
    uint8_t *task = unhex(copy + 4, &len);
    long long start = strtoll(colon + 1, NULL, 10);
    vec_check(g->e == WP_ERR_OK && g->running, v, "2.4", "run is null (error %d), want %s",
              (int)g->e, want);
    if (g->e == WP_ERR_OK && g->running) {
        vec_check(g->task != NULL && g->task != SENT_TASK && g->task_len == len &&
                      (len == 0 || memcmp(g->task, task, len) == 0),
                  v, "2.4", "task has %zu bytes, want %zu bytes", g->task_len, len);
        vec_check((long long)g->start == start, v, "2.4", "start is %lld, want %lld",
                  (long long)g->start, start);
    }
    free(task);
    free(copy);
}

static void run_row(const vec_file *v, long row)
{
    wp_cache *cache = make_cache(v);
    wp_store store = make_store(cache);
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    got g = call(&store, arena);
    wp_cache_close(cache); /* the result must not point into the cache */
    store.cache = NULL;
    check_got(v, &g, vec_str(v, 2));

    /* Every allocation failing in turn: NO_MEMORY with the out-parameters untouched. */
    cache = make_cache(v);
    store = make_store(cache);
    for (long k = 0;; k++) {
        if (k > 400)
            vec_die("%s:%ld: still fails with allocation %ld failing", v->path, v->number, k);
        wp_arena *a = NULL;
        if (wp_arena_new(&a) != WP_ERR_OK)
            vec_die("out of memory");
        wp_buf_fail_after(k);
        got f = call(&store, a);
        wp_buf_fail_after(-1);
        if (f.e == WP_ERR_NO_MEMORY) {
            vec_check(untouched(&f), v, "CONV-4", "allocation %ld failing changed an out-parameter",
                      k);
            wp_arena_free(a);
            continue;
        }
        vec_check(f.e == WP_ERR_OK, v, "CONV-4", "allocation %ld failing: error %d", k, (int)f.e);
        check_got(v, &f, vec_str(v, 2));
        wp_arena_free(a);
        break;
    }

    /* A cache that cannot be read: WP_ERR_CACHE, nothing touched. */
    if (row % 5 == 0) {
        char *msg = NULL;
        if (sqlite3_exec(wp_cache_db(cache), "DROP TABLE entries", NULL, NULL, &msg) != SQLITE_OK)
            vec_die("cannot drop the entries: %s", msg ? msg : "?");
        wp_arena_reset(arena);
        got f = call(&store, arena);
        vec_check(f.e == WP_ERR_CACHE && untouched(&f), v, "1.9",
                  "a cache without its entries: error %d", (int)f.e);
    }
    wp_cache_close(cache);
    wp_arena_free(arena);
}

/* A task id of 60000 bytes does not fit in the block the effective value left in the arena, so the
   copy of the task asks the arena for a new block: with every allocation failing in turn the call
   is WP_ERR_NO_MEMORY with the out-parameters untouched, then it succeeds with the whole task. */
static void big_task(void)
{
    enum { TASK = 60000 };
    static char json[TASK + 200];
    static char line[TASK + 300];
    int n = snprintf(json, sizeof json,
                     "{\"l\":1,\"c\":1,\"d\":\"0123456789abcdef\",\"w\":[[\"r" ID
                     "\",\"run\",{\"task\":\"");
    memset(json + n, 'x', TASK);
    n += TASK;
    n += snprintf(json + n, sizeof json - (size_t)n, "\",\"start\":5}]]}");
    uint32_t crc = wp_crc32((const uint8_t *)json, (size_t)n);
    int m = snprintf(line, sizeof line, "%08" PRIx32 " %s\n", crc, json);
    wp_cache *cache = NULL;
    if (wp_cache_create(MEMORY, ID, NULL, &cache) != WP_ERR_OK || !cache)
        vec_die("cannot make the cache");
    wp_arena *la = NULL;
    wp_edit edit;
    bool valid = false;
    if (wp_arena_new(&la) != WP_ERR_OK)
        vec_die("out of memory");
    if (wp_line_parse((const uint8_t *)line, (size_t)m, la, &valid, &edit) != WP_ERR_OK || !valid)
        vec_die("the big line is not valid");
    if (wp_cache_begin(cache) != WP_ERR_OK || wp_entries_apply(cache, &edit) != WP_ERR_OK ||
        wp_cache_commit(cache) != WP_ERR_OK)
        vec_die("cannot apply the big line");
    wp_arena_free(la);
    wp_store store = make_store(cache);
    int failed = 0;
    for (long k = 0;; k++) {
        if (k > 400)
            vec_die("the big task still fails with allocation %ld failing", k);
        wp_arena *a = NULL;
        if (wp_arena_new(&a) != WP_ERR_OK)
            vec_die("out of memory");
        wp_buf_fail_after(k);
        got f = call(&store, a);
        wp_buf_fail_after(-1);
        if (f.e == WP_ERR_NO_MEMORY) {
            vec_check(untouched(&f), NULL, "CONV-4", "allocation %ld failing changed an output", k);
            failed++;
            wp_arena_free(a);
            continue;
        }
        vec_check(f.e == WP_ERR_OK && f.running && f.task_len == TASK && f.start == 5 &&
                      f.task[0] == 'x' && f.task[TASK - 1] == 'x',
                  NULL, "2.4", "the big run: error %d, %zu bytes", (int)f.e, f.task_len);
        wp_arena_free(a);
        break;
    }
    vec_check(failed > 2, NULL, "CONV-4", "only %d allocations failed", failed);
    /* No cache at all: WP_ERR_CACHE, nothing touched. */
    wp_store none = make_store(NULL);
    wp_arena *a = NULL;
    if (wp_arena_new(&a) != WP_ERR_OK)
        vec_die("out of memory");
    got f = call(&none, a);
    vec_check(f.e == WP_ERR_CACHE && untouched(&f), NULL, "1.9", "no cache: error %d", (int)f.e);
    wp_arena_free(a);
    wp_cache_close(cache);
}

int main(int argc, char **argv)
{
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "ownrun.tsv"));
    long rows = 0;
    while (vec_next(&v)) {
        if (strcmp(vec_str(&v, 0), "ownrun") != 0)
            vec_die("%s:%ld: unknown row kind %s", v.path, v.number, vec_str(&v, 0));
        run_row(&v, ++rows);
    }
    vec_check(rows > 200, NULL, "2.4", "%ld rows", rows);
    big_task();
    return vec_done("ownrun");
}
