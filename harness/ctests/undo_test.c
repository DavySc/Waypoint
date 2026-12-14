/* Checks of WO-4.04 (core/src/undo.h) against harness/vectors undo.tsv, all from the reference
   (Install._act, undo_offered and undo on random sequences of create, put_on_day, put_on_todo,
   set_start, set_length, delete, tick, Undo, a task created twice with one id, lines of another
   install with a greater stamp, lines with the same stamp and a greater or smaller value, lines
   whose value is not allowed, and changes of the local date).  The cache is made with
   wp_cache_create and filled through wp_entries_apply with the lines of the rows; the slots with
   wp_undo_note as the edit helper calls it.  Rows:
     seq TODAY TASKS                       a new cache and slots (TASKS ids joined by ',')
     step LINE NOTES UNDO DAY SLOTS OFFERED
   LINE the line the own log gained (hex) or "-"; NOTES "task,field,before,after,l,c,d,creating"
   joined by ';' (before and after as hex JSON text); UNDO "task,field,offered,removed" of an
   Undo before it is applied, or "-"; DAY today after the step; SLOTS the slots the reference
   holds after the step, "task,field,before,after,l,c,d" joined by ';'; OFFERED "task,field" of
   every pair for which 7.2 says undo is on offer.  Per step the check runs: wp_undo_expire(DAY),
   the Undo's offer, the line, the notes (each also with every allocation failing in turn), the
   removal, then every slot, every pair's offer, the order of the array.  Also copies, 7.4 and
   the cases without memory or without a readable cache. */
// covers: 7.1, 7.2, 7.4, 9.1, U1, U4
#include <sqlite3.h>

#include "buf.h"
#include "cache.h"
#include "entries.h"
#include "line.h"
#include "undo.h"
#include "vec.h"

#define ID "0123456789abcdef"
#define MEMORY ":memory:"
#define MAX_TASKS 64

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

static wp_date day_of(const vec_file *v, const char *text)
{
    wp_date d;
    if (!wp_day_parse((const uint8_t *)text, strlen(text), &d))
        vec_die("%s:%ld: bad day %s", v->path, v->number, text);
    return d;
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

typedef struct state {
    wp_cache *cache;
    wp_undo_slots undo;
    char ids[MAX_TASKS][18];
    size_t count;
} state;

/* ---- what the slots hold -------------------------------------------------------------- */

typedef struct want_slot {
    char task[18];
    wp_undo_field field;
    uint8_t *before, *after;
    size_t before_len, after_len;
    wp_stamp stamp;
} want_slot;

static void parse_slot(const vec_file *v, char *text, want_slot *w)
{
    char *f[8];
    if (split(text, ',', f, 8) < 7)
        vec_die("%s:%ld: bad slot", v->path, v->number);
    snprintf(w->task, sizeof w->task, "%s", f[0]);
    w->field = field_of(f[1]);
    w->before = unhex(f[2], &w->before_len);
    w->after = unhex(f[3], &w->after_len);
    w->stamp = make_stamp(strtoll(f[4], NULL, 10), strtoll(f[5], NULL, 10), f[6]);
}

static bool slot_is(const wp_undo_slot *s, const want_slot *w)
{
    return strcmp(s->task.text, w->task) == 0 && s->field == w->field && s->stamp.l == w->stamp.l &&
           s->stamp.c == w->stamp.c && memcmp(s->stamp.d, w->stamp.d, 16) == 0 &&
           s->before_len == w->before_len && s->value.len == w->before_len + w->after_len &&
           (w->before_len == 0 || memcmp(s->value.data, w->before, w->before_len) == 0) &&
           (w->after_len == 0 ||
            memcmp(s->value.data + s->before_len, w->after, w->after_len) == 0);
}

static void free_want(want_slot *w)
{
    free(w->before);
    free(w->after);
}

static const char *const FIELD_NAMES[3] = {"place", "len", "deleted"};

static wp_err offered_with(const wp_undo_slots *undo, wp_cache *cache, const wp_id *task,
                           wp_undo_field field, wp_arena *arena, bool *offered)
{
    return wp_undo_offered(undo, cache, task, field, arena, offered);
}

static wp_err offered_call(const wp_undo_slots *undo, wp_cache *cache, const wp_id *task,
                           wp_undo_field field, bool *offered)
{
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_err e = offered_with(undo, cache, task, field, arena, offered);
    wp_arena_free(arena);
    return e;
}

/* Every slot of `u` equals the one of `w` (same pairs, same bytes), over the task ids. */
static bool undo_equal(const wp_undo_slots *a, const wp_undo_slots *b)
{
    if (a->count != b->count || wp_day_compare(a->day, b->day) != 0)
        return false;
    const wp_undo_slot *sa = (const wp_undo_slot *)a->slots.data;
    const wp_undo_slot *sb = (const wp_undo_slot *)b->slots.data;
    for (size_t i = 0; i < a->count; i++) {
        if (strcmp(sa[i].task.text, sb[i].task.text) != 0 || sa[i].field != sb[i].field ||
            sa[i].stamp.l != sb[i].stamp.l || sa[i].stamp.c != sb[i].stamp.c ||
            memcmp(sa[i].stamp.d, sb[i].stamp.d, 16) != 0 || sa[i].before_len != sb[i].before_len ||
            sa[i].value.len != sb[i].value.len ||
            (sa[i].value.len && memcmp(sa[i].value.data, sb[i].value.data, sa[i].value.len) != 0))
            return false;
    }
    return true;
}

/* Slots of `a` and `b` equal for every pair but (task, field). */
static bool undo_equal_but(const state *s, const wp_undo_slots *a, const wp_undo_slots *b,
                           const wp_id *task, wp_undo_field field)
{
    for (size_t t = 0; t <= s->count; t++) {
        wp_id id = t < s->count ? make_id(s->ids[t]) : *task;
        for (int f = 0; f < 3; f++) {
            if (strcmp(id.text, task->text) == 0 && (wp_undo_field)f == field)
                continue;
            const wp_undo_slot *x = wp_undo_find(a, &id, (wp_undo_field)f);
            const wp_undo_slot *y = wp_undo_find(b, &id, (wp_undo_field)f);
            if ((x == NULL) != (y == NULL))
                return false;
            if (x && (x->before_len != y->before_len || x->value.len != y->value.len ||
                      memcmp(x->value.data, y->value.data, x->value.len) != 0 ||
                      x->stamp.l != y->stamp.l || x->stamp.c != y->stamp.c))
                return false;
        }
    }
    return true;
}

/* ---- the cache ------------------------------------------------------------------------ */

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

/* ---- one note, also with every allocation failing in turn ------------------------------ */

static wp_err note_call(wp_undo_slots *undo, const wp_id *task, wp_undo_field field,
                        const uint8_t *before, size_t before_len, const uint8_t *after,
                        size_t after_len, const wp_stamp *stamp, bool creating, wp_arena *scratch)
{
    return wp_undo_note(undo, task, field, before, before_len, after, after_len, stamp, creating,
                        scratch);
}

static void do_note(const vec_file *v, state *s, char *text)
{
    char *f[10];
    if (split(text, ',', f, 10) != 8)
        vec_die("%s:%ld: bad note", v->path, v->number);
    wp_id task = make_id(f[0]);
    wp_undo_field field = field_of(f[1]);
    size_t bl, al;
    uint8_t *before = unhex(f[2], &bl), *after = unhex(f[3], &al);
    wp_stamp stamp = make_stamp(strtoll(f[4], NULL, 10), strtoll(f[5], NULL, 10), f[6]);
    bool creating = f[7][0] == '1';

    /* Every allocation failing in turn, on a copy: the slot is emptied, nothing else changes. */
    for (long k = 0;; k++) {
        if (k > 400)
            vec_die("%s:%ld: note still fails with allocation %ld failing", v->path, v->number, k);
        wp_undo_slots trial;
        wp_undo_init(&trial, s->undo.day);
        if (wp_undo_copy(&s->undo, &trial) != WP_ERR_OK)
            vec_die("out of memory");
        wp_arena *scratch = NULL;
        if (wp_arena_new(&scratch) != WP_ERR_OK)
            vec_die("out of memory");
        wp_buf_fail_after(k);
        wp_err e =
            note_call(&trial, &task, field, before, bl, after, al, &stamp, creating, scratch);
        wp_buf_fail_after(-1);
        wp_arena_free(scratch);
        if (e == WP_ERR_NO_MEMORY) {
            vec_check(wp_undo_find(&trial, &task, field) == NULL, v, "7.1",
                      "allocation %ld failing: the slot of %s %s is not empty", k, f[0], f[1]);
            vec_check(undo_equal_but(s, &s->undo, &trial, &task, field), v, "CONV-4",
                      "allocation %ld failing changed another slot", k);
            wp_undo_free(&trial);
            continue;
        }
        vec_check(e == WP_ERR_OK, v, "7.1", "allocation %ld failing: error %d", k, (int)e);
        wp_undo_free(&trial);
        break;
    }
    wp_arena *scratch = NULL;
    if (wp_arena_new(&scratch) != WP_ERR_OK)
        vec_die("out of memory");
    wp_err e = note_call(&s->undo, &task, field, before, bl, after, al, &stamp, creating, scratch);
    wp_arena_free(scratch);
    vec_check(e == WP_ERR_OK, v, "7.1", "wp_undo_note gave %d", (int)e);
    free(before);
    free(after);
}

/* ---- the state after a step ------------------------------------------------------------ */

static void check_state(const vec_file *v, state *s, long step)
{
    /* The slots. */
    const char *slots = vec_str(v, 5);
    want_slot want[MAX_TASKS * 3];
    size_t want_n = 0;
    if (strcmp(slots, "-") != 0) {
        char *copy = dup_text(slots);
        for (char *p = copy; p;) {
            char *next = strchr(p, ';');
            if (next)
                *next++ = '\0';
            if (want_n == MAX_TASKS * 3)
                vec_die("%s:%ld: too many slots", v->path, v->number);
            parse_slot(v, p, &want[want_n++]);
            p = next;
        }
        free(copy);
    }
    vec_check(s->undo.count == want_n, v, "7.1", "%zu slots, want %zu", s->undo.count, want_n);
    const char *offered = vec_str(v, 6);
    for (size_t t = 0; t <= s->count; t++) {
        /* The last round asks for a task the sequence never made. */
        wp_id task = make_id(t < s->count ? s->ids[t] : "t00000000000000e0");
        for (int f = 0; f < 3; f++) {
            const wp_undo_slot *slot = wp_undo_find(&s->undo, &task, (wp_undo_field)f);
            const want_slot *w = NULL;
            for (size_t i = 0; i < want_n; i++)
                if (strcmp(want[i].task, task.text) == 0 && (int)want[i].field == f)
                    w = &want[i];
            if (!w) {
                vec_check(slot == NULL, v, "7.1", "step %ld: %s %s has a slot", step, task.text,
                          FIELD_NAMES[f]);
            } else if (!slot) {
                vec_check(false, v, "7.1", "step %ld: %s %s has no slot", step, task.text,
                          FIELD_NAMES[f]);
            } else {
                vec_check(slot_is(slot, w), v, "7.1", "step %ld: the slot of %s %s differs", step,
                          task.text, FIELD_NAMES[f]);
            }
            /* 7.2 */
            char key[40];
            snprintf(key, sizeof key, "%s,%s", task.text, FIELD_NAMES[f]);
            bool want_offer = false;
            if (strcmp(offered, "-") != 0) {
                char *copy = dup_text(offered);
                for (char *p = copy; p;) {
                    char *next = strchr(p, ';');
                    if (next)
                        *next++ = '\0';
                    want_offer = want_offer || strcmp(p, key) == 0;
                    p = next;
                }
                free(copy);
            }
            for (int preset = 0; preset < 2; preset++) {
                bool got = preset;
                wp_err e = offered_call(&s->undo, s->cache, &task, (wp_undo_field)f, &got);
                vec_check(e == WP_ERR_OK && got == want_offer, v, "7.2",
                          "step %ld: undo of %s is offered %d (error %d), want %d", step, key, got,
                          (int)e, want_offer);
            }
            if (slot && step % 5 == 0) {
                /* Every allocation failing in turn: *offered untouched. */
                for (long k = 0;; k++) {
                    if (k > 400)
                        vec_die("offered still fails with allocation %ld failing", k);
                    bool got = !want_offer;
                    wp_arena *arena = NULL;
                    if (wp_arena_new(&arena) != WP_ERR_OK)
                        vec_die("out of memory");
                    wp_buf_fail_after(k);
                    wp_err e =
                        offered_with(&s->undo, s->cache, &task, (wp_undo_field)f, arena, &got);
                    wp_buf_fail_after(-1);
                    wp_arena_free(arena);
                    if (e == WP_ERR_NO_MEMORY) {
                        vec_check(got == !want_offer, v, "CONV-4",
                                  "offered: allocation %ld failing changed *offered", k);
                        continue;
                    }
                    vec_check(e == WP_ERR_OK && got == want_offer, v, "7.2",
                              "offered with allocation %ld failing gave %d (error %d)", k, got,
                              (int)e);
                    break;
                }
            }
        }
    }
    /* Sorted by (task text, field) (D-M4-3). */
    const wp_undo_slot *arr = (const wp_undo_slot *)s->undo.slots.data;
    for (size_t i = 1; i < s->undo.count; i++) {
        int c = memcmp(arr[i - 1].task.text, arr[i].task.text, 17);
        vec_check(c < 0 || (c == 0 && arr[i - 1].field < arr[i].field), v, "7.1",
                  "step %ld: the slots are not sorted at %zu", step, i);
    }
    for (size_t i = 0; i < want_n; i++)
        free_want(&want[i]);
}

/* copy equals original and is independent. */
static void check_copy(const vec_file *v, state *s)
{
    wp_undo_slots copy;
    wp_undo_init(&copy, s->undo.day);
    wp_err e = wp_undo_copy(&s->undo, &copy);
    vec_check(e == WP_ERR_OK && undo_equal(&s->undo, &copy), v, "7.4", "copy differs (error %d)",
              (int)e);
    if (e != WP_ERR_OK) {
        wp_undo_free(&copy);
        return;
    }
    const wp_undo_slot *first = s->undo.count ? (const wp_undo_slot *)s->undo.slots.data : NULL;
    if (first) {
        wp_id task = first->task;
        wp_undo_field field = first->field;
        wp_undo_remove(&copy, &task, field);
        vec_check(wp_undo_find(&copy, &task, field) == NULL, v, "7.3", "remove left the slot");
        vec_check(wp_undo_find(&s->undo, &task, field) != NULL && copy.count + 1 == s->undo.count,
                  v, "7.4", "removing from the copy removed from the original");
        wp_undo_expire(&copy, (wp_date){1970, 1, 1});
        vec_check(copy.count == 0 && s->undo.count > 0, v, "7.4",
                  "expiring the copy emptied the original");
    }
    wp_undo_free(&copy);
}

static void check_copy_failure(const vec_file *v, const state *s)
{
    if (s->undo.count == 0)
        return;
    for (long k = 0;; k++) {
        if (k > 400)
            vec_die("copy still fails with allocation %ld failing", k);
        wp_undo_slots to;
        wp_undo_init(&to, s->undo.day);
        wp_buf_fail_after(k);
        wp_err e = wp_undo_copy(&s->undo, &to);
        wp_buf_fail_after(-1);
        if (e == WP_ERR_NO_MEMORY) {
            vec_check(to.count == 0 && to.slots.data == NULL && to.slots.len == 0, v, "CONV-4",
                      "copy with allocation %ld failing: *to is not empty", k);
            wp_undo_free(&to);
            continue;
        }
        vec_check(e == WP_ERR_OK && undo_equal(&s->undo, &to), v, "7.4",
                  "copy with allocation %ld failing: error %d", k, (int)e);
        wp_undo_free(&to);
        break;
    }
}

/* A cache that cannot be read: WP_ERR_CACHE with *offered untouched (7.2). */
static void check_cache_error(const vec_file *v, state *s)
{
    const wp_undo_slot *slot = s->undo.count ? (const wp_undo_slot *)s->undo.slots.data : NULL;
    if (!slot)
        return;
    wp_id task = slot->task;
    wp_undo_field field = slot->field;
    char *msg = NULL;
    if (sqlite3_exec(wp_cache_db(s->cache), "DROP TABLE entries", NULL, NULL, &msg) != SQLITE_OK)
        vec_die("cannot drop the entries: %s", msg ? msg : "?");
    for (int preset = 0; preset < 2; preset++) {
        bool got = preset;
        wp_err e = offered_call(&s->undo, s->cache, &task, field, &got);
        vec_check(e == WP_ERR_CACHE && got == (bool)preset, v, "1.9",
                  "a cache without its entries: error %d, offered %d", (int)e, got);
    }
}

/* ---- the rows ------------------------------------------------------------------------- */

static void start_seq(const vec_file *v, state *s)
{
    if (s->cache) {
        wp_cache_close(s->cache);
        wp_undo_free(&s->undo);
    }
    s->cache = NULL;
    if (wp_cache_create(MEMORY, ID, NULL, &s->cache) != WP_ERR_OK || !s->cache)
        vec_die("cannot make the cache");
    wp_undo_init(&s->undo, day_of(v, vec_str(v, 1)));
    vec_check(s->undo.count == 0 &&
                  wp_undo_find(&s->undo, &(wp_id){"t00000000000000a1"}, WP_UNDO_LENGTH) == NULL,
              v, "7.4", "a new wp_undo_slots is not empty");
    s->count = 0;
    const char *tasks = vec_str(v, 2);
    if (strcmp(tasks, "-") != 0) {
        char *copy = dup_text(tasks), *f[MAX_TASKS];
        int n = split(copy, ',', f, MAX_TASKS);
        for (int i = 0; i < n; i++) {
            if (strlen(f[i]) != 17)
                vec_die("%s:%ld: bad task id", v->path, v->number);
            memcpy(s->ids[s->count++], f[i], 18);
        }
        free(copy);
    }
}

static void run_step(const vec_file *v, state *s, long step)
{
    /* 7.4, 9.1: a new local date empties every slot, and the array keeps its capacity. */
    wp_date day = day_of(v, vec_str(v, 4));
    size_t cap = s->undo.slots.cap;
    bool changed = wp_day_compare(day, s->undo.day) != 0;
    size_t count_before = s->undo.count;
    wp_undo_expire(&s->undo, day);
    vec_check(wp_day_compare(s->undo.day, day) == 0, v, "9.1", "the day is not today");
    if (changed)
        vec_check(s->undo.count == 0 && s->undo.slots.cap == cap, v, "7.4",
                  "a new date left %zu slots (cap %zu, was %zu)", s->undo.count, s->undo.slots.cap,
                  cap);
    else
        vec_check(s->undo.count == count_before, v, "7.4", "the same date emptied the slots");

    /* The offer an Undo is tapped on. */
    char *undo_text = dup_text(vec_str(v, 3));
    char *uf[6] = {0};
    bool have_undo = strcmp(undo_text, "-") != 0;
    if (have_undo) {
        if (split(undo_text, ',', uf, 6) != 4)
            vec_die("%s:%ld: bad undo", v->path, v->number);
        wp_id task = make_id(uf[0]);
        bool got = false;
        wp_err e = offered_call(&s->undo, s->cache, &task, field_of(uf[1]), &got);
        vec_check(e == WP_ERR_OK && got == (uf[2][0] == '1'), v, "7.2",
                  "before the Undo: offered %d, want %s", got, uf[2]);
    }
    apply_line(v, s->cache, vec_str(v, 1));
    const char *notes = vec_str(v, 2);
    if (strcmp(notes, "-") != 0) {
        char *copy = dup_text(notes);
        for (char *p = copy; p;) {
            char *next = strchr(p, ';');
            if (next)
                *next++ = '\0';
            do_note(v, s, p);
            p = next;
        }
        free(copy);
    }
    if (have_undo) {
        wp_id task = make_id(uf[0]);
        wp_undo_field field = field_of(uf[1]);
        if (uf[3][0] == '1')
            wp_undo_remove(&s->undo, &task, field);
    }
    free(undo_text);
    check_state(v, s, step);
    if (step % 4 == 0)
        check_copy(v, s);
}

/* 7.4: a slot goes once the clock is WP_UNDO_MS past its stamp's l
   (wp_undo_expire_old), and wp_undo_next_expiry says when the next goes. */
static void check_ageing(void)
{
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_undo_slots u;
    wp_undo_init(&u, (wp_date){2026, 12, 10});
    vec_check(wp_undo_next_expiry(&u) == INT64_MAX, NULL, "7.4", "next expiry with no slot");
    const char *ids[3] = {"t0000000000000003", "t0000000000000001", "t0000000000000002"};
    const int64_t ls[3] = {5000, 1000, 1000};
    for (int i = 0; i < 3; i++) {
        wp_id task = make_id(ids[i]);
        wp_stamp stamp = {ls[i], 0, "0123456789abcdef"};
        vec_check(wp_undo_note(&u, &task, i == 2 ? WP_UNDO_DELETED : WP_UNDO_LENGTH,
                               (const uint8_t *)"0", 1, (const uint8_t *)"30", 2, &stamp, false,
                               arena) == WP_ERR_OK,
                  NULL, "7.1", "note");
    }
    vec_check(u.count == 3 && wp_undo_next_expiry(&u) == 1000 + WP_UNDO_MS, NULL, "7.4",
              "next expiry is the least l + WP_UNDO_MS");
    wp_undo_expire_old(&u, 1000 + WP_UNDO_MS - 1);
    vec_check(u.count == 3, NULL, "7.4", "a slot went before its time");
    wp_undo_expire_old(&u, 1000 + WP_UNDO_MS);
    wp_id left = make_id(ids[0]);
    vec_check(u.count == 1 && wp_undo_find(&u, &left, WP_UNDO_LENGTH) != NULL &&
                  wp_undo_next_expiry(&u) == 5000 + WP_UNDO_MS,
              NULL, "7.4", "the two slots of l 1000 did not go, or the other did");
    wp_undo_expire_old(&u, 0); /* the clock went back: nothing goes */
    vec_check(u.count == 1, NULL, "7.4", "a slot went when the clock went back");
    wp_undo_expire_old(&u, INT64_C(1) << 52);
    vec_check(u.count == 0 && u.slots.len == 0 && wp_undo_next_expiry(&u) == INT64_MAX, NULL, "7.4",
              "the last slot did not go");
    wp_undo_free(&u);
    wp_arena_free(arena);
}

/* 7.1 for PLACE: the slot is emptied when both values are null or both are places on the same day
   (a value without a `day` member counts as null), and set when the days differ, or one is null. */
static void check_place_days(void)
{
    static const struct {
        const char *before, *after;
        bool slot;
    } cases[] = {
        {"null", "null", false},
        {"{\"part\":1}", "{\"part\":2}", false},               /* neither has a day */
        {"null", "{\"day\":\"2026-12-09\",\"part\":1}", true}, /* one has none */
        {"{\"day\":\"2026-12-09\"}", "{\"part\":1}", true},    /* the other has none */
        {"{\"day\":\"2026-12-09\"}", "{\"day\":\"2026-12-09\",\"x\":1}", false}, /* same day */
        {"{\"day\":\"2026-12-09\"}", "{\"day\":\"2026-12-10\"}", true}, /* same length, differs */
        {"{\"day\":\"2026-12-09\"}", "{\"day\":\"2026-12-9\"}", true},  /* lengths differ */
        {"{\"dax\":\"a\",\"day\":\"2026-12-09\"}", "{\"day\":\"2026-12-09\"}",
         false}, /* "dax" is no day */
        {"{\"dax\":\"2026-12-09\"}", "{\"day\":\"2026-12-09\"}", true},
    };
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_id task = make_id("t0000000000000001");
    wp_stamp stamp = {1000, 0, "0123456789abcdef"};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        wp_undo_slots u;
        wp_undo_init(&u, (wp_date){2026, 12, 9});
        wp_err e = wp_undo_note(&u, &task, WP_UNDO_PLACE, (const uint8_t *)cases[i].before,
                                strlen(cases[i].before), (const uint8_t *)cases[i].after,
                                strlen(cases[i].after), &stamp, false, arena);
        vec_check(
            e == WP_ERR_OK && (wp_undo_find(&u, &task, WP_UNDO_PLACE) != NULL) == cases[i].slot,
            NULL, "7.1", "place %s -> %s: error %d, slot %d, want %d", cases[i].before,
            cases[i].after, (int)e, wp_undo_find(&u, &task, WP_UNDO_PLACE) != NULL, cases[i].slot);
        wp_undo_free(&u);
    }
    wp_arena_free(arena);
}

/* 7.2: a slot whose field the cache has no entry for is not offered. */
static void check_offered_without_entry(void)
{
    wp_cache *cache = NULL;
    if (wp_cache_create(MEMORY, ID, NULL, &cache) != WP_ERR_OK || !cache)
        vec_die("cannot make the cache");
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_undo_slots u;
    wp_undo_init(&u, (wp_date){2026, 12, 9});
    wp_id task = make_id("t0000000000000001");
    wp_stamp stamp = {1000, 0, "0123456789abcdef"};
    if (wp_undo_note(&u, &task, WP_UNDO_LENGTH, (const uint8_t *)"0", 1, (const uint8_t *)"30", 2,
                     &stamp, false, arena) != WP_ERR_OK)
        vec_die("out of memory");
    bool offered = true;
    wp_err e = wp_undo_offered(&u, cache, &task, WP_UNDO_LENGTH, arena, &offered);
    vec_check(e == WP_ERR_OK && !offered, NULL, "7.2", "offered without an entry: %d, %d", (int)e,
              (int)offered);
    wp_undo_free(&u);
    wp_arena_free(arena);
    wp_cache_close(cache);
}

static void check_basics(void)
{
    vec_check(strcmp(wp_undo_field_name(WP_UNDO_PLACE), "place") == 0 &&
                  strcmp(wp_undo_field_name(WP_UNDO_LENGTH), "len") == 0 &&
                  strcmp(wp_undo_field_name(WP_UNDO_DELETED), "deleted") == 0,
              NULL, "7.1", "field names");
    wp_undo_slots u;
    wp_buf_fail_after(0); /* init allocates nothing */
    wp_undo_init(&u, (wp_date){2026, 12, 9});
    wp_buf_fail_after(-1);
    vec_check(u.count == 0 && u.slots.data == NULL, NULL, "7.4", "init allocated or is not empty");
    wp_undo_expire(&u, (wp_date){2026, 12, 10});
    vec_check(u.count == 0 && wp_day_compare(u.day, (wp_date){2026, 12, 10}) == 0, NULL, "9.1",
              "expire of an empty wp_undo_slots");
    wp_undo_slots c;
    wp_undo_init(&c, (wp_date){2026, 12, 9});
    vec_check(wp_undo_copy(&u, &c) == WP_ERR_OK && c.count == 0, NULL, "7.4", "copy of empty");
    wp_undo_free(&c);
    wp_undo_free(&u);
    wp_undo_free(NULL);
    check_ageing();
    check_place_days();
    check_offered_without_entry();
}

int main(int argc, char **argv)
{
    check_basics();
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "undo.tsv"));
    state s;
    memset(&s, 0, sizeof s);
    long seqs = 0, steps = 0, step_in_seq = 0;
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        if (strcmp(kind, "seq") == 0) {
            if (s.cache) {
                check_copy_failure(&v, &s);
                check_cache_error(&v, &s);
            }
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
    if (s.cache) {
        check_copy_failure(NULL, &s);
        check_cache_error(NULL, &s);
        wp_cache_close(s.cache);
        wp_undo_free(&s.undo);
    }
    vec_check(seqs > 100 && steps > 2000, NULL, "7.1", "%ld sequences, %ld steps", seqs, steps);
    return vec_done("undo");
}
