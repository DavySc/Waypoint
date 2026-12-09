// covers: 1.14, 4.1, 4.2, 4.4, 10.2, 10.6, 10.7
/* Checks of WO-3.10 (core/src/screen.h) against harness/vectors screen.tsv: wp_screen_build on a
   state the reference's Install.screen() (reference/screen.py) shows, serialised with
   screen_json.h and compared as text with the reference's screen() under the M3 projection of
   docs/PLAN.md H13b (later features off; day line, undo lines, panel, note, question, timer and
   undo parts of a card dropped; texts up to their first U+0000).  A row is
     screen LINES UI DIRTY UNAVAILABLE FOLDER_ERROR N NOW FOLDER JSON
   LINES the lines of the snapshot (hex joined by ';') applied to a cache; UI "view,day,task" ("-":
   no task view; the state after the refresh of 0.7 and 10.7, as the caller of wp_screen_build
   leaves it); DIRTY the dirty fields "kind:item:index:contenthex" joined by ';'; UNAVAILABLE and
   FOLDER_ERROR "0"|"1" (store->unavailable, store->folder_error); N the damaged-line count of 1.9
   in the cache; NOW the device's clock reading (wp_screen_in.now is wp_hlc_now of it, and
   clock_in_range says whether it was 0 <= t < 2^53); FOLDER the folder as hex; JSON the expected
   text.
   Each row also checks that every member screen_json.h leaves out is zero as waypoint.h says, that
   the screen points into the arena only (the snapshot is freed and store->arena reset before it
   is read again), and, on every third row, every allocation failing in turn.  Then the direct
   checks: a cache that cannot be read (1.9, 1.11: WP_ERR_CACHE, in Settings only), and a task
   view of a task that is not visible (a programmer error: WP_ASSERT, where fork exists).
   screen_test VECTOR_DIR [CACHE_DIR] */
#define _POSIX_C_SOURCE 200809L
#include <inttypes.h>
#include <sqlite3.h>

#include "buf.h"
#include "cache.h"
#include "entries.h"
#include "fields.h"
#include "hlc.h"
#include "items.h"
#include "line.h"
#include "screen.h"
#include "screen_json.h"
#include "store.h"
#include "vec.h"

#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif

#define ID "0123456789abcdef"

static const char *kind_name[] = {"title",       "length",      "step_title",  "budget",
                                  "create_task", "create_todo", "create_step", "minutes_spent"};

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

/* ---- The state of a row ------------------------------------------------------------------ */

static const char *db_dir;
static long db_serial;

typedef struct state {
    wp_store store;
    wp_cache *cache;
    wp_items items;
    wp_ui ui;
    wp_fields fields;
    char *lines;
    char path[4096];
} state;

static void apply_hex(wp_cache *cache, wp_arena *arena, const uint8_t *line, size_t len,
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

static void state_close(state *s)
{
    if (!s->lines)
        return;
    wp_fields_free(&s->fields);
    wp_items_free(&s->items);
    wp_arena_free(s->store.arena);
    wp_buf_free(&s->store.folder);
    wp_cache_close(s->cache);
    remove(s->path);
    free(s->lines);
    s->lines = NULL;
}

/* A fresh cache holding `lines`, when they are not the ones it holds. */
static void state_cache(state *s, const char *lines, const vec_file *v)
{
    if (s->lines && strcmp(s->lines, lines) == 0)
        return;
    state_close(s);
    snprintf(s->path, sizeof s->path, "%s/screen_test-%ld.sqlite", db_dir, db_serial++);
    remove(s->path);
    memset(&s->store, 0, sizeof s->store);
    if (wp_cache_create(s->path, ID, NULL, &s->cache) != WP_ERR_OK || !s->cache)
        vec_die("cannot make the cache at %s", s->path);
    s->store.cache = s->cache;
    s->store.cache_serial = 1;
    wp_buf_init(&s->store.folder);
    if (wp_arena_new(&s->store.arena) != WP_ERR_OK)
        vec_die("out of memory");
    if (strcmp(lines, "-") != 0) {
        char *copy = dup_text(lines);
        for (char *p = copy; p;) {
            char *next = strchr(p, ';');
            if (next)
                *next++ = '\0';
            size_t len;
            uint8_t *line = unhex(p, &len);
            apply_hex(s->cache, s->store.arena, line, len, v);
            free(line);
            p = next;
        }
        free(copy);
    }
    s->lines = dup_text(lines);
    wp_items_init(&s->items);
    wp_fields_init(&s->fields);
}

static void set_ui(wp_ui *ui, const char *text)
{
    char *copy = dup_text(text);
    char *view = copy, *day = strchr(copy, ','), *task;
    if (!day)
        vec_die("bad ui %s", text);
    *day++ = '\0';
    task = strchr(day, ',');
    if (!task)
        vec_die("bad ui %s", text);
    *task++ = '\0';
    memset(ui, 0, sizeof *ui);
    ui->view = strcmp(view, "day") == 0    ? WP_VIEW_DAY
               : strcmp(view, "todo") == 0 ? WP_VIEW_TODO
                                           : WP_VIEW_SETTINGS;
    if (!wp_day_parse((const uint8_t *)day, strlen(day), &ui->day))
        vec_die("bad ui day %s", day);
    if (strcmp(task, "-") != 0) {
        ui->task_open = true;
        memcpy(ui->task.text, task, 18);
    }
    free(copy);
}

static wp_fields_slot *slot_of(wp_fields *f, wp_field field)
{
    switch (field.kind) {
    case WP_FIELD_TITLE:
    case WP_FIELD_LENGTH:
    case WP_FIELD_STEP_TITLE:
    case WP_FIELD_BUDGET:
        return &f->existing;
    case WP_FIELD_CREATE_TASK:
        return &f->create_task[field.index];
    case WP_FIELD_CREATE_TODO:
        return &f->create_todo;
    case WP_FIELD_CREATE_STEP:
        return &f->create_step;
    case WP_FIELD_MINUTES_SPENT:
        return &f->minutes_spent;
    }
    vec_die("bad field kind");
    return NULL;
}

static wp_field parse_field(const char *text)
{
    char *copy = dup_text(text);
    char *kind = copy, *item = strchr(copy, ':');
    if (!item)
        vec_die("bad field %s", text);
    *item++ = '\0';
    char *index = strchr(item, ':');
    if (!index)
        vec_die("bad field %s", text);
    *index++ = '\0';
    wp_field f;
    memset(&f, 0, sizeof f);
    bool found = false;
    for (int k = 0; k < 8; k++)
        if (strcmp(kind, kind_name[k]) == 0) {
            f.kind = (wp_field_kind)k;
            found = true;
        }
    if (!found)
        vec_die("bad field kind %s", kind);
    if (strcmp(item, "-") != 0) {
        if (strlen(item) != 17)
            vec_die("bad field item %s", item);
        memcpy(f.item.text, item, 18);
    }
    f.index = atoi(index);
    free(copy);
    return f;
}

/* The dirty fields of the row into fresh slots. */
static void fields_load(wp_fields *f, const char *text)
{
    wp_fields_free(f);
    wp_fields_init(f);
    if (strcmp(text, "-") == 0)
        return;
    char *copy = dup_text(text);
    for (char *p = copy; p;) {
        char *next = strchr(p, ';');
        if (next)
            *next++ = '\0';
        char *hex = strrchr(p, ':');
        if (!hex)
            vec_die("bad dirty field %s", p);
        *hex++ = '\0';
        wp_field field = parse_field(p);
        wp_fields_slot *slot = slot_of(f, field);
        if (slot->dirty)
            vec_die("two dirty fields in one slot: %s", p);
        size_t len;
        uint8_t *content = unhex(hex, &len);
        slot->dirty = true;
        slot->field = field;
        if (len && wp_buf_append(&slot->content, content, len) != WP_ERR_OK)
            vec_die("out of memory");
        free(content);
        p = next;
    }
    free(copy);
}

/* N of 1.9 in the cache. */
static void set_damaged(state *s, long long n)
{
    if (wp_cache_begin(s->cache) != WP_ERR_OK || wp_cache_set_damaged(s->cache, n) != WP_ERR_OK ||
        wp_cache_commit(s->cache) != WP_ERR_OK)
        vec_die("cannot set N");
}

/* ---- The checks of a row ----------------------------------------------------------------------- */

static void garbage(wp_screen *out)
{
    memset(out, 0xA5, sizeof *out); /* the function must write every member */
}

static void check_same(const vec_file *v, const char *what, const wp_screen *scr, const char *want)
{
    const char *unset = screen_unset(scr);
    vec_check(unset == NULL, v, "10.2", "%s: a member that must be zero is not: %s", what,
              unset ? unset : "");
    wp_buf got;
    wp_buf_init(&got);
    screen_json(&got, scr);
    vec_check(strcmp((const char *)got.data, want) == 0, v, "10.7",
              "%s: the screen is not the reference's\n  got  %s\n  want %s", what,
              (const char *)got.data, want);
    wp_buf_free(&got);
}

static void row(const vec_file *v, long number)
{
    static state s;
    wp_screen_in in;
    memset(&in, 0, sizeof in);
    /* The fields of the row: 0 "screen" 1 LINES 2 UI 3 DIRTY 4 UNAVAILABLE 5 FOLDER_ERROR 6 N 7 NOW
       8 FOLDER 9 JSON. */
    state_cache(&s, vec_str(v, 1), v);
    set_damaged(&s, vec_int(v, 6));
    set_ui(&s.ui, vec_str(v, 2));
    fields_load(&s.fields, vec_str(v, 3));
    s.store.unavailable = strcmp(vec_str(v, 4), "1") == 0;
    s.store.folder_error = strcmp(vec_str(v, 5), "1") == 0;
    size_t flen;
    uint8_t *folder = unhex(vec_str(v, 8), &flen);
    wp_buf_clear(&s.store.folder);
    if ((flen && wp_buf_append(&s.store.folder, folder, flen) != WP_ERR_OK) ||
        wp_buf_terminate(&s.store.folder) != WP_ERR_OK)
        vec_die("out of memory");
    free(folder);
    wp_items_free(&s.items);
    wp_items_init(&s.items);
    if (wp_items_get(&s.items, &s.store) != WP_ERR_OK)
        vec_die("%s:%ld: wp_items_get failed", v->path, v->number);
    long long reading = vec_int(v, 7);
    in.store = &s.store;
    in.ui = &s.ui;
    in.fields = &s.fields;
    in.items = &s.items;
    in.now = wp_hlc_now(reading);
    in.clock_in_range = reading >= 0 && reading < ((long long)1 << 53);
    const char *want = vec_str(v, 9);

    wp_arena *arena;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_screen out;
    garbage(&out);
    wp_err e = wp_screen_build(&in, arena, &out);
    vec_check(e == WP_ERR_OK, v, "10.2", "wp_screen_build gave error %d", (int)e);
    if (e == WP_ERR_OK) {
        check_same(v, "build", &out, want);
        /* The screen points into the arena only: free the snapshot and reset the store's scratch
           arena, then read it again (ASan sees a pointer into either). */
        wp_items_free(&s.items);
        wp_items_init(&s.items);
        wp_arena_reset(s.store.arena);
        check_same(v, "after the snapshot was freed", &out, want);
    }
    wp_arena_free(arena);

    /* Every allocation failing in turn, on every third row: an error, or the same screen. */
    if (number % 3 == 0 && e == WP_ERR_OK) {
        if (wp_items_get(&s.items, &s.store) != WP_ERR_OK)
            vec_die("%s:%ld: wp_items_get failed", v->path, v->number);
        in.items = &s.items;
        if (wp_arena_new(&arena) != WP_ERR_OK)
            vec_die("out of memory");
        bool done = false;
        for (long k = 0; k < 5000 && !done; k++) {
            wp_arena_reset(arena);
            garbage(&out);
            wp_buf_fail_after(k);
            e = wp_screen_build(&in, arena, &out);
            wp_buf_fail_after(-1);
            vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, v, "10.2",
                      "allocation %ld failing: error %d", k, (int)e);
            if (e == WP_ERR_OK) {
                check_same(v, "sweep", &out, want);
                done = true;
            } else if (e != WP_ERR_NO_MEMORY) {
                done = true;
            }
        }
        vec_check(done, v, "10.2", "still fails with 5000 allocations allowed");
        wp_arena_free(arena);
    }
}

/* ---- Direct checks ------------------------------------------------------------------------------ */

static void direct_state(state *s, wp_screen_in *in, const char *lines_hex, const char *ui)
{
    vec_file v = {.path = "(direct)", .number = 0};
    state_cache(s, lines_hex, &v);
    set_ui(&s->ui, ui);
    wp_fields_free(&s->fields);
    wp_fields_init(&s->fields);
    s->store.unavailable = false;
    s->store.folder_error = false;
    wp_buf_clear(&s->store.folder);
    wp_buf_append_str(&s->store.folder, "/f");
    wp_buf_terminate(&s->store.folder);
    wp_items_free(&s->items);
    wp_items_init(&s->items);
    if (wp_items_get(&s->items, &s->store) != WP_ERR_OK)
        vec_die("wp_items_get failed");
    memset(in, 0, sizeof *in);
    in->store = &s->store;
    in->ui = &s->ui;
    in->fields = &s->fields;
    in->items = &s->items;
    in->now = 1800000000000;
    in->clock_in_range = true;
}

/* 1.9, 1.11: N and (L, C) are read in Settings, and a cache that cannot be read is WP_ERR_CACHE;
   the Day and To-do views do not read them. */
static void test_cache_error(void)
{
    static const char *drop[] = {"entries", "meta"};
    for (int d = 0; d < 2; d++) {
        for (int view = 0; view < 3; view++) {
            static state s;
            wp_screen_in in;
            char ui[64];
            snprintf(ui, sizeof ui, "%s,2026-12-08,-",
                     view == 0   ? "day"
                     : view == 1 ? "todo"
                                 : "settings");
            /* A line, so that L is not 0: a task with a title. */
            direct_state(&s, &in, "-", ui);
            char *msg = NULL;
            char sql[64];
            snprintf(sql, sizeof sql, "DROP TABLE %s", drop[d]);
            if (sqlite3_exec(wp_cache_db(s.cache), sql, NULL, NULL, &msg) != SQLITE_OK)
                vec_die("cannot drop %s: %s", drop[d], msg ? msg : "?");
            wp_arena *arena;
            if (wp_arena_new(&arena) != WP_ERR_OK)
                vec_die("out of memory");
            wp_screen out;
            garbage(&out);
            wp_err e = wp_screen_build(&in, arena, &out);
            if (view == 2)
                vec_check(e == WP_ERR_CACHE, NULL, d == 0 ? "1.14" : "1.9",
                          "Settings with the %s table gone: error %d, want WP_ERR_CACHE", drop[d],
                          (int)e);
            else
                vec_check(e == WP_ERR_OK, NULL, "10.2",
                          "the %s view with the %s table gone: error %d (only Settings reads it)",
                          view == 0 ? "Day" : "To-do", drop[d], (int)e);
            wp_arena_free(arena);
            state_close(&s);
        }
    }
}

#ifndef _WIN32
/* WO-3.10 requirement 7: a task view of a task that is not a visible task of the snapshot is a
   programmer error (the caller refreshes before): WP_ASSERT, which aborts. */
static void test_assert(const char *ui)
{
    fflush(NULL);
    pid_t pid = fork();
    if (pid < 0)
        vec_die("fork failed");
    if (pid == 0) {
        if (!freopen("/dev/null", "w", stderr)) /* the assertion's message is expected */
            _exit(4);
        static state s;
        wp_screen_in in;
        direct_state(&s, &in, "-", ui);
        wp_arena *arena;
        if (wp_arena_new(&arena) != WP_ERR_OK)
            _exit(3);
        wp_screen out;
        wp_screen_build(&in, arena, &out);
        _exit(0); /* it returned: no assertion */
    }
    int status = 0;
    if (waitpid(pid, &status, 0) != pid)
        vec_die("waitpid failed");
    vec_check(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT, NULL, "10.7",
              "wp_screen_build of a task view of an unknown task (%s) did not assert (status %d)",
              ui, status);
}
#endif

int main(int argc, char **argv)
{
    db_dir = argc > 2 ? argv[2] : argv[1];
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "screen.tsv"));
    long rows = 0;
    while (vec_next(&v)) {
        if (strcmp(vec_str(&v, 0), "screen") != 0)
            vec_die("%s:%ld: unknown row kind %s", v.path, v.number, vec_str(&v, 0));
        row(&v, ++rows);
    }
    vec_check(rows > 400, NULL, "10.2", "%ld rows", rows);
    test_cache_error();
#ifndef _WIN32
    test_assert("day,2026-12-08,t00000000000000aa");
    test_assert("settings,2026-12-08,s0000000000000001");
#endif
    return vec_done("screen");
}
