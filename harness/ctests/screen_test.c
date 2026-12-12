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
   WO-4.07 (WP_HAS_M4_SCREEN, set by CMake once screen.c shows the M4 parts): the rows above are
   built with an empty set of undo slots and a "today" and compared as before (the M3 projection,
   the M4 members held to what they can be there), and rows
     screen4 LINES UI DIRTY UNAVAILABLE FOLDER_ERROR N NOW FOLDER TODAY SLOTS JSON
   (screen.tsv, from reference/screen.py with offers, undo and the panel on, the M4 projection of
   docs/PLAN.md H13c in screen_json.h screen_json_m4) are built the same way: UI is
   "view,day,task,panel[,days[,unfolded]]" (the state after the refresh; the unfolded cards of
   10.7 as task ids joined by '+', docs/PLAN.md D-S-5), TODAY the local date wp_screen_in.today
   carries, SLOTS the undo slots "task,field,beforehex,afterhex,l,c,d,creating" joined by ';'
   (wp_undo_note, as the edit helper calls it).  They cover 5.2-5.5 and 7.5; the slots are freed
   before the screen is read again (it points into the arena only).  Then the direct checks gain: a
   panel open with no offer (WP_ASSERT, D-M4-9), and the Day view needing the cache for this
   install's run (1.9: WP_ERR_CACHE propagates).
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
#include "undo.h"
#include "vec.h"

#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif

#define ID "0123456789abcdef"

static const char *kind_name[] = {"title",       "length",      "step_title",  "budget",
                                  "create_task", "create_todo", "create_step", "minutes_spent",
                                  "add_title",   "add_length",  "add_step"};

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
    memcpy(s->store.install_id, ID, sizeof ID); /* this install's run is read (D-M4-2) */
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
    /* The optional fourth field of a screen4 row: "0", "1" (the panel of the first day) or the
       panel's day; the optional fifth: the number of days shown (D-V-1), else 1. */
    char *panel = strchr(task, ',');
    if (panel)
        *panel++ = '\0';
    char *count = panel ? strchr(panel, ',') : NULL;
    if (count)
        *count++ = '\0';
    char *unfolded = count ? strchr(count, ',') : NULL; /* folds_load reads it */
    if (unfolded)
        *unfolded = '\0';
    memset(ui, 0, sizeof *ui);
    ui->day_count = count ? atoi(count) : 1;
    ui->panel = panel && strcmp(panel, "0") != 0;
    ui->view = strcmp(view, "day") == 0    ? WP_VIEW_DAY
               : strcmp(view, "todo") == 0 ? WP_VIEW_TODO
                                           : WP_VIEW_SETTINGS;
    if (!wp_day_parse((const uint8_t *)day, strlen(day), &ui->day))
        vec_die("bad ui day %s", day);
    if (ui->panel && strcmp(panel, "1") == 0)
        ui->panel_day = ui->day;
    else if (ui->panel && !wp_day_parse((const uint8_t *)panel, strlen(panel), &ui->panel_day))
        vec_die("bad panel day %s", panel);
    if (strcmp(task, "-") != 0) {
        ui->task_open = true;
        memcpy(ui->task.text, task, 18);
    }
    free(copy);
}

/* The unfolded cards (10.7) of a row: the optional sixth field of UI, task ids joined by '+'. */
static wp_folds row_folds;

static void folds_load(wp_folds *f, const char *text)
{
    wp_folds_free(f);
    wp_folds_init(f);
    const char *at = text;
    for (int commas = 0; commas < 5 && at; commas++) {
        at = strchr(at, ',');
        if (at)
            at++;
    }
    while (at && *at) {
        const char *end = strchr(at, '+');
        size_t n = end ? (size_t)(end - at) : strlen(at);
        wp_id id;
        memset(&id, 0, sizeof id);
        if (n != 17)
            vec_die("bad unfolded task in %s", text);
        memcpy(id.text, at, n);
        if (wp_folds_set(f, &id, true) != WP_ERR_OK)
            vec_die("out of memory");
        at = end ? end + 1 : NULL;
    }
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
        return &f->create_todo[field.index];
    case WP_FIELD_CREATE_STEP:
        return &f->create_step;
    case WP_FIELD_MINUTES_SPENT:
        return &f->minutes_spent;
    case WP_FIELD_ADD_TITLE:
        return &f->add_title;
    case WP_FIELD_ADD_LENGTH:
        return &f->add_length;
    case WP_FIELD_ADD_STEP:
        return &f->add_step;
    }
    vec_die("bad field kind");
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
    for (int k = 0; k < 11; k++)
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

static void check_same(const vec_file *v, const char *what, const wp_screen *scr, const char *want,
                       bool m4)
{
    const char *unset = m4 ? screen_unset_mode(scr, 2) : screen_unset(scr);
    vec_check(unset == NULL, v, "10.2", "%s: a member that must be zero is not: %s", what,
              unset ? unset : "");
    wp_buf got;
    wp_buf_init(&got);
    if (m4)
        screen_json_m4(&got, scr);
    else
        screen_json(&got, scr);
    vec_check(strcmp((const char *)got.data, want) == 0, v, "10.7",
              "%s: the screen is not the reference's\n  got  %s\n  want %s", what,
              (const char *)got.data, want);
    wp_buf_free(&got);
}

#ifdef WP_HAS_M4_SCREEN
static wp_date date_of(const vec_file *v, const char *text)
{
    wp_date d;
    if (!wp_day_parse((const uint8_t *)text, strlen(text), &d))
        vec_die("%s:%ld: bad day %s", v->path, v->number, text);
    return d;
}

static wp_undo_field field_of(const char *name)
{
    return strcmp(name, "place") == 0 ? WP_UNDO_PLACE
           : strcmp(name, "len") == 0 ? WP_UNDO_LENGTH
                                      : WP_UNDO_DELETED;
}

/* The slots of a screen4 row, as the edit helper makes them (7.1). */
static void slots_load(const vec_file *v, wp_undo_slots *undo, const char *text)
{
    if (strcmp(text, "-") == 0)
        return;
    char *copy = dup_text(text);
    for (char *p = copy; p;) {
        char *next = strchr(p, ';');
        if (next)
            *next++ = '\0';
        char *f[8];
        size_t n = 0;
        for (char *q = p; q && n < 8;) {
            f[n++] = q;
            char *comma = strchr(q, ',');
            if (comma)
                *comma++ = '\0';
            q = comma;
        }
        if (n != 8 || strlen(f[0]) != 17 || strlen(f[6]) != 16)
            vec_die("%s:%ld: bad slot %s", v->path, v->number, p);
        wp_id task;
        memset(&task, 0, sizeof task);
        memcpy(task.text, f[0], 17);
        size_t bl, al;
        uint8_t *before = unhex(f[2], &bl), *after = unhex(f[3], &al);
        wp_stamp stamp;
        memset(&stamp, 0, sizeof stamp);
        stamp.l = strtoll(f[4], NULL, 10);
        stamp.c = strtoll(f[5], NULL, 10);
        memcpy(stamp.d, f[6], 16);
        wp_arena *scratch;
        if (wp_arena_new(&scratch) != WP_ERR_OK)
            vec_die("out of memory");
        vec_check(wp_undo_note(undo, &task, field_of(f[1]), before, bl, after, al, &stamp,
                               f[7][0] == '1', scratch) == WP_ERR_OK,
                  v, "7.1", "wp_undo_note failed");
        wp_arena_free(scratch);
        free(before);
        free(after);
        p = next;
    }
    free(copy);
}
#endif

/* The start of today (0.1) for a clock reading, as the reference's FakeClock gives it at UTC
   offset 0 (the generator's clock): local midnight of the reading's day, replaced like a clock
   reading (wp_hlc_now). */
static int64_t today_start_of(long long reading)
{
    long long day = reading / 86400000;
    if (reading % 86400000 != 0 && reading < 0)
        day--;
    if (day > INT64_MAX / 86400000 || day < INT64_MIN / 86400000)
        return 0;
    return wp_hlc_now(day * 86400000);
}

static void row(const vec_file *v, long number)
{
    static state s;
    wp_screen_in in;
    memset(&in, 0, sizeof in);
    const bool m4 = strcmp(vec_str(v, 0), "screen4") == 0;
    /* The fields of the row: 0 "screen" 1 LINES 2 UI 3 DIRTY 4 UNAVAILABLE 5 FOLDER_ERROR 6 N 7 NOW
       8 FOLDER, then 9 JSON; a screen4 row has 9 TODAY 10 SLOTS 11 JSON. */
    const int json = m4 ? 11 : 9;
    state_cache(&s, vec_str(v, 1), v);
    set_damaged(&s, vec_int(v, 6));
    set_ui(&s.ui, vec_str(v, 2));
    folds_load(&row_folds, vec_str(v, 2));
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
    in.folds = &row_folds;
    in.fields = &s.fields;
    in.items = &s.items;
    in.now = wp_hlc_now(reading);
    in.clock_in_range = reading >= 0 && reading < ((long long)1 << 53);
    in.today_start = today_start_of(reading);
#ifdef WP_HAS_M4_SCREEN
    /* The M3 rows: no slot, a local date (the day line is not part of their projection). */
    wp_undo_slots undo;
    wp_undo_init(&undo, m4 ? date_of(v, vec_str(v, 9)) : (wp_date){2027, 1, 15});
    if (m4)
        slots_load(v, &undo, vec_str(v, 10));
    in.undo = &undo;
    in.today = undo.day;
#else
    if (m4)
        vec_die("%s:%ld: a screen4 row without the M4 screen", v->path, v->number);
#endif
    wp_suggest_state suggest; /* 4.5: page 0, nothing added (suggest_test.c checks the rest) */
    wp_suggest_state_init(&suggest, in.today);
    in.suggest = &suggest;
    const char *want = vec_str(v, json);

    wp_arena *arena;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_screen out;
    garbage(&out);
    wp_err e = wp_screen_build(&in, arena, &out);
    vec_check(e == WP_ERR_OK, v, "10.2", "wp_screen_build gave error %d", (int)e);
    if (e == WP_ERR_OK) {
        check_same(v, "build", &out, want, m4);
        /* The screen points into the arena only: free the snapshot and the slots and reset the
           store's scratch arena, then read it again (ASan sees a pointer into any of them). */
        wp_items_free(&s.items);
        wp_items_init(&s.items);
        wp_arena_reset(s.store.arena);
#ifdef WP_HAS_M4_SCREEN
        wp_undo_free(&undo);
        wp_undo_init(&undo, in.today);
#endif
        check_same(v, "after the snapshot was freed", &out, want, m4);
    }
    wp_arena_free(arena);

    /* Every allocation failing in turn, on every third row: an error, or the same screen. */
    if (number % 3 == 0 && e == WP_ERR_OK) {
        if (wp_items_get(&s.items, &s.store) != WP_ERR_OK)
            vec_die("%s:%ld: wp_items_get failed", v->path, v->number);
        in.items = &s.items;
#ifdef WP_HAS_M4_SCREEN
        if (m4)
            slots_load(v, &undo, vec_str(v, 10));
#endif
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
                check_same(v, "sweep", &out, want, m4);
                done = true;
            } else if (e != WP_ERR_NO_MEMORY) {
                done = true;
            }
        }
        vec_check(done, v, "10.2", "still fails with 5000 allocations allowed");
        wp_arena_free(arena);
    }
#ifdef WP_HAS_M4_SCREEN
    wp_undo_free(&undo);
#endif
}

/* ---- Direct checks ------------------------------------------------------------------------------ */

#ifdef WP_HAS_M4_SCREEN
static wp_undo_slots direct_undo; /* none: the direct states have no slot */
#endif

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
    folds_load(&row_folds, ui);
    in->folds = &row_folds;
    in->fields = &s->fields;
    in->items = &s->items;
    in->now = 1800000000000;
    in->clock_in_range = true;
    in->today_start = today_start_of(1800000000000);
#ifdef WP_HAS_M4_SCREEN
    wp_undo_free(&direct_undo);
    wp_undo_init(&direct_undo, (wp_date){2026, 12, 8});
    in->undo = &direct_undo;
    in->today = direct_undo.day;
    static wp_suggest_state direct_suggest; /* 4.5: page 0, nothing added */
    wp_suggest_state_init(&direct_suggest, in->today);
    in->suggest = &direct_suggest;
#endif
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
#ifdef WP_HAS_M4_SCREEN
            else if (view == 0 && d == 0)
                /* 1.9, D-M4-2: this install's run is read from the entries (5.3 leaves out the
                   task of the run), so the Day view cannot be built without them. */
                vec_check(e == WP_ERR_CACHE, NULL, "1.9",
                          "the Day view with the entries table gone: error %d, want WP_ERR_CACHE",
                          (int)e);
            else
                /* The other views and the meta table: reading the run is not one of N or (L, C);
                   an error of the cache is the only other answer (it propagates, WO-4.07 1). */
                vec_check(e == WP_ERR_OK || e == WP_ERR_CACHE, NULL, "1.9",
                          "the %s view with the %s table gone: error %d",
                          view == 0 ? "Day" : "To-do", drop[d], (int)e);
#else
            else
                vec_check(e == WP_ERR_OK, NULL, "10.2",
                          "the %s view with the %s table gone: error %d (only Settings reads it)",
                          view == 0 ? "Day" : "To-do", drop[d], (int)e);
#endif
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
    long m4_rows = 0;
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        if (strcmp(kind, "screen") != 0 && strcmp(kind, "screen4") != 0)
            vec_die("%s:%ld: unknown row kind %s", v.path, v.number, kind);
        if (strcmp(kind, "screen4") == 0) {
            m4_rows++;
#ifndef WP_HAS_M4_SCREEN
            continue; /* the M3 core shows none of it */
#endif
        }
        row(&v, ++rows);
    }
    vec_check(rows > 400, NULL, "10.2", "%ld rows", rows);
    vec_check(m4_rows > 400, NULL, "5.4", "%ld screen4 rows", m4_rows);
    test_cache_error();
#ifndef _WIN32
    test_assert("day,2026-12-08,t00000000000000aa");
    test_assert("settings,2026-12-08,s0000000000000001");
#ifdef WP_HAS_M4_SCREEN
    /* D-M4-9: the panel open with no offer (the refresh closes it before). */
    test_assert("day,2026-12-08,-,1");
#endif
#endif
    wp_folds_free(&row_folds);
    return vec_done("screen");
}
