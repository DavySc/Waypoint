/* Checks of WO-3.05 (core/src/items.h) against harness/vectors items.tsv: a cache made with
   wp_cache_create in a temp file and filled through wp_entries_apply with the lines of a row;
   after wp_items_get every task and step record, the visible flags, the step counts of 4.3 and
   the budget are what the reference's Install.value, visible and step_visible give.  Then one
   more line is applied and the snapshot must reload to the reference's state with that line.
   Reuse: with wp_buf_fail_after(0) a second get with nothing changed succeeds and keeps the
   records; every allocation failing in turn leaves the snapshot empty and not loaded, and the
   next call loads.  A row is
     bump LINE
     items LINES EXTRA TASKS_A STEPS_A BUDGET_A TASKS_B STEPS_B BUDGET_B
   (lines as hex joined by ';'; a task "id:title:created:icon:prio:place:len:done:kept:deleted:
   visible:steps_visible:steps_done", a step "id:task:title:pos:done:deleted:visible:task_index",
   texts as hex with "-" for none). */
// covers: 1.6, 2.1, 2.2, 2.5, 2.6
#include <inttypes.h>
#include <sqlite3.h>

#include "buf.h"
#include "cache.h"
#include "crc32.h"
#include "entries.h"
#include "items.h"
#include "line.h"
#include "store.h"
#include "values.h"
#include "vec.h"

#define ID "0123456789abcdef"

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

static char *dup_text(const char *s)
{
    char *c = malloc(strlen(s) + 1);
    if (!c)
        vec_die("out of memory");
    strcpy(c, s);
    return c;
}

/* Split `s` at `sep` in place into at most `max` parts; returns the count. */
static int split(char *s, char sep, char **part, int max)
{
    int n = 0;
    for (;;) {
        if (n == max)
            vec_die("too many parts");
        part[n++] = s;
        char *p = strchr(s, sep);
        if (!p)
            return n;
        *p = '\0';
        s = p + 1;
    }
}

static bool text_is(const uint8_t *got, size_t got_len, const char *hex)
{
    size_t len;
    uint8_t *want = unhex(hex, &len);
    bool same = got != NULL && got_len == len && (len == 0 || memcmp(got, want, len) == 0);
    free(want);
    return same;
}

static long long to_long(const char *s)
{
    return strtoll(s, NULL, 10);
}

static void check_task(const vec_file *v, const char *what, const wp_task_rec *t, const char *rec)
{
    char *copy = dup_text(rec), *f[16];
    if (split(copy, ':', f, 16) != 13)
        vec_die("%s:%ld: bad task record", v->path, v->number);
    vec_check(strcmp(t->id.text, f[0]) == 0, v, "2.6", "%s: task id %s, want %s", what, t->id.text,
              f[0]);
    vec_check(text_is(t->title, t->title_len, f[1]), v, "2.1", "%s %s: title (%zu bytes)", what,
              f[0], t->title_len);
    vec_check(t->created == to_long(f[2]), v, "2.1", "%s %s: created %lld", what, f[0],
              (long long)t->created);
    vec_check(t->icon && strcmp(t->icon, wp_values_icon_name((int)to_long(f[3]))) == 0, v, "2.1",
              "%s %s: icon", what, f[0]);
    vec_check(t->prio == to_long(f[4]), v, "2.1", "%s %s: prio %d", what, f[0], t->prio);
    if (strcmp(f[5], "-") == 0) {
        vec_check(!t->place.on_day && t->place.part == 0 && t->place.start == -1 &&
                      t->place.at == 0,
                  v, "2.1", "%s %s: place is not null", what, f[0]);
    } else {
        char day[11];
        int part = -9, start = -9;
        long long at = -9;
        if (sscanf(f[5], "%10[^/]/%d/%d/%lld", day, &part, &start, &at) != 4)
            vec_die("%s:%ld: bad place", v->path, v->number);
        char got[11] = "";
        if (t->place.on_day)
            wp_day_format(t->place.day, got);
        vec_check(t->place.on_day && strcmp(got, day) == 0 && t->place.part == part &&
                      t->place.start == start && t->place.at == at,
                  v, "2.1", "%s %s: place %s part %d start %d at %lld, want %s", what, f[0], got,
                  t->place.part, t->place.start, (long long)t->place.at, f[5]);
    }
    vec_check(t->len == to_long(f[6]), v, "2.1", "%s %s: len %d", what, f[0], t->len);
    if (strcmp(f[7], "-") == 0)
        vec_check(!t->done, v, "2.1", "%s %s: done", what, f[0]);
    else
        vec_check(t->done && t->done_at == to_long(f[7]), v, "2.1", "%s %s: done at %lld", what,
                  f[0], (long long)t->done_at);
    vec_check(t->kept == to_long(f[8]), v, "2.1", "%s %s: kept %d", what, f[0], t->kept);
    vec_check(t->deleted == (to_long(f[9]) != 0), v, "2.1", "%s %s: deleted", what, f[0]);
    vec_check(t->visible == (to_long(f[10]) != 0), v, "2.6", "%s %s: visible %d", what, f[0],
              t->visible);
    vec_check((long long)t->steps_visible == to_long(f[11]), v, "4.3", "%s %s: steps_visible %zu",
              what, f[0], t->steps_visible);
    vec_check((long long)t->steps_done == to_long(f[12]), v, "4.3", "%s %s: steps_done %zu", what,
              f[0], t->steps_done);
    free(copy);
}

static void check_step(const vec_file *v, const char *what, const wp_step_rec *s, const char *rec)
{
    char *copy = dup_text(rec), *f[16];
    if (split(copy, ':', f, 16) != 8)
        vec_die("%s:%ld: bad step record", v->path, v->number);
    vec_check(strcmp(s->id.text, f[0]) == 0, v, "2.6", "%s: step id %s, want %s", what, s->id.text,
              f[0]);
    vec_check(text_is(s->task, s->task_len, f[1]), v, "2.2", "%s %s: task (%zu bytes)", what, f[0],
              s->task_len);
    vec_check(text_is(s->title, s->title_len, f[2]), v, "2.2", "%s %s: title (%zu bytes)", what,
              f[0], s->title_len);
    vec_check(s->pos == to_long(f[3]), v, "2.2", "%s %s: pos %lld", what, f[0], (long long)s->pos);
    vec_check(s->done == (to_long(f[4]) != 0), v, "2.2", "%s %s: done", what, f[0]);
    vec_check(s->deleted == (to_long(f[5]) != 0), v, "2.2", "%s %s: deleted", what, f[0]);
    vec_check(s->visible == (to_long(f[6]) != 0), v, "2.6", "%s %s: visible %d", what, f[0],
              s->visible);
    size_t want = strcmp(f[7], "-") == 0 ? SIZE_MAX : (size_t)to_long(f[7]);
    vec_check(s->task_index == want, v, "2.6", "%s %s: task_index %zu, want %s", what, f[0],
              s->task_index, f[7]);
    free(copy);
}

static size_t count_records(const char *list)
{
    if (strcmp(list, "-") == 0)
        return 0;
    size_t n = 1;
    for (const char *p = list; *p; p++)
        n += *p == ';';
    return n;
}

/* The whole snapshot against TASKS STEPS BUDGET at field `at` of the row. */
static void check_items(const vec_file *v, const char *what, const wp_items *it, int at)
{
    const char *tasks = vec_str(v, at), *steps = vec_str(v, at + 1);
    size_t nt = count_records(tasks), ns = count_records(steps);
    vec_check(it->task_count == nt && it->step_count == ns, v, "2.1",
              "%s: %zu tasks and %zu steps, want %zu and %zu", what, it->task_count, it->step_count,
              nt, ns);
    if (it->task_count != nt || it->step_count != ns)
        return;
    char *copy = dup_text(tasks);
    char *p = copy;
    for (size_t i = 0; i < nt; i++) {
        char *next = strchr(p, ';');
        if (next)
            *next++ = '\0';
        check_task(v, what, &it->tasks[i], p);
        /* wp_items_task finds by the id's bytes and length (binary search). */
        const wp_task_rec *t = &it->tasks[i];
        vec_check(wp_items_task(it, (const uint8_t *)t->id.text, 17) == i, v, "2.6",
                  "%s: wp_items_task of %s", what, t->id.text);
        vec_check(wp_items_task(it, (const uint8_t *)t->id.text, 16) == SIZE_MAX, v, "2.6",
                  "%s: wp_items_task of a prefix of %s", what, t->id.text);
        uint8_t longer[18];
        memcpy(longer, t->id.text, 17);
        longer[17] = 0;
        vec_check(wp_items_task(it, longer, 18) == SIZE_MAX, v, "2.6",
                  "%s: wp_items_task of %s plus a NUL", what, t->id.text);
        p = next;
    }
    free(copy);
    copy = dup_text(steps);
    p = copy;
    for (size_t i = 0; i < ns; i++) {
        char *next = strchr(p, ';');
        if (next)
            *next++ = '\0';
        check_step(v, what, &it->steps[i], p);
        const wp_step_rec *s = &it->steps[i];
        vec_check(wp_items_step(it, (const uint8_t *)s->id.text, 17) == i, v, "2.6",
                  "%s: wp_items_step of %s", what, s->id.text);
        vec_check(wp_items_task(it, (const uint8_t *)s->id.text, 17) == SIZE_MAX, v, "2.6",
                  "%s: a step id found among the tasks", what);
        p = next;
    }
    free(copy);
    vec_check(wp_items_task(it, (const uint8_t *)"settings", 8) == SIZE_MAX, v, "2.6",
              "%s: settings is not a task", what);
    copy = dup_text(vec_str(v, at + 2));
    char *b[8];
    if (split(copy, ',', b, 8) != 7)
        vec_die("%s:%ld: bad budget", v->path, v->number);
    for (int i = 0; i < 7; i++)
        vec_check(it->budget[i] == to_long(b[i]), v, "2.5", "%s: budget[%d] is %d, want %s", what,
                  i, it->budget[i], b[i]);
    free(copy);
}

static void check_empty(const vec_file *v, const char *what, const wp_items *it)
{
    bool budget = true;
    for (int i = 0; i < 7; i++)
        budget = budget && it->budget[i] == 480;
    vec_check(it->task_count == 0 && it->step_count == 0 && budget && !it->loaded, v, "1.6",
              "%s: not empty after an error (%zu tasks, %zu steps, loaded %d)", what,
              it->task_count, it->step_count, it->loaded);
}

/* ---- the cache ---------------------------------------------------------------------- */

static const char *db_path;
static uint8_t *bump_line;
static size_t bump_len;

static void apply_hex(wp_cache *cache, const uint8_t *line, size_t len, wp_arena *arena,
                      const vec_file *v)
{
    wp_edit edit;
    bool valid = false;
    wp_arena_reset(arena);
    if (wp_line_parse(line, len, arena, &valid, &edit) != WP_ERR_OK || !valid)
        vec_die("%s:%ld: a line of the row is not valid", v->path, v->number);
    if (wp_cache_begin(cache) != WP_ERR_OK || wp_entries_apply(cache, &edit) != WP_ERR_OK ||
        wp_cache_commit(cache) != WP_ERR_OK)
        vec_die("%s:%ld: cannot apply a line", v->path, v->number);
}

static void apply_text(wp_cache *cache, const char *hexes, wp_arena *arena, const vec_file *v)
{
    if (strcmp(hexes, "-") == 0)
        return;
    char *copy = dup_text(hexes);
    for (char *p = copy; p;) {
        char *next = strchr(p, ';');
        if (next)
            *next++ = '\0';
        size_t len;
        uint8_t *line = unhex(p, &len);
        apply_hex(cache, line, len, arena, v);
        free(line);
        p = next;
    }
    free(copy);
}

static wp_cache *make_cache(void)
{
    remove(db_path);
    wp_cache *c = NULL;
    if (wp_cache_create(db_path, ID, NULL, &c) != WP_ERR_OK || !c)
        vec_die("cannot make the cache at %s", db_path);
    return c;
}

static void run_row(const vec_file *v, long number, wp_arena *arena)
{
    wp_store store;
    memset(&store, 0, sizeof store);
    wp_cache *cache = make_cache();
    store.cache = cache;
    store.cache_serial = 1;
    char *base = dup_text(vec_str(v, 1));
    apply_text(cache, base, arena, v);

    wp_items items;
    wp_items_init(&items);
    vec_check(!items.loaded && items.task_count == 0 && items.step_count == 0, v, "1.6",
              "init: not empty");
    wp_err e = wp_items_get(&items, &store);
    vec_check(e == WP_ERR_OK, v, "1.6", "get gave %d", (int)e);
    check_items(v, "load", &items, 3);

    /* Reuse: nothing changed, no allocation, the same records. */
    const wp_task_rec *tasks = items.tasks;
    const wp_step_rec *steps = items.steps;
    wp_buf_fail_after(0);
    e = wp_items_get(&items, &store);
    wp_buf_fail_after(-1);
    vec_check(e == WP_ERR_OK && items.tasks == tasks && items.steps == steps, v, "1.6",
              "an unchanged cache was reloaded or the get allocated (error %d)", (int)e);
    check_items(v, "reuse", &items, 3);

    /* After one more applied line it reloads. */
    size_t len;
    uint8_t *extra = unhex(vec_str(v, 2), &len);
    apply_hex(cache, extra, len, arena, v);
    free(extra);
    e = wp_items_get(&items, &store);
    vec_check(e == WP_ERR_OK, v, "1.6", "get after a line gave %d", (int)e);
    check_items(v, "reload", &items, 6);

    /* Every allocation failing in turn (one row in four, for the time it takes). */
    if (number % 4 == 0 && bump_line) {
        for (long n = 0;; n++) {
            if (n > 400)
                vec_die("%s:%ld: get still fails with allocation %ld failing", v->path, v->number,
                        n);
            apply_hex(cache, bump_line, bump_len, arena, v); /* the token changes */
            wp_buf_fail_after(n);
            e = wp_items_get(&items, &store);
            wp_buf_fail_after(-1);
            if (e == WP_ERR_NO_MEMORY) {
                check_empty(v, "no memory", &items);
                e = wp_items_get(&items, &store);
                vec_check(e == WP_ERR_OK, v, "1.6", "the call after NO_MEMORY gave %d", (int)e);
                check_items(v, "after NO_MEMORY", &items, 6);
                continue;
            }
            vec_check(e == WP_ERR_OK, v, "1.6", "allocation %ld failing: error %d", n, (int)e);
            check_items(v, "allocation sweep", &items, 6);
            break;
        }
        /* A first load that runs out of memory. */
        wp_items fresh;
        wp_items_init(&fresh);
        for (long n = 0;; n++) {
            if (n > 400)
                vec_die("%s:%ld: first get still fails with allocation %ld failing", v->path,
                        v->number, n);
            wp_buf_fail_after(n);
            e = wp_items_get(&fresh, &store);
            wp_buf_fail_after(-1);
            if (e == WP_ERR_NO_MEMORY) {
                check_empty(v, "first load, no memory", &fresh);
                continue;
            }
            vec_check(e == WP_ERR_OK, v, "1.6", "first get, allocation %ld failing: error %d", n,
                      (int)e);
            check_items(v, "first load sweep", &fresh, 6);
            break;
        }
        wp_items_free(&fresh);
    }

    wp_items_free(&items);
    wp_cache_close(cache);
    free(base);
}

/* ---- Direct checks ---------------------------------------------------------------------------- */

/* A valid line (1.3) of writes: [item, field, JSON value] triples; the text may be long. */
static void apply_writes(wp_cache *cache, int64_t l, const char *writes)
{
    size_t cap = strlen(writes) + 200;
    char *json = malloc(cap);
    uint8_t *line = malloc(cap + 20);
    if (!json || !line)
        vec_die("out of memory");
    int n = snprintf(json, cap, "{\"l\":%" PRId64 ",\"c\":0,\"d\":\"00000000000000bb\",\"w\":[%s]}",
                     l, writes);
    uint32_t crc = wp_crc32((const uint8_t *)json, (size_t)n);
    int m = snprintf((char *)line, cap + 20, "%08" PRIx32 " %s\n", crc, json);
    wp_arena *arena = NULL;
    wp_edit edit;
    bool valid = false;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    if (wp_line_parse(line, (size_t)m, arena, &valid, &edit) != WP_ERR_OK || !valid)
        vec_die("a line of the direct checks is not valid");
    if (wp_cache_begin(cache) != WP_ERR_OK || wp_entries_apply(cache, &edit) != WP_ERR_OK ||
        wp_cache_commit(cache) != WP_ERR_OK)
        vec_die("cannot apply a line of the direct checks");
    wp_arena_free(arena);
    free(line);
    free(json);
}

static void put_raw(wp_cache *cache, const char *item, const char *field, const char *value_hex)
{
    char hi[64], hf[64], sql[512];
    size_t n = 0;
    for (const char *p = item; *p; p++)
        n += (size_t)snprintf(hi + n, sizeof hi - n, "%02x", (unsigned)(uint8_t)*p);
    n = 0;
    for (const char *p = field; *p; p++)
        n += (size_t)snprintf(hf + n, sizeof hf - n, "%02x", (unsigned)(uint8_t)*p);
    snprintf(sql, sizeof sql,
             "INSERT INTO entries VALUES(X'%s', X'%s', 1, 1, '0123456789abcdef', X'%s')", hi, hf,
             value_hex);
    char *msg = NULL;
    if (sqlite3_exec(wp_cache_db(cache), sql, NULL, NULL, &msg) != SQLITE_OK)
        vec_die("cannot store a raw value: %s", msg ? msg : "?");
}

/* A stored value that is not JSON text, or has no bytes at all, is a cache altered outside the core
   (1.9): the get is WP_ERR_CACHE, in any kind of item, with an empty snapshot (the caller remakes
   the cache from the logs).  A stored value that is JSON but not allowed (1.6) is not that: the
   field has its default. */
static void test_unreadable_values(void)
{
    static const struct {
        const char *item, *field, *hex;
    } bad[] = {
        {"t0000000000000001", "len", "7b"},     {"t0000000000000001", "kept", ""},
        {"s0000000000000001", "title", "22"},   {"settings", "budget", "5b"},
        {"g0000000000000001", "seg", "7b7b7d"},
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        wp_cache *cache = make_cache();
        wp_store store;
        memset(&store, 0, sizeof store);
        store.cache = cache;
        store.cache_serial = 1;
        apply_writes(cache, 5,
                     "[\"t0000000000000001\",\"title\",\"A\"],[\"t0000000000000001\",\"prio\",2],"
                     "[\"s0000000000000001\",\"task\",\"t0000000000000001\"]");
        put_raw(cache, bad[i].item, bad[i].field, bad[i].hex);
        wp_items items;
        wp_items_init(&items);
        wp_err e = wp_items_get(&items, &store);
        vec_check(e == WP_ERR_CACHE && items.task_count == 0 && items.step_count == 0 &&
                      !items.loaded,
                  NULL, "1.9", "%s %s not JSON text: error %d, %zu tasks", bad[i].item,
                  bad[i].field, (int)e, items.task_count);
        wp_items_free(&items);
        wp_cache_close(cache);
    }
    /* JSON, but not allowed for the field (1.6): the default. */
    wp_cache *cache = make_cache();
    wp_store store;
    memset(&store, 0, sizeof store);
    store.cache = cache;
    store.cache_serial = 1;
    apply_writes(cache, 5, "[\"t0000000000000001\",\"title\",\"A\"]");
    put_raw(cache, "t0000000000000001", "len", "2222"); /* the string "" */
    wp_items items;
    wp_items_init(&items);
    wp_err e = wp_items_get(&items, &store);
    vec_check(e == WP_ERR_OK && items.task_count == 1 && items.tasks[0].len == 0, NULL, "1.6",
              "a value that is not allowed: error %d", (int)e);
    wp_items_free(&items);
    wp_cache_close(cache);
}

/* The snapshot's arena with less room than the load needs, the room moved by a long title: each
   allocation of the load (an entry, its three copies, the sorted array, the three record arrays,
   a title, the measured intervals, a key) in turn is the one that fails, and the get is
   WP_ERR_NO_MEMORY with an empty, not loaded snapshot, or the same snapshot as without failing. */
static void sweep_pad(wp_cache *cache, wp_store *store, long pad, const wp_items *want)
{
    char *writes = malloc((size_t)pad + 200);
    if (!writes)
        vec_die("out of memory");
    int n = snprintf(writes, (size_t)pad + 200, "[\"s0000000000000009\",\"task\",\"");
    memset(writes + n, 'p', (size_t)pad);
    n += (int)pad;
    snprintf(writes + n, 200, "\"]");
    apply_writes(cache, 100 + pad, writes);
    free(writes);
    for (long k = 0; k < 40; k++) {
        wp_items items;
        wp_items_init(&items);
        wp_buf_fail_after(k);
        wp_err e = wp_items_get(&items, store);
        wp_buf_fail_after(-1);
        if (e == WP_ERR_NO_MEMORY) {
            vec_check(!items.loaded && items.task_count == 0 && items.step_count == 0, NULL, "1.6",
                      "pad %ld, allocation %ld failing: the snapshot is not empty", pad, k);
        } else {
            vec_check(e == WP_ERR_OK && items.task_count == want->task_count &&
                          items.step_count == want->step_count + 1 &&
                          items.steps[1].task_len == (size_t)pad && items.tasks[1].title_len == 1 &&
                          items.tasks[2].title_len == 1 &&
                          items.tasks[1].measured == want->tasks[1].measured &&
                          items.tasks[1].measured > 0 &&
                          items.tasks[2].key_len == want->tasks[2].key_len &&
                          items.steps[0].visible,
                      NULL, "1.6", "pad %ld, allocation %ld failing: error %d, wrong snapshot", pad,
                      k, (int)e);
        }
        wp_items_free(&items);
        if (e == WP_ERR_OK)
            break;
    }
}

static void test_arena_room(void)
{
    wp_cache *cache = make_cache();
    wp_store store;
    memset(&store, 0, sizeof store);
    store.cache = cache;
    store.cache_serial = 1;
    apply_writes(
        cache, 5,
        "[\"t0000000000000001\",\"title\",\"pad\"],[\"t0000000000000002\",\"title\",\"A\"],"
        "[\"t0000000000000003\",\"title\",\"B\"],"
        "[\"s0000000000000001\",\"task\",\"t0000000000000002\"],"
        "[\"s0000000000000001\",\"title\",\"x\"],"
        "[\"g0000000000000001\",\"seg\",{\"task\":\"t0000000000000002\",\"by\":"
        "\"0123456789abcdef\",\"start\":60000,\"end\":120000}]");
    wp_items want;
    wp_items_init(&want);
    if (wp_items_get(&want, &store) != WP_ERR_OK || want.task_count != 3)
        vec_die("the direct snapshot did not load");
    for (long pad = 30000; pad <= 33200; pad += 4)
        sweep_pad(cache, &store, pad, &want);
    for (long pad = 62500; pad <= 65300; pad += 4)
        sweep_pad(cache, &store, pad, &want);
    wp_items_free(&want);
    wp_cache_close(cache);
}

int main(int argc, char **argv)
{
    static char path[4096];
    const char *dir = vec_path(argc, argv, "");
    snprintf(path, sizeof path, "%sitems_test.db", dir);
    db_path = path;
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "items.tsv"));
    long rows = 0;
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        if (strcmp(kind, "bump") == 0) {
            bump_line = unhex(vec_str(&v, 1), &bump_len);
        } else if (strcmp(kind, "items") == 0) {
            run_row(&v, ++rows, arena);
        } else {
            vec_die("%s:%ld: unknown row kind %s", v.path, v.number, kind);
        }
    }
    test_unreadable_values();
    test_arena_room();
    free(bump_line);
    wp_arena_free(arena);
    remove(db_path);
    vec_check(rows > 250, NULL, "2.6", "%ld rows", rows);
    return vec_done("items");
}
