/* Checks of WO-4.06 (core/src/undoline.h) against harness/vectors undoline.tsv, all from the reference
   (lists.py len_undo_line, moved_line, deleted_line over the same random sequences of undo.tsv: create,
   put_on_day, put_on_todo, set_length, delete, Undo, tick, set_start, a task created twice with one id,
   lines of another install with a greater stamp, the same stamp, values that are not allowed, changes of
   the local date; and three sequences made by hand: titles holding U+0000, three moves off one day, a
   `deleted` slot whose before is true).  The cache is made with wp_cache_create and filled with
   wp_entries_apply, the slots with wp_undo_note as the edit helper calls it, the snapshot with
   wp_items_get.  Rows are those of undo_test.c with two columns more:
     seq TODAY TASKS
     step LINE NOTES UNDO DAY SLOTS OFFERED ASKS EXPECT
   ASKS the days whose moved line is asked for (the To-do list always is); EXPECT every line the
   reference shows, "kind,key,task,l,c,d,text" joined by ';' (kind len, moved or deleted; key "-", the
   day or "todo"; the slot's stamp; the text as hex), "-" for none.  After each step the check runs: the
   length line of every task of the snapshot, the moved line of every asked day and of the To-do list,
   the deleted line, each against EXPECT (a line not in EXPECT is not shown), and, on some steps, every
   allocation failing in turn (WP_ERR_NO_MEMORY with *out as it was).  Then the cases without a readable
   cache. */
// covers: 7.5, 0.4, 7.2
#include <inttypes.h>
#include <sqlite3.h>

#include "buf.h"
#include "cache.h"
#include "crc32.h"
#include "entries.h"
#include "items.h"
#include "line.h"
#include "undo.h"
#include "undoline.h"
#include "vec.h"

#define ID "0123456789abcdef"
#define MEMORY ":memory:"
#define MAX_TASKS 64
#define MAX_EXPECT 256

/* A request for memory no machine has must fail, not abort, under ASan. */
const char *__asan_default_options(void);
const char *__asan_default_options(void)
{
    return "allocator_may_return_null=1";
}

static char *dup_text(const char *s)
{
    char *c = malloc(strlen(s) + 1);
    if (!c)
        vec_die("out of memory");
    strcpy(c, s);
    return c;
}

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

static wp_id make_id(const char *text)
{
    wp_id id;
    memset(&id, 0, sizeof id);
    if (strlen(text) != 17)
        vec_die("bad task id %s", text);
    memcpy(id.text, text, 17);
    return id;
}

static wp_undo_field field_of(const char *name)
{
    if (strcmp(name, "place") == 0)
        return WP_UNDO_PLACE;
    if (strcmp(name, "len") == 0)
        return WP_UNDO_LENGTH;
    if (strcmp(name, "deleted") == 0)
        return WP_UNDO_DELETED;
    if (strcmp(name, "seg") == 0)
        return WP_UNDO_SEGMENT;
    vec_die("bad field %s", name);
}

static wp_stamp make_stamp(long long l, long long c, const char *d)
{
    wp_stamp s;
    memset(&s, 0, sizeof s);
    s.l = l;
    s.c = c;
    if (strlen(d) != 16)
        vec_die("bad install id %s", d);
    memcpy(s.d, d, 16);
    return s;
}

static wp_date day_of(const vec_file *v, const char *text)
{
    wp_date d;
    if (!wp_day_parse((const uint8_t *)text, strlen(text), &d))
        vec_die("%s:%ld: bad day %s", v->path, v->number, text);
    return d;
}

typedef struct state {
    wp_cache *cache;
    wp_undo_slots undo;
    wp_store store; /* only .cache is used (wp_items_get) */
    wp_items items;
    bool items_open;
    char ids[MAX_TASKS][18];
    size_t count;
} state;

/* ---- the cache and the slots ----------------------------------------------------------- */

static void apply_line(const vec_file *v, wp_cache *cache, const char *hex)
{
    if (strcmp(hex, "-") == 0)
        return;
    size_t len;
    uint8_t *line = unhex(hex, &len);
    wp_arena *arena = NULL;
    wp_edit edit;
    bool valid = false;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    if (wp_line_parse(line, len, arena, &valid, &edit) != WP_ERR_OK || !valid)
        vec_die("%s:%ld: the line is not valid", v->path, v->number);
    if (wp_cache_begin(cache) != WP_ERR_OK || wp_entries_apply(cache, &edit) != WP_ERR_OK ||
        wp_cache_commit(cache) != WP_ERR_OK)
        vec_die("%s:%ld: cannot apply the line", v->path, v->number);
    wp_arena_free(arena);
    free(line);
}

static void note(const vec_file *v, state *s, char *text)
{
    char *f[10];
    if (split(text, ',', f, 10) != 8)
        vec_die("%s:%ld: bad note", v->path, v->number);
    wp_id task = make_id(f[0]);
    size_t bl, al;
    uint8_t *before = unhex(f[2], &bl), *after = unhex(f[3], &al);
    wp_stamp stamp = make_stamp(strtoll(f[4], NULL, 10), strtoll(f[5], NULL, 10), f[6]);
    wp_arena *scratch = NULL;
    if (wp_arena_new(&scratch) != WP_ERR_OK)
        vec_die("out of memory");
    wp_err e = wp_undo_note(&s->undo, &task, field_of(f[1]), before, bl, after, al, &stamp,
                            f[7][0] == '1', scratch);
    wp_arena_free(scratch);
    vec_check(e == WP_ERR_OK, v, "7.1", "wp_undo_note gave %d", (int)e);
    free(before);
    free(after);
}

/* ---- what a line is expected to be ------------------------------------------------------- */

typedef struct expect {
    char kind[8];
    char key[16];
    char task[18];
    wp_stamp stamp;
    uint8_t *text; /* with its NULs */
    size_t len;
} expect;

typedef struct expects {
    expect e[MAX_EXPECT];
    size_t n;
} expects;

static void expects_parse(const vec_file *v, const char *text, expects *x)
{
    x->n = 0;
    if (strcmp(text, "-") == 0)
        return;
    char *copy = dup_text(text);
    for (char *p = copy; p;) {
        char *next = strchr(p, ';');
        if (next)
            *next++ = '\0';
        char *f[8];
        if (split(p, ',', f, 8) != 7 || x->n == MAX_EXPECT || strlen(f[0]) > 7 || strlen(f[1]) > 15)
            vec_die("%s:%ld: bad expectation", v->path, v->number);
        expect *e = &x->e[x->n++];
        memset(e, 0, sizeof *e);
        strcpy(e->kind, f[0]);
        strcpy(e->key, f[1]);
        snprintf(e->task, sizeof e->task, "%s", f[2]);
        e->stamp = make_stamp(strtoll(f[3], NULL, 10), strtoll(f[4], NULL, 10), f[5]);
        e->text = unhex(f[6], &e->len);
        p = next;
    }
    free(copy);
}

static void expects_free(expects *x)
{
    for (size_t i = 0; i < x->n; i++)
        free(x->e[i].text);
    x->n = 0;
}

static const expect *expects_find(const expects *x, const char *kind, const char *key,
                                  const char *task)
{
    const expect *found = NULL;
    for (size_t i = 0; i < x->n; i++)
        if (strcmp(x->e[i].kind, kind) == 0 && strcmp(x->e[i].key, key) == 0 &&
            (task == NULL || strcmp(x->e[i].task, task) == 0)) {
            vec_check(found == NULL, NULL, "7.5", "two expected %s lines for %s", kind, key);
            found = &x->e[i];
        }
    return found;
}

/* 7.5, D-M4-10: the text is the reference's up to its first NUL. */
static bool line_is(const wp_undoline *out, const expect *e, wp_undo_field field)
{
    size_t cut = 0;
    while (cut < e->len && e->text[cut] != 0)
        cut++;
    return out->shown && out->text != NULL && strlen(out->text) == cut &&
           memcmp(out->text, e->text, cut) == 0 && strcmp(out->task.text, e->task) == 0 &&
           out->field == field && out->stamp.l == e->stamp.l && out->stamp.c == e->stamp.c &&
           memcmp(out->stamp.d, e->stamp.d, 16) == 0;
}

/* ---- one call, with every allocation failing in turn ------------------------------------- */

typedef enum which { LEN, MOVED, DELETED } which;

typedef struct ask {
    which which;
    size_t t;    /* LEN: the index of the task in the snapshot */
    bool on_day; /* MOVED */
    wp_date day;
} ask;

static wp_err call(state *s, const ask *a, wp_arena *arena, wp_undoline *out)
{
    switch (a->which) {
    case LEN:
        return wp_undoline_length(&s->undo, s->cache, &s->items, a->t, arena, out);
    case MOVED:
        return wp_undoline_moved(&s->undo, s->cache, &s->items, a->on_day, a->day, arena, out);
    default:
        return wp_undoline_deleted(&s->undo, s->cache, &s->items, arena, out);
    }
}

static const char *which_name(which w)
{
    return w == LEN ? "length" : w == MOVED ? "moved" : "deleted";
}

/* The line asked for is `want` (NULL: none).  `sweep`: also with every allocation failing. */
static void check_ask(const vec_file *v, state *s, const ask *a, const expect *want,
                      wp_undo_field field, const char *what, bool sweep)
{
    wp_undoline sentinel;
    memset(&sentinel, 0xA5, sizeof sentinel);
    for (long k = sweep ? 0 : -1;; k++) {
        if (k > 400)
            vec_die("%s:%ld: %s still fails with allocation %ld failing", v->path, v->number,
                    which_name(a->which), k);
        wp_arena *arena = NULL;
        if (wp_arena_new(&arena) != WP_ERR_OK)
            vec_die("out of memory");
        wp_undoline out = sentinel;
        if (k >= 0)
            wp_buf_fail_after(k);
        wp_err e = call(s, a, arena, &out);
        wp_buf_fail_after(-1);
        if (e == WP_ERR_NO_MEMORY) {
            vec_check(memcmp(&out, &sentinel, sizeof out) == 0, v, "CONV-4",
                      "%s: allocation %ld failing changed *out", what, k);
            wp_arena_free(arena);
            continue;
        }
        vec_check(e == WP_ERR_OK, v, "7.5", "%s: %s gave error %d", what, which_name(a->which),
                  (int)e);
        if (e == WP_ERR_OK) {
            if (want == NULL)
                vec_check(!out.shown && out.text == NULL, v, "7.5", "%s: %s shows %s, want no line",
                          what, which_name(a->which), out.text ? out.text : "(shown, no text)");
            else
                vec_check(line_is(&out, want, field), v, "7.5",
                          "%s: %s shows %s (task %s, shown %d), want %.*s", what,
                          which_name(a->which), out.text ? out.text : "(none)", out.task.text,
                          (int)out.shown, (int)want->len, (const char *)want->text);
        }
        wp_arena_free(arena);
        break;
    }
}

/* ---- the state after a step -------------------------------------------------------------- */

static void check_step(const vec_file *v, state *s, long step)
{
    bool sweep = step % 5 == 0;
    wp_err e = wp_items_get(&s->items, &s->store);
    vec_check(e == WP_ERR_OK, v, "7.5", "wp_items_get gave %d", (int)e);
    if (e != WP_ERR_OK)
        return;
    expects x;
    expects_parse(v, vec_str(v, 8), &x);
    /* 7.5 len: the card of every task of the snapshot. */
    for (size_t t = 0; t < s->items.task_count; t++) {
        const char *id = s->items.tasks[t].id.text;
        const expect *want = expects_find(&x, "len", "-", id);
        ask a = {LEN, t, false, {0, 0, 0}};
        check_ask(v, s, &a, want, WP_UNDO_LENGTH, id, sweep && t % 3 == 0);
    }
    /* 7.5 place: the To-do list, then every day asked for. */
    {
        ask a = {MOVED, 0, false, {0, 0, 0}};
        check_ask(v, s, &a, expects_find(&x, "moved", "todo", NULL), WP_UNDO_PLACE, "To-do", sweep);
    }
    const char *asks = vec_str(v, 7);
    if (strcmp(asks, "-") != 0) {
        char *copy = dup_text(asks);
        for (char *p = copy; p;) {
            char *next = strchr(p, ',');
            if (next)
                *next++ = '\0';
            ask a = {MOVED, 0, true, day_of(v, p)};
            check_ask(v, s, &a, expects_find(&x, "moved", p, NULL), WP_UNDO_PLACE, p, sweep);
            p = next;
        }
        free(copy);
    }
    /* 7.5 deleted. */
    {
        ask a = {DELETED, 0, false, {0, 0, 0}};
        check_ask(v, s, &a, expects_find(&x, "deleted", "-", NULL), WP_UNDO_DELETED, "deleted",
                  sweep);
    }
    expects_free(&x);
}

static void run_step(const vec_file *v, state *s, long step)
{
    wp_undo_expire(&s->undo, day_of(v, vec_str(v, 4)));
    char *undo_text = dup_text(vec_str(v, 3));
    char *uf[6] = {0};
    bool have_undo = strcmp(undo_text, "-") != 0;
    if (have_undo && split(undo_text, ',', uf, 6) != 4)
        vec_die("%s:%ld: bad undo", v->path, v->number);
    apply_line(v, s->cache, vec_str(v, 1));
    const char *notes = vec_str(v, 2);
    if (strcmp(notes, "-") != 0) {
        char *copy = dup_text(notes);
        for (char *p = copy; p;) {
            char *next = strchr(p, ';');
            if (next)
                *next++ = '\0';
            note(v, s, p);
            p = next;
        }
        free(copy);
    }
    if (have_undo && uf[3][0] == '1') {
        wp_id task = make_id(uf[0]);
        wp_undo_remove(&s->undo, &task, field_of(uf[1]));
    }
    free(undo_text);
    check_step(v, s, step);
}

static void end_seq(state *s)
{
    if (s->items_open)
        wp_items_free(&s->items);
    s->items_open = false;
    if (s->cache)
        wp_cache_close(s->cache);
    s->cache = NULL;
    wp_undo_free(&s->undo);
}

static void start_seq(const vec_file *v, state *s)
{
    end_seq(s);
    memset(&s->store, 0, sizeof s->store);
    if (wp_cache_create(MEMORY, ID, NULL, &s->cache) != WP_ERR_OK || !s->cache)
        vec_die("cannot make the cache");
    s->store.cache = s->cache;
    wp_undo_init(&s->undo, day_of(v, vec_str(v, 1)));
    wp_items_init(&s->items);
    s->items_open = true;
    s->count = 0;
}

/* ---- Cases without a readable cache, and the texts of 7.5 by hand ----------------------------- */

static size_t make_line(uint8_t *out, size_t cap, int64_t l, const char *writes)
{
    char json[2048];
    int n =
        snprintf(json, sizeof json,
                 "{\"l\":%" PRId64 ",\"c\":0,\"d\":\"00000000000000bb\",\"w\":[%s]}", l, writes);
    if (n < 0 || (size_t)n >= sizeof json)
        vec_die("line too long");
    uint32_t crc = wp_crc32((const uint8_t *)json, (size_t)n);
    int m = snprintf((char *)out, cap, "%08" PRIx32 " %s\n", crc, json);
    if (m < 0 || (size_t)m >= cap)
        vec_die("line too long");
    return (size_t)m;
}

static void apply_raw(wp_cache *cache, const uint8_t *line, size_t len)
{
    wp_arena *arena = NULL;
    wp_edit edit;
    bool valid = false;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    if (wp_line_parse(line, len, arena, &valid, &edit) != WP_ERR_OK || !valid)
        vec_die("the line is not valid");
    if (wp_cache_begin(cache) != WP_ERR_OK || wp_entries_apply(cache, &edit) != WP_ERR_OK ||
        wp_cache_commit(cache) != WP_ERR_OK)
        vec_die("cannot apply the line");
    wp_arena_free(arena);
}

/* One visible task with a len slot, a place slot (it left the To-do list) and a deleted task with a
   deleted slot: the three lines, then the cache loses its entries: WP_ERR_CACHE, *out untouched
   (1.9: the caller rebuilds). */
static void test_cache_error(void)
{
    state s;
    memset(&s, 0, sizeof s);
    if (wp_cache_create(MEMORY, ID, NULL, &s.cache) != WP_ERR_OK || !s.cache)
        vec_die("cannot make the cache");
    s.store.cache = s.cache;
    wp_undo_init(&s.undo, (wp_date){2026, 12, 9});
    wp_items_init(&s.items);
    uint8_t line[1024];
    const char *t1 = "t0000000000000001", *t2 = "t0000000000000002";
    char w[512];
    snprintf(w, sizeof w, "[\"%s\",\"title\",\"A\"],[\"%s\",\"title\",\"B\"]", t1, t2);
    apply_raw(s.cache, line, make_line(line, sizeof line, 10, w));
    snprintf(w, sizeof w, "[\"%s\",\"len\",30]", t1);
    apply_raw(s.cache, line, make_line(line, sizeof line, 11, w));
    snprintf(w, sizeof w,
             "[\"%s\",\"place\",{\"day\":\"2026-12-10\",\"part\":1,\"start\":null,\"at\":5}]", t1);
    apply_raw(s.cache, line, make_line(line, sizeof line, 12, w));
    snprintf(w, sizeof w, "[\"%s\",\"deleted\",true]", t2);
    apply_raw(s.cache, line, make_line(line, sizeof line, 13, w));
    wp_arena *scratch = NULL;
    if (wp_arena_new(&scratch) != WP_ERR_OK)
        vec_die("out of memory");
    wp_id i1 = make_id(t1), i2 = make_id(t2);
    wp_stamp s11 = make_stamp(11, 0, "00000000000000bb"),
             s12 = make_stamp(12, 0, "00000000000000bb"),
             s13 = make_stamp(13, 0, "00000000000000bb");
    const char *place = "{\"day\":\"2026-12-10\",\"part\":1,\"start\":null,\"at\":5}";
    vec_check(wp_undo_note(&s.undo, &i1, WP_UNDO_LENGTH, (const uint8_t *)"0", 1,
                           (const uint8_t *)"30", 2, &s11, false, scratch) == WP_ERR_OK &&
                  wp_undo_note(&s.undo, &i1, WP_UNDO_PLACE, (const uint8_t *)"null", 4,
                               (const uint8_t *)place, strlen(place), &s12, false,
                               scratch) == WP_ERR_OK &&
                  wp_undo_note(&s.undo, &i2, WP_UNDO_DELETED, (const uint8_t *)"false", 5,
                               (const uint8_t *)"true", 4, &s13, false, scratch) == WP_ERR_OK,
              NULL, "7.1", "setup: the slots");
    wp_arena_free(scratch);
    wp_items_init(&s.items);
    vec_check(wp_items_get(&s.items, &s.store) == WP_ERR_OK && s.items.task_count == 2, NULL, "2.6",
              "setup: the snapshot");
    size_t t1_index = wp_items_task(&s.items, (const uint8_t *)t1, 17);

    /* The texts of 7.5 (0.4, 7.5) with the cache as it is. */
    struct {
        ask a;
        const char *text;
        wp_undo_field field;
    } cases[] = {
        {{LEN, t1_index, false, {0, 0, 0}}, "Changed from no length \xc2\xb7 Undo", WP_UNDO_LENGTH},
        {{MOVED, 0, false, {0, 0, 0}}, "Moved A to Thursday \xc2\xb7 Undo", WP_UNDO_PLACE},
        {{DELETED, 0, false, {0, 0, 0}}, "Deleted B \xc2\xb7 Undo", WP_UNDO_DELETED},
    };
    for (size_t i = 0; i < 3; i++) {
        wp_arena *arena = NULL;
        wp_undoline out;
        memset(&out, 0, sizeof out);
        if (wp_arena_new(&arena) != WP_ERR_OK)
            vec_die("out of memory");
        wp_err e = call(&s, &cases[i].a, arena, &out);
        vec_check(e == WP_ERR_OK && out.shown && out.text && strcmp(out.text, cases[i].text) == 0 &&
                      out.field == cases[i].field,
                  NULL, "7.5", "line %zu: error %d, text %s, want %s", i, (int)e,
                  out.text ? out.text : "(none)", cases[i].text);
        wp_arena_free(arena);
    }

    char *msg = NULL;
    if (sqlite3_exec(wp_cache_db(s.cache), "DROP TABLE entries", NULL, NULL, &msg) != SQLITE_OK)
        vec_die("cannot drop the entries: %s", msg ? msg : "?");
    for (size_t i = 0; i < 3; i++) {
        wp_arena *arena = NULL;
        wp_undoline sentinel, out;
        memset(&sentinel, 0xA5, sizeof sentinel);
        out = sentinel;
        if (wp_arena_new(&arena) != WP_ERR_OK)
            vec_die("out of memory");
        wp_err e = call(&s, &cases[i].a, arena, &out);
        vec_check(e == WP_ERR_CACHE && memcmp(&out, &sentinel, sizeof out) == 0, NULL, "1.9",
                  "line %zu with no entries in the cache: error %d (want WP_ERR_CACHE), *out %s", i,
                  (int)e, memcmp(&out, &sentinel, sizeof out) == 0 ? "untouched" : "changed");
        wp_arena_free(arena);
    }
    wp_items_free(&s.items);
    wp_cache_close(s.cache);
    wp_undo_free(&s.undo);
}

/* A slot for a task the snapshot has no record of (its entries came after the snapshot was
   taken): a moved line passes over it (the reference: only visible tasks), a deleted line is
   "Deleted  · Undo" (the title is "", 2.1).  Then the deleted line with an arena that has only so
   much room, and the failing allocation swept: NO_MEMORY with *out untouched, or the line. */
static void test_unknown_task(void)
{
    state s;
    memset(&s, 0, sizeof s);
    if (wp_cache_create(MEMORY, ID, NULL, &s.cache) != WP_ERR_OK || !s.cache)
        vec_die("cannot make the cache");
    s.store.cache = s.cache;
    wp_undo_init(&s.undo, (wp_date){2026, 12, 9});
    wp_items_init(&s.items);
    vec_check(wp_items_get(&s.items, &s.store) == WP_ERR_OK && s.items.task_count == 0, NULL, "2.6",
              "setup: an empty snapshot");
    uint8_t line[1024];
    const char *t1 = "t0000000000000001", *t2 = "t0000000000000002";
    char w[512];
    snprintf(w, sizeof w,
             "[\"%s\",\"place\",{\"day\":\"2026-12-10\",\"part\":1,\"start\":null,\"at\":5}]", t1);
    apply_raw(s.cache, line, make_line(line, sizeof line, 12, w));
    snprintf(w, sizeof w, "[\"%s\",\"deleted\",true]", t2);
    apply_raw(s.cache, line, make_line(line, sizeof line, 13, w));
    wp_arena *scratch = NULL;
    if (wp_arena_new(&scratch) != WP_ERR_OK)
        vec_die("out of memory");
    wp_id i1 = make_id(t1), i2 = make_id(t2);
    wp_stamp s12 = make_stamp(12, 0, "00000000000000bb"),
             s13 = make_stamp(13, 0, "00000000000000bb");
    const char *place = "{\"day\":\"2026-12-10\",\"part\":1,\"start\":null,\"at\":5}";
    vec_check(wp_undo_note(&s.undo, &i1, WP_UNDO_PLACE, (const uint8_t *)"null", 4,
                           (const uint8_t *)place, strlen(place), &s12, false,
                           scratch) == WP_ERR_OK &&
                  wp_undo_note(&s.undo, &i2, WP_UNDO_DELETED, (const uint8_t *)"false", 5,
                               (const uint8_t *)"true", 4, &s13, false, scratch) == WP_ERR_OK,
              NULL, "7.1", "setup: the slots");
    wp_arena_free(scratch);

    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_undoline out;
    memset(&out, 0xA5, sizeof out);
    wp_err e =
        wp_undoline_moved(&s.undo, s.cache, &s.items, false, (wp_date){0, 0, 0}, arena, &out);
    vec_check(e == WP_ERR_OK && !out.shown && out.text == NULL, NULL, "7.5",
              "a moved line for a task not in the snapshot: error %d, shown %d", (int)e,
              (int)out.shown);
    wp_arena_free(arena);

    static const char WANT[] = "Deleted  \xc2\xb7 Undo";
    for (long room = 0; room <= 4000; room += 8) {
        for (long k = 0; k < 12; k++) {
            if (wp_arena_new(&arena) != WP_ERR_OK)
                vec_die("out of memory");
            if (wp_arena_alloc(arena, (size_t)(65536 - room)) == NULL)
                vec_die("out of memory");
            wp_undoline sentinel, got;
            memset(&sentinel, 0xA5, sizeof sentinel);
            got = sentinel;
            wp_buf_fail_after(k);
            e = wp_undoline_deleted(&s.undo, s.cache, &s.items, arena, &got);
            wp_buf_fail_after(-1);
            if (e == WP_ERR_NO_MEMORY)
                vec_check(memcmp(&got, &sentinel, sizeof got) == 0, NULL, "CONV-4",
                          "room %ld, allocation %ld failing changed *out", room, k);
            else
                vec_check(e == WP_ERR_OK && got.shown && got.text != NULL &&
                              strcmp(got.text, WANT) == 0 && strcmp(got.task.text, t2) == 0,
                          NULL, "7.5", "room %ld, allocation %ld failing: error %d, text %s", room,
                          k, (int)e, got.text ? got.text : "(none)");
            wp_arena_free(arena);
        }
    }
    wp_items_free(&s.items);
    wp_cache_close(s.cache);
    wp_undo_free(&s.undo);
}

int main(int argc, char **argv)
{
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "undoline.tsv"));
    static state s;
    memset(&s, 0, sizeof s);
    long seqs = 0, steps = 0, step_in_seq = 0;
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        if (strcmp(kind, "seq") == 0) {
            start_seq(&v, &s);
            seqs++;
            step_in_seq = 0;
        } else if (strcmp(kind, "step") == 0) {
            if (!s.cache)
                vec_die("%s:%ld: a step before a seq", v.path, v.number);
            run_step(&v, &s, step_in_seq++);
            steps++;
        } else {
            vec_die("%s:%ld: unknown row kind %s", v.path, v.number, kind);
        }
    }
    end_seq(&s);
    test_cache_error();
    test_unknown_task();
    vec_check(seqs > 100 && steps > 2000, NULL, "7.5", "%ld sequences, %ld steps", seqs, steps);
    return vec_done("undoline");
}
