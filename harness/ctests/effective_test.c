/* Checks of WO-2.08 (core/src/effective.h) against harness/vectors
   effective.tsv: the effective value of a field (1.6) and the raw-value
   test of 1.12 step 1, from the reference's Install.value and
   Install._kept, for every field of every kind with no entry, an allowed
   entry and an entry that is not allowed, unknown fields and items, and
   values equal by 0.6 that differ in their bytes.  The cache lives in
   memory. */
// covers: 1.6, 1.12
#include <sqlite3.h>

#include "buf.h"
#include "cache.h"
#include "effective.h"
#include "entries.h"
#include "json.h"
#include "json_equal.h"
#include "line.h"
#include "vec.h"

#define ID "0123456789abcdef"
#define MEMORY ":memory:"

/* A row: kind, item, field, line of the one entry ("-": none), then for
   "value" the expected text ("-": none), for "same" the candidate and 0/1. */
typedef struct row {
    const vec_file *v;
    uint8_t *item, *field, *line, *arg;
    size_t item_len, field_len, line_len, arg_len;
} row;

static wp_cache *make_cache(const row *r, wp_arena *arena, wp_edit *edit)
{
    wp_cache *cache = NULL;
    if (wp_cache_create(MEMORY, ID, NULL, &cache) != WP_ERR_OK || !cache)
        vec_die("cannot make the cache");
    if (r->line) {
        bool valid = false;
        if (wp_line_parse(r->line, r->line_len, arena, &valid, edit) != WP_ERR_OK || !valid)
            vec_die("%s:%ld: the entry line is not valid", r->v->path, r->v->number);
        if (wp_cache_begin(cache) != WP_ERR_OK || wp_entries_apply(cache, edit) != WP_ERR_OK ||
            wp_cache_commit(cache) != WP_ERR_OK)
            vec_die("cannot store the entry");
    }
    return cache;
}

/* True when the JSON texts a and b are equal by 0.6; a parse failure is a harness error. */
static bool same_json(const uint8_t *a, size_t a_len, const uint8_t *b, size_t b_len,
                      wp_arena *arena, bool *parsed)
{
    wp_json_doc da, db;
    bool va = false, vb = false;
    bool eq = false;
    *parsed = false;
    if (wp_json_parse(a, a_len, arena, &va, &da) != WP_ERR_OK ||
        wp_json_parse(b, b_len, arena, &vb, &db) != WP_ERR_OK)
        vec_die("out of memory");
    if (!va || !vb)
        return false;
    *parsed = true;
    if (wp_json_equal(&da, 0, &db, 0, &eq) != WP_ERR_OK)
        vec_die("out of memory");
    return eq;
}

static const uint8_t SENTINEL[1] = {0};

/* One call of wp_effective_value; the error, and *json with its length. */
static wp_err call_value(const row *r, wp_cache *cache, wp_arena *arena, const uint8_t **json,
                         size_t *json_len)
{
    *json = SENTINEL;
    *json_len = 12345;
    return wp_effective_value(cache, r->item, r->item_len, r->field, r->field_len, arena, json,
                              json_len);
}

static wp_err call_same(const row *r, wp_cache *cache, wp_arena *arena, bool *same, bool preset)
{
    *same = preset;
    return wp_effective_same(cache, r->item, r->item_len, r->field, r->field_len, r->arg,
                             r->arg_len, arena, same);
}

static void check_value(const row *r)
{
    wp_arena *arena = NULL;
    wp_edit edit;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_cache *cache = make_cache(r, arena, &edit);
    const uint8_t *json;
    size_t json_len;
    wp_err e = call_value(r, cache, arena, &json, &json_len);
    vec_check(e == WP_ERR_OK, r->v, "1.6", "wp_effective_value gave %d", (int)e);
    if (e == WP_ERR_OK) {
        if (r->arg == NULL) {
            vec_check(json == NULL, r->v, "1.6",
                      "a field without a default or an allowed value has a value");
        } else if (json == NULL || json == SENTINEL) {
            vec_check(false, r->v, "1.6", "no effective value, want %s", vec_str(r->v, 4));
        } else {
            bool parsed;
            bool eq = same_json(json, json_len, r->arg, r->arg_len, arena, &parsed);
            vec_check(parsed, r->v, "1.6", "the effective value is not JSON text");
            vec_check(eq, r->v, "1.6", "the effective value is not %s (0.6)", vec_str(r->v, 4));
        }
    }
    wp_cache_close(cache);
    wp_arena_free(arena);
}

static void check_same(const row *r, bool want)
{
    wp_arena *arena = NULL;
    wp_edit edit;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_cache *cache = make_cache(r, arena, &edit);
    bool same;
    /* Both presets, so that a function that never writes *same fails one of them. */
    for (int preset = 0; preset < 2; preset++) {
        wp_err e = call_same(r, cache, arena, &same, preset != 0);
        vec_check(e == WP_ERR_OK, r->v, "1.12", "wp_effective_same gave %d", (int)e);
        if (e == WP_ERR_OK)
            vec_check(same == want, r->v, "1.12", "same is %d, want %d", (int)same, (int)want);
    }
    /* The raw cache value is not changed by asking (it is a read). */
    const uint8_t *json;
    size_t json_len;
    wp_err e = call_value(r, cache, arena, &json, &json_len);
    vec_check(e == WP_ERR_OK, r->v, "1.6", "value after same gave %d", (int)e);
    wp_cache_close(cache);
    wp_arena_free(arena);
}

/* An allocation failing in turn (CONV-4): NO_MEMORY with the outputs untouched, or the
   right answer.  The sweep ends at the first n that succeeds. */
static void sweep_value(const row *r)
{
    wp_arena *arena = NULL;
    wp_edit edit;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_cache *cache = make_cache(r, arena, &edit);
    for (long n = 0; n < 400; n++) {
        const uint8_t *json;
        size_t json_len;
        wp_buf_fail_after(n);
        wp_err e = call_value(r, cache, arena, &json, &json_len);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, r->v, "CONV-4",
                  "allocation %ld failing gave error %d", n, (int)e);
        if (e == WP_ERR_NO_MEMORY) {
            vec_check(json == SENTINEL && json_len == 12345, r->v, "CONV-4",
                      "value: failed call changed its outputs");
            continue;
        }
        if (e == WP_ERR_OK && r->arg != NULL && json != NULL && json != SENTINEL) {
            bool parsed;
            vec_check(same_json(json, json_len, r->arg, r->arg_len, arena, &parsed), r->v, "1.6",
                      "value after %ld allocations is wrong", n);
        } else if (e == WP_ERR_OK) {
            vec_check(r->arg == NULL && json == NULL, r->v, "1.6",
                      "value after %ld allocations is wrong", n);
        }
        break;
    }
    wp_cache_close(cache);
    wp_arena_free(arena);
}

static void sweep_same(const row *r, bool want)
{
    wp_arena *arena = NULL;
    wp_edit edit;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_cache *cache = make_cache(r, arena, &edit);
    for (long n = 0; n < 400; n++) {
        bool same;
        wp_buf_fail_after(n);
        wp_err e = call_same(r, cache, arena, &same, !want);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, r->v, "CONV-4",
                  "allocation %ld failing gave error %d", n, (int)e);
        if (e == WP_ERR_NO_MEMORY) {
            vec_check(same == !want, r->v, "CONV-4", "same: failed call changed its output");
            continue;
        }
        vec_check(e != WP_ERR_OK || same == want, r->v, "1.12",
                  "same after %ld allocations is %d, want %d", n, (int)same, (int)want);
        break;
    }
    wp_cache_close(cache);
    wp_arena_free(arena);
}

/* A cache that cannot be read (1.9): a stored value that is not JSON text, and a cache with no
   entries table, give WP_ERR_CACHE from both functions with the outputs untouched; a candidate
   that is not JSON text is never the same. */
static void test_unreadable(void)
{
    static const uint8_t ITEM[] = "t0000000000000001";
    static const uint8_t FIELD[] = "title";
    static const uint8_t GOOD[] = "\"A\"";
    wp_cache *cache = NULL;
    if (wp_cache_create(MEMORY, ID, NULL, &cache) != WP_ERR_OK || !cache)
        vec_die("cannot make the cache");
    char *msg = NULL;
    if (sqlite3_exec(wp_cache_db(cache),
                     "INSERT INTO entries VALUES(X'7430303030303030303030303030303031', "
                     "X'7469746c65', 1, 1, '0123456789abcdef', X'7b')",
                     NULL, NULL, &msg) != SQLITE_OK)
        vec_die("cannot store a bad value: %s", msg ? msg : "?");
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    const uint8_t *json = SENTINEL;
    size_t json_len = 12345;
    wp_err e = wp_effective_value(cache, ITEM, 17, FIELD, 5, arena, &json, &json_len);
    vec_check(e == WP_ERR_CACHE && json == SENTINEL && json_len == 12345, NULL, "1.9",
              "a stored value that is not JSON: value gave %d", (int)e);
    bool same = true;
    e = wp_effective_same(cache, ITEM, 17, FIELD, 5, GOOD, 3, arena, &same);
    vec_check(e == WP_ERR_CACHE && same, NULL, "1.9", "a stored value that is not JSON: same gave %d",
              (int)e);
    /* A candidate that is not JSON text is not the same as a stored default (no entry for len). */
    static const uint8_t LEN[] = "len";
    static const uint8_t BAD[] = "{";
    same = true;
    e = wp_effective_same(cache, ITEM, 17, LEN, 3, BAD, 1, arena, &same);
    vec_check(e == WP_ERR_OK && !same, NULL, "1.12", "a candidate that is not JSON: %d, same %d",
              (int)e, (int)same);
    if (sqlite3_exec(wp_cache_db(cache), "DROP TABLE entries", NULL, NULL, &msg) != SQLITE_OK)
        vec_die("cannot drop the entries: %s", msg ? msg : "?");
    json = SENTINEL;
    json_len = 12345;
    e = wp_effective_value(cache, ITEM, 17, FIELD, 5, arena, &json, &json_len);
    vec_check(e == WP_ERR_CACHE && json == SENTINEL && json_len == 12345, NULL, "1.9",
              "no entries table: value gave %d", (int)e);
    same = true;
    e = wp_effective_same(cache, ITEM, 17, FIELD, 5, GOOD, 3, arena, &same);
    vec_check(e == WP_ERR_CACHE && same, NULL, "1.9", "no entries table: same gave %d", (int)e);
    wp_arena_free(arena);
    wp_cache_close(cache);
}

int main(int argc, char **argv)
{
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "effective.tsv"));
    long values = 0, sames = 0;
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        row r = {.v = &v};
        r.item = vec_bytes(&v, 1, &r.item_len);
        r.field = vec_bytes(&v, 2, &r.field_len);
        r.line = vec_bytes(&v, 3, &r.line_len);
        r.arg = vec_bytes(&v, 4, &r.arg_len);
        if (strcmp(kind, "value") == 0) {
            check_value(&r);
            if (values++ % 40 == 0)
                sweep_value(&r);
        } else if (strcmp(kind, "same") == 0) {
            bool want = vec_int(&v, 5) != 0;
            check_same(&r, want);
            if (sames++ % 60 == 0)
                sweep_same(&r, want);
        } else {
            vec_die("%s:%ld: unknown row kind %s", v.path, v.number, kind);
        }
        free(r.item);
        free(r.field);
        free(r.line);
        free(r.arg);
    }
    test_unreadable();
    vec_check(values > 0 && sames > 0, NULL, "1.6", "vectors of both kinds");
    return vec_done("effective");
}
