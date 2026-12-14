/* Checks of the items snapshot kept up to date by change (core/src/items.c, docs/PERF.md):
   after any run of edits, wp_items_get on a snapshot that was loaded before (and so patched
   from the cache's change journal, or loaded again when the journal cannot say) gives exactly
   what a first wp_items_get on a fresh wp_items gives: every task and step record, the keys
   (8.1), measured minutes (6.4), sample lists (8.2), key ranks, budget (2.5), order and the
   greatest end of the own segments (E of 6.1).
   The edits are random (seeded, so a failure repeats): tasks, steps and segments created,
   changed and deleted, by two devices so that some writes lose (1.12), some values not
   allowed (1.6), runs of many edits that overflow the journal or reread more items than the
   snapshot has, a transaction rolled back, and every allocation failing in turn.  Repeating
   tasks (2.7): rules set, changed and stopped, edits of occurrences (their `occ`, ticks,
   moves, segments), `occ` entries that name another item, and a window of days that changes
   between gets (the occurrences with no entry, worked out again without reading the cache). */
// covers: 1.6, 1.12, 2.6, 2.7, 6.1, 6.4, 8.1, 8.2
#include <inttypes.h>
#include <sqlite3.h>

#include "buf.h"
#include "cache.h"
#include "crc32.h"
#include "entries.h"
#include "items.h"
#include "line.h"
#include "repeat.h"
#include "store.h"
#include "vec.h"

#define ID "0123456789abcdef"

static uint64_t seed = 0x9e3779b97f4a7c15u;

static uint64_t rnd(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 7;
    seed ^= seed << 17;
    return seed;
}

static int pick(int n)
{
    return (int)(rnd() % (uint64_t)n);
}

/* ---- lines ---------------------------------------------------------------------------- */

typedef struct text {
    char s[4096];
    size_t n;
} text;

static void put(text *t, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(t->s + t->n, sizeof t->s - t->n, fmt, ap);
    va_end(ap);
    if (k < 0 || (size_t)k >= sizeof t->s - t->n)
        vec_die("a line is too long");
    t->n += (size_t)k;
}

static int64_t clock_l = 1765000000000;

static const char *const words[] = {"Walk", "walk ", "Read", "Call mum", "  call   MUM", "Tidy"};
static const char *const icons[] = {"\"book\"", "\"leaf\"", "null", "\"nope\""};

/* The ids: a small pool, so that edits often meet the same item. */
static void task_id(char out[18], int k)
{
    snprintf(out, 18, "t%016x", (unsigned)k * 7919u);
}
static void step_id(char out[18], int k)
{
    snprintf(out, 18, "s%016x", (unsigned)k * 104729u);
}
static void seg_id(char out[18], int k)
{
    snprintf(out, 18, "g%016x", (unsigned)k * 1299709u);
}

/* A day of December 2026 (the days of the places and of the windows). */
static wp_date december(int day)
{
    return wp_day_today(2026, 12, day);
}

/* occ(S, R) of 2.7 for task `t` and December `day`. */
static void occ_id(char out[18], const char *t, int day)
{
    wp_id series, id;
    memcpy(series.text, t, 18);
    wp_repeat_occ_id(&series, december(day), &id);
    memcpy(out, id.text, 18);
}

static const char *const everies[] = {"\"day\"", "\"weekday\"", "\"week\"", "\"month\"",
                                      "\"year\""};

/* One write to an occurrence (2.7): of task `t` on a December day, mostly its own. */
static void write_occurrence(text *w, const char *t, const char *s, const char *g, int64_t ms)
{
    int day = 1 + pick(28);
    char o[18];
    occ_id(o, t, day);
    switch (pick(9)) {
    case 0:
    case 1:
        /* Its `occ`: its own (S, R), now and then another day's (not itself). */
        put(w, "[\"%s\",\"occ\",{\"task\":\"%s\",\"day\":\"2026-12-%02d\"}]", o, t,
            pick(5) ? day : 1 + pick(28));
        break;
    case 2:
        put(w, "[\"%s\",\"done\",%" PRId64 "]", o, ms);
        break;
    case 3:
        put(w, "[\"%s\",\"%s\",%s]", o, s, pick(3) ? "true" : "false");
        break;
    case 4:
        put(w,
            "[\"%s\",\"place\",{\"day\":\"2026-12-%02d\",\"part\":%d,\"start\":null,\"at\":%" PRId64
            "}]",
            o, 1 + pick(28), pick(4), ms);
        break;
    case 5:
        put(w, "[\"%s\",\"deleted\",%s]", o, pick(4) ? "false" : "true");
        break;
    case 6:
        put(w, "[\"%s\",\"title\",\"%s\"]", o, words[pick(6)]); /* kept, never used */
        break;
    case 7: {
        int64_t start = ms - pick(100) * 60000;
        put(w,
            "[\"%s\",\"seg\",{\"task\":\"%s\",\"by\":\"%s\",\"start\":%" PRId64 ",\"end\":%" PRId64
            "}]",
            g, o, ID, start, start + (1 + pick(90)) * 60000);
        break;
    }
    default:
        put(w, "[\"%s\",\"pos\",%d]", o, pick(9));
        break;
    }
}

/* One write [item, field, value] of a random kind. */
static void write_one(text *w, int tasks, int steps, int segs)
{
    char t[18], s[18], g[18];
    task_id(t, pick(tasks));
    step_id(s, pick(steps));
    seg_id(g, pick(segs));
    int64_t ms = clock_l - pick(400) * 86400000LL;
    switch (pick(26)) {
    case 0:
        put(w, "[\"%s\",\"created\",%" PRId64 "]", t, ms);
        break;
    case 1:
    case 2:
        put(w, "[\"%s\",\"title\",\"%s\"]", t, words[pick(6)]);
        break;
    case 3:
        put(w,
            "[\"%s\",\"place\",{\"day\":\"2026-12-%02d\",\"part\":%d,\"start\":null,\"at\":%" PRId64
            "}]",
            t, 1 + pick(28), pick(4), ms);
        break;
    case 4:
        put(w, "[\"%s\",\"len\",%d]", t, pick(3) ? 5 * pick(30) : 99999);
        break;
    case 5:
    case 6:
        if (pick(4))
            put(w, "[\"%s\",\"done\",%" PRId64 "]", t, ms);
        else
            put(w, "[\"%s\",\"done\",null]", t);
        break;
    case 7:
        put(w, "[\"%s\",\"deleted\",%s]", t, pick(4) ? "false" : "true");
        break;
    case 8:
        put(w, "[\"%s\",\"icon\",%s]", t, icons[pick(4)]);
        break;
    case 9:
        put(w, "[\"%s\",\"prio\",%d]", t, pick(5));
        break;
    case 10:
        put(w, "[\"%s\",\"task\",\"%s\"]", s, pick(8) ? t : "nothing");
        break;
    case 11:
        put(w, "[\"%s\",\"title\",\"%s\"]", s, words[pick(6)]);
        break;
    case 12:
        put(w, "[\"%s\",\"pos\",%d]", s, pick(9));
        break;
    case 13:
        put(w, "[\"%s\",\"done\",%s]", s, pick(2) ? "true" : "false");
        break;
    case 14:
        put(w, "[\"%s\",\"deleted\",%s]", s, pick(5) ? "false" : "true");
        break;
    case 15:
    case 16:
    case 17:
        if (pick(6)) {
            int64_t start = ms - pick(100) * 60000;
            put(w,
                "[\"%s\",\"seg\",{\"task\":\"%s\",\"by\":\"%s\",\"start\":%" PRId64
                ",\"end\":%" PRId64 "}]",
                g, pick(10) ? t : "x", pick(2) ? ID : "fedcba9876543210", start,
                start + (1 + pick(90)) * 60000);
        } else {
            put(w, "[\"%s\",\"seg\",null]", g);
        }
        break;
    case 18:
        put(w, "[\"settings\",\"budget\",[%d,480,480,480,480,480,%d]]", 60 * pick(9), 30 * pick(9));
        break;
    case 20:
    case 21:
        /* 2.7: a rule, an end, none, or one not allowed ("year"). */
        if (pick(5) == 0)
            put(w, "[\"%s\",\"repeat\",null]", t);
        else if (pick(3))
            put(w, "[\"%s\",\"repeat\",{\"every\":%s,\"until\":null}]", t, everies[pick(5)]);
        else
            put(w, "[\"%s\",\"repeat\",{\"every\":%s,\"until\":\"2026-12-%02d\"}]", t,
                everies[pick(4)], 1 + pick(28));
        break;
    case 22:
    case 23:
    case 24:
        write_occurrence(w, t, s, g, ms);
        break;
    case 25:
        /* A plain task's `place` back to the To-do list (a series without a day, D-R-15). */
        put(w, "[\"%s\",\"place\",null]", t);
        break;
    default:
        put(w, "[\"r%s\",\"run\",null]", ID); /* not a kind the snapshot keeps */
        break;
    }
}

/* A whole line (1.3) of one edit with 1..4 writes, its stamp from device `d`. */
static void make_line(text *out, int tasks, int steps, int segs, bool old)
{
    text j = {.n = 0};
    clock_l += 1 + pick(5);
    put(&j, "{\"l\":%" PRId64 ",\"c\":0,\"d\":\"%s\",\"w\":[", old ? clock_l - 500000 : clock_l,
        pick(2) ? ID : "fedcba9876543210");
    /* An item and field at most once per line (1.3). */
    char seen[4][48];
    for (int k = 0, n = 1 + pick(4); k < n; k++) {
        text w;
        bool again;
        do {
            w.n = 0;
            write_one(&w, tasks, steps, segs);
            const char *end = strchr(strchr(w.s + 2, '"') + 3, '"');
            again = false;
            for (int m = 0; m < k; m++)
                again = again || strncmp(seen[m], w.s, (size_t)(end - w.s)) == 0;
            snprintf(seen[k], sizeof seen[k], "%.*s", (int)(end - w.s), w.s);
        } while (again);
        put(&j, "%s%s", k ? "," : "", w.s);
    }
    put(&j, "]}");
    out->n = 0;
    put(out, "%08" PRIx32 " %.*s\n", wp_crc32((const uint8_t *)j.s, j.n), (int)j.n, j.s);
}

static void apply_line(wp_cache *cache, const text *line, wp_arena *arena, bool commit)
{
    wp_edit edit;
    bool valid = false;
    wp_arena_reset(arena);
    if (wp_line_parse((const uint8_t *)line->s, line->n, arena, &valid, &edit) != WP_ERR_OK ||
        !valid)
        vec_die("a made line is not valid: %.*s", (int)line->n, line->s);
    if (wp_cache_begin(cache) != WP_ERR_OK || wp_entries_apply(cache, &edit) != WP_ERR_OK)
        vec_die("cannot apply a line");
    if (commit) {
        if (wp_cache_commit(cache) != WP_ERR_OK)
            vec_die("cannot commit a line");
    } else {
        wp_cache_rollback(cache);
    }
}

/* ---- the comparison ------------------------------------------------------------------- */

static bool same_bytes(const uint8_t *a, size_t an, const uint8_t *b, size_t bn)
{
    return an == bn && (an == 0 || memcmp(a, b, an) == 0);
}

static bool same_place(const wp_place *a, const wp_place *b)
{
    return a->on_day == b->on_day && memcmp(&a->day, &b->day, sizeof a->day) == 0 &&
           a->part == b->part && a->start == b->start && a->at == b->at;
}

static bool same_task(const wp_task_rec *a, const wp_task_rec *b, const wp_items *ia,
                      const wp_items *ib)
{
    (void)ia;
    (void)ib;
    bool same = strcmp(a->id.text, b->id.text) == 0 &&
                same_bytes(a->title, a->title_len, b->title, b->title_len) &&
                a->created == b->created && a->icon == b->icon && a->prio == b->prio &&
                same_place(&a->place, &b->place) && a->pos == b->pos && a->len == b->len &&
                a->done == b->done && a->done_at == b->done_at && a->kept == b->kept &&
                a->deleted == b->deleted && a->visible == b->visible &&
                a->steps_visible == b->steps_visible && a->steps_done == b->steps_done &&
                same_bytes(a->key, a->key_len, b->key, b->key_len) && a->measured == b->measured &&
                a->key_rank == b->key_rank && (a->samples == NULL) == (b->samples == NULL) &&
                a->sample_count == b->sample_count && a->occurrence == b->occurrence &&
                a->unwritten == b->unwritten && a->series == b->series &&
                a->series_index == b->series_index && a->repeat_shown == b->repeat_shown &&
                a->tick_count == b->tick_count &&
                (!a->occurrence || memcmp(&a->rule_day, &b->rule_day, sizeof a->rule_day) == 0);
    for (size_t k = 0; same && a->samples != NULL && k < a->sample_count; k++)
        same = a->samples[k] == b->samples[k];
    return same;
}

static bool same_step(const wp_step_rec *a, const wp_step_rec *b)
{
    return strcmp(a->id.text, b->id.text) == 0 &&
           same_bytes(a->task, a->task_len, b->task, b->task_len) &&
           same_bytes(a->title, a->title_len, b->title, b->title_len) && a->icon == b->icon &&
           a->pos == b->pos && a->done == b->done && a->deleted == b->deleted &&
           a->task_index == b->task_index && a->visible == b->visible;
}

static void compare(const char *what, long round, const wp_items *kept, wp_store *store)
{
    wp_items fresh;
    wp_items_init(&fresh);
    wp_items_window(&fresh, kept->window, kept->window_count);
    if (wp_items_get(&fresh, store) != WP_ERR_OK)
        vec_die("a first load failed");
    bool ok = kept->task_count == fresh.task_count && kept->step_count == fresh.step_count &&
              memcmp(kept->budget, fresh.budget, sizeof fresh.budget) == 0 &&
              kept->own_last_end == fresh.own_last_end;
    size_t bad = SIZE_MAX;
    for (size_t i = 0; ok && i < fresh.task_count; i++)
        if (!same_task(&kept->tasks[i], &fresh.tasks[i], kept, &fresh)) {
            ok = false;
            bad = i;
        }
    for (size_t i = 0; ok && i < fresh.step_count; i++)
        if (!same_step(&kept->steps[i], &fresh.steps[i])) {
            ok = false;
            bad = i;
        }
    vec_check(ok, NULL, "2.6",
              "%s, round %ld: the kept snapshot is not a fresh load's (%zu/%zu "
              "tasks, %zu/%zu steps, first difference at %zu)",
              what, round, kept->task_count, fresh.task_count, kept->step_count, fresh.step_count,
              bad);
    wp_items_free(&fresh);
}

/* ---- the runs ------------------------------------------------------------------------- */

/* A window of 0 to 3 ranges of December days (they may overlap), as the views ask for. */
static void new_window(wp_items *items)
{
    wp_items_range ranges[WP_ITEMS_RANGES];
    size_t n = (size_t)pick(WP_ITEMS_RANGES + 1);
    for (size_t k = 0; k < n; k++) {
        ranges[k].first = december(1 + pick(28));
        ranges[k].days = (size_t)(1 + pick(pick(4) ? 3 : 14));
    }
    wp_items_window(items, ranges, n);
}

static void run(const char *db_path, int tasks, int steps, int segs, long rounds, wp_arena *arena)
{
    remove(db_path);
    wp_store store;
    memset(&store, 0, sizeof store);
    memcpy(store.install_id, ID, sizeof store.install_id); /* E of 6.1: the segments `by` ID */
    if (wp_cache_create(db_path, ID, NULL, &store.cache) != WP_ERR_OK)
        vec_die("cannot make the cache at %s", db_path);
    store.cache_serial = 1;
    wp_items items;
    wp_items_init(&items);
    new_window(&items);
    text line;
    for (long r = 0; r < rounds; r++) {
        /* The days shown change now and then, with edits or alone. */
        if (pick(4) == 0)
            new_window(&items);
        /* Mostly a few edits; now and then a run long enough to overflow the journal or to
           reread more items than the snapshot has, or none at all. */
        int n = pick(40) == 0 ? WP_CACHE_JOURNAL + pick(200) : pick(12) == 0 ? 60 : pick(4);
        for (int k = 0; k < n; k++) {
            make_line(&line, tasks, steps, segs, pick(6) == 0);
            apply_line(store.cache, &line, arena, pick(30) != 0);
        }
        if (pick(25) == 0) {
            /* Every allocation failing in turn: an error leaves the snapshot empty and not
               loaded, and the next get is right again. */
            /* Each time from a loaded snapshot, so that the patch is what runs out.  A patch
               that runs out is followed by a whole load, which then goes well (the failure is
               one allocation), so every allocation of the patch is tried in turn. */
            for (long f = 0; f < 60; f++) {
                if (wp_items_get(&items, &store) != WP_ERR_OK)
                    vec_die("get failed before allocation %ld failed", f);
                make_line(&line, tasks, steps, segs, false);
                apply_line(store.cache, &line, arena, true);
                if (pick(3) == 0)
                    new_window(&items);
                wp_buf_fail_after(f);
                wp_err e = wp_items_get(&items, &store);
                wp_buf_fail_after(-1);
                vec_check(e == WP_ERR_OK ||
                              (e == WP_ERR_NO_MEMORY && !items.loaded && items.task_count == 0),
                          NULL, "1.6", "round %ld, allocation %ld failing: error %d, loaded %d", r,
                          f, (int)e, items.loaded);
                if (e != WP_ERR_OK && wp_items_get(&items, &store) != WP_ERR_OK)
                    vec_die("get failed after allocation %ld failed", f);
                compare(db_path, r, &items, &store);
            }
            /* A whole load, every allocation failing in turn: an error leaves it empty. */
            for (long f = 0;; f++) {
                if (f > 4000)
                    vec_die("a load still fails with allocation %ld failing", f);
                wp_items fresh;
                wp_items_init(&fresh);
                wp_items_window(&fresh, items.window, items.window_count);
                wp_buf_fail_after(f);
                wp_err e = wp_items_get(&fresh, &store);
                wp_buf_fail_after(-1);
                vec_check(e == WP_ERR_OK ||
                              (e == WP_ERR_NO_MEMORY && !fresh.loaded && fresh.task_count == 0),
                          NULL, "1.6", "round %ld, a load with allocation %ld failing: error %d", r,
                          f, (int)e);
                wp_items_free(&fresh);
                if (e == WP_ERR_OK)
                    break;
            }
        } else if (wp_items_get(&items, &store) != WP_ERR_OK) {
            vec_die("get failed in round %ld", r);
        }
        compare(db_path, r, &items, &store);
        if (pick(60) == 0) {
            /* Another cache (a new serial): a whole load. */
            store.cache_serial++;
        }
    }
    /* A cache whose rows do not come in the order of their bytes (an item stored as TEXT, as
       another writer of the file could leave it, comes before every BLOB): the load sorts them
       itself and gives the same snapshot. */
    wp_items_free(&items);
    wp_items_init(&items);
    if (wp_items_get(&items, &store) != WP_ERR_OK)
        vec_die("get failed before the rows were reordered");
    wp_cache_close(store.cache);
    sqlite3 *db = NULL;
    if (sqlite3_open(db_path, &db) != SQLITE_OK ||
        sqlite3_exec(db,
                     "UPDATE entries SET item = CAST(item AS TEXT) "
                     "WHERE item = (SELECT max(item) FROM entries WHERE hex(item) LIKE '74%')",
                     NULL, NULL, NULL) != SQLITE_OK ||
        sqlite3_changes(db) == 0)
        vec_die("cannot reorder the rows of %s", db_path);
    sqlite3_close(db);
    bool usable = false;
    if (wp_cache_open(db_path, ID, NULL, &usable, &store.cache) != WP_ERR_OK || !usable)
        vec_die("cannot open the cache again");
    store.cache_serial++;
    compare("rows out of order", rounds, &items, &store);
    wp_items_free(&items);
    wp_cache_close(store.cache);
    remove(db_path);
}

int main(int argc, char **argv)
{
    static char path[4096];
    const char *dir = vec_path(argc, argv, "");
    snprintf(path, sizeof path, "%sitems_patch_test.db", dir);
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    /* Few items (every edit meets one already there), then more. */
    run(path, 3, 4, 3, 300, arena);
    run(path, 40, 60, 30, 400, arena);
    run(path, 400, 300, 200, 150, arena);
    wp_arena_free(arena);
    return vec_done("items_patch");
}
