// covers: 1.14, 4.1, 4.2, 4.4, 6.5, 10.2, 10.6, 10.7, 10.8, 10.9, 10.10, 6.6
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

#include "addsheet.h"
#include "buf.h"
#include "cache.h"
#include "crc32.h"
#include "day.h"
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
                                  "add_title",   "add_length",  "add_step",    "typed_minutes"};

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
    case WP_FIELD_TYPED_MINUTES:
        return &f->typed_minutes;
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
    for (int k = 0; k < 12; k++)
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

/* 6.5: the rows are built with no snooze (the reference install of the rows has none). */
static const wp_snooze no_snooze = {true, false, 0, 0};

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
           : strcmp(name, "seg") == 0 ? WP_UNDO_SEGMENT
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

/* The local date of `reading` with the generator's clock (offset 0), replaced by 1970-01-01 or
   9999-12-31 outside them as the host's clock is (0.1): the "today" of the M3 rows, whose next
   task (10.10) is on today and whose next_change holds its later starts. */
static wp_date date_of_reading(long long reading)
{
    long long z = reading / 86400000 - (reading % 86400000 != 0 && reading < 0);
    if (z < 0 || z > 2932896)
        return wp_day_today(z < 0 ? 1969 : 10000, 1, 1);
    z += 719468; /* days from 0000-03-01 (H. Hinnant's civil_from_days) */
    const long long era = z / 146097, doe = z - era * 146097;
    const long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    const int day = (int)(doy - (153 * mp + 2) / 5 + 1), month = (int)(mp < 10 ? mp + 3 : mp - 9);
    return wp_day_today((int)(yoe + era * 400 + (month <= 2)), month, day);
}

/* 10.10: the time of day wp_screen_now gives for `reading` with the generator's clock (offset 0):
   0 when the local date is before 1970-01-01, 1439 when after 9999-12-31 (today replaced, 0.1),
   else the minutes from today_start_of(reading) to wp_hlc_now(reading), 0..1439. */
static int time_of_day_of(long long reading)
{
    long long day = reading / 86400000;
    if (reading % 86400000 != 0 && reading < 0)
        day--;
    if (day < 0)
        return 0;
    if (day > 2932896) /* 9999-12-31 */
        return 1439;
    const int64_t minutes = (wp_hlc_now(reading) - today_start_of(reading)) / 60000;
    return minutes < 0 ? 0 : minutes > 1439 ? 1439 : (int)minutes;
}

/* Every allocation of the screen's arena failing in turn: the arena already holds all but `room`
   bytes of its first block, so that the allocation that does not fit needs a new block, which the
   failing hook refuses (a plain sweep of wp_buf_fail_after only fails the first block, which holds
   the whole screen); for each room, the first k allocations of every kind failing as well.  An
   error, or the screen `want`. */
static void tight_sweep(const vec_file *v, const wp_screen_in *in, const char *want, bool m4,
                        bool json_only)
{
    for (long room = 0; room <= 9216; room += 16) {
        bool fits = false;
        for (long k = 0; k < 200 && !fits; k++) {
            wp_arena *arena;
            wp_screen out;
            if (wp_arena_new(&arena) != WP_ERR_OK ||
                wp_arena_alloc(arena, 65536 - (size_t)room) == NULL)
                vec_die("out of memory");
            garbage(&out);
            wp_buf_fail_after(k);
            wp_err e = wp_screen_build(in, arena, &out);
            wp_buf_fail_after(-1);
            vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, v, "10.2",
                      "room %ld, allocation %ld failing: error %d", room, k, (int)e);
            if (e == WP_ERR_OK && json_only) {
                wp_buf got;
                wp_buf_init(&got);
                screen_json_m4(&got, &out);
                vec_check(strcmp((const char *)got.data, want) == 0, v, "10.2",
                          "tight sweep: the screen differs\n  got  %s\n  want %s",
                          (const char *)got.data, want);
                wp_buf_free(&got);
            } else if (e == WP_ERR_OK) {
                check_same(v, "tight sweep", &out, want, m4);
            }
            fits = e != WP_ERR_NO_MEMORY;
            wp_arena_free(arena);
        }
        vec_check(fits, v, "10.2", "room %ld: still fails with 200 allocations allowed", room);
    }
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
    in.snooze = &no_snooze;
    in.ui = &s.ui;
    in.folds = &row_folds;
    in.fields = &s.fields;
    in.items = &s.items;
    in.now = wp_hlc_now(reading);
    in.clock_in_range = reading >= 0 && reading < ((long long)1 << 53);
    in.today_start = today_start_of(reading);
    in.time_of_day = time_of_day_of(reading);
    {
        long long rday = reading / 86400000 - (reading % 86400000 != 0 && reading < 0);
        in.today_replaced = rday < 0 || rday > 2932896;
    }
#ifdef WP_HAS_M4_SCREEN
    /* The M3 rows: no slot, a local date (the day line is not part of their projection). */
    wp_undo_slots undo;
    wp_undo_init(&undo, m4 ? date_of(v, vec_str(v, 9)) : date_of_reading(reading));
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
    /* The arena's own allocations failing in turn (tight_sweep): on every 25th row, a fourth of
       those with the panel open, a ninth of those of Settings and a third of those with damaged
       lines. */
    {
        if (e == WP_ERR_OK &&
            (number % 25 == 0 || (s.ui.panel && number % 4 == 0) ||
             (s.ui.view == WP_VIEW_SETTINGS && number % 9 == 0) ||
             (s.ui.view == WP_VIEW_SETTINGS && vec_int(v, 6) > 0 && number % 3 == 0))) {
            wp_items_free(&s.items);
            wp_items_init(&s.items);
            if (wp_items_get(&s.items, &s.store) != WP_ERR_OK)
                vec_die("%s:%ld: wp_items_get failed", v->path, v->number);
            in.items = &s.items;
#ifdef WP_HAS_M4_SCREEN
            if (m4)
                slots_load(v, &undo, vec_str(v, 10));
#endif
            tight_sweep(v, &in, want, m4, false);
        }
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
    in->snooze = &no_snooze;
    in->ui = &s->ui;
    folds_load(&row_folds, ui);
    in->folds = &row_folds;
    in->fields = &s->fields;
    in->items = &s->items;
    in->now = 1800000000000;
    in->clock_in_range = true;
    in->today_start = today_start_of(1800000000000);
    in->time_of_day = time_of_day_of(1800000000000);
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
/* 1.9: the newest (L, C) of the entries read in Settings out of range is a cache that cannot be
   read (WP_ERR_CACHE), where N and this install's run read well. */
static void test_newest_out_of_range(void)
{
    static state s;
    wp_screen_in in;
    direct_state(&s, &in, "-", "settings,2026-12-08,-");
    char *msg = NULL;
    if (sqlite3_exec(wp_cache_db(s.cache),
                     "INSERT INTO entries(item, field, l, c, d, value) VALUES(x'7a', x'7a', "
                     "9223372036854775807, 0, '0123456789abcdef', x'00')",
                     NULL, NULL, &msg) != SQLITE_OK)
        vec_die("cannot insert an entry: %s", msg ? msg : "?");
    wp_arena *arena;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_screen out;
    garbage(&out);
    wp_err e = wp_screen_build(&in, arena, &out);
    vec_check(e == WP_ERR_CACHE, NULL, "1.9",
              "Settings with an entry of L out of range: error %d, want WP_ERR_CACHE", (int)e);
    wp_arena_free(arena);
    state_close(&s);
}

/* ---- The note of 8.4 to 8.6 under a failing allocation --------------------------------------------- */

/* The line `l` of the other writer with `writes` (JSON members), as hex joined onto `lines`. */
static void add_line(char *lines, size_t cap, int l, const char *writes)
{
    char text[1024];
    int n = snprintf(text, sizeof text, "{\"l\":%d,\"c\":1,\"d\":\"0123456789abcdef\",\"w\":[%s]}",
                     l, writes);
    uint32_t crc = wp_crc32((const uint8_t *)text, (size_t)n);
    char line[1100];
    int m = snprintf(line, sizeof line, "%08x %s\n", (unsigned)crc, text);
    size_t at = strlen(lines);
    if (n <= 0 || m <= 0 || at + 2 * (size_t)m + 2 > cap)
        vec_die("line too long");
    if (at > 0)
        lines[at++] = ';';
    for (int i = 0; i < m; i++)
        snprintf(lines + at + 2 * (size_t)i, 3, "%02x", (unsigned char)line[i]);
}

/* Three done tasks "Report" of 30, 31 and 29 minutes measured (8.2: a "usually"), a task of 60
   minutes on 2027-01-15 and, with `todo`, one of 90 minutes on the To-do list with the same key and four
   tasks with next steps. */
static void note_lines(char *lines, size_t cap, bool todo, bool tight)
{
    static const struct {
        const char *id, *seg;
        int64_t start, end;
    } done[3] = {{"t00000000000000c1", "g00000000000000d1", 1799964000000, 1799965800000},
                 {"t00000000000000c2", "g00000000000000d2", 1799965860000, 1799967720000},
                 {"t00000000000000c3", "g00000000000000d3", 1799967780000, 1799969520000}};
    int l = 1;
    lines[0] = '\0';
    if (tight) /* 30 minutes a day: the 60 minutes of the task on 2027-01-15 are over (5.3) */
        add_line(lines, cap, l++, "[\"settings\",\"budget\",[30,30,30,30,30,30,30]]");
    for (int i = 0; i < 3; i++) {
        char w[512];
        snprintf(w, sizeof w, "[\"%s\",\"title\",\"Report\"]", done[i].id);
        add_line(lines, cap, l++, w);
        snprintf(w, sizeof w, "[\"%s\",\"done\",%" PRId64 "]", done[i].id, done[i].end);
        add_line(lines, cap, l++, w);
        snprintf(w, sizeof w,
                 "[\"%s\",\"seg\",{\"task\":\"%s\",\"by\":\"00000000000000bb\",\"start\":%" PRId64
                 ","
                 "\"end\":%" PRId64 "}]",
                 done[i].seg, done[i].id, done[i].start, done[i].end);
        add_line(lines, cap, l++, w);
    }
    add_line(lines, cap, l++, "[\"t0000000000000001\",\"title\",\"Report\"]");
    add_line(lines, cap, l++, "[\"t0000000000000001\",\"len\",60]");
    add_line(lines, cap, l++,
             "[\"t0000000000000001\",\"place\",{\"day\":\"2027-01-15\",\"part\":1,\"start\":null,"
             "\"at\":1}]");
    if (!todo)
        return;
    add_line(lines, cap, l++, "[\"t0000000000000004\",\"title\",\"REPORT\"]");
    add_line(lines, cap, l++, "[\"t0000000000000004\",\"len\",90]");
    /* 4.5: four tasks with a step done and one to do: four next steps, three on a page. */
    for (int i = 0; i < 4; i++) {
        char w[1024];
        snprintf(
            w, sizeof w,
            "[\"t000000000000002%d\",\"title\",\"Plan %d\"],"
            "[\"s00000000000000%da\",\"task\",\"t000000000000002%d\"],"
            "[\"s00000000000000%da\",\"title\",\"First %d\"],[\"s00000000000000%da\",\"pos\",1],"
            "[\"s00000000000000%da\",\"done\",true],"
            "[\"s00000000000000%db\",\"task\",\"t000000000000002%d\"],"
            "[\"s00000000000000%db\",\"title\",\"Next %d\"],[\"s00000000000000%db\",\"pos\",2],"
            "[\"s00000000000000%db\",\"done\",false]",
            i, i, i, i, i, i, i, i, i, i, i, i, i, i);
        add_line(lines, cap, l++, w);
    }
}

/* A card with a note on a day and one on the To-do list, with the note opened on each, and the task
   view of one, built with every allocation failing in turn. */
static void test_note_sweep(void)
{
#ifdef WP_HAS_M4_SCREEN
    static char lines[16384];
    static const struct {
        const char *ui, *note;
        bool todo, tight;
    } cases[] = {
        {"day,2027-01-15,-", "", true, false},
        {"day,2027-01-15,-", "t0000000000000001", true, false},
        {"day,2027-01-15,-", "t0000000000000004", true, false},
        {"day,2027-01-15,t0000000000000001", "", true, false},
        {"day,2027-01-15,t0000000000000001", "t0000000000000001", true, false},
        {"day,2027-01-15,t0000000000000001", "t0000000000000004", true, false},
        /* The note of a card on a day, the To-do view with nothing on its list: nothing has made the
           scratch text of the screen grow before the note's. */
        {"todo,2027-01-15,-", "t0000000000000001", false, false},
        /* The panel of a day open beside the To-do view (a state a refresh does not leave, but the
           builder is given): nothing before the panel's text has made the scratch text grow. */
        {"todo,2027-01-15,-,1", "", false, true},
    };
    for (size_t n = 0; n < sizeof cases / sizeof cases[0]; n++) {
        static state s;
        wp_screen_in in;
        note_lines(lines, sizeof lines, cases[n].todo, cases[n].tight);
        direct_state(&s, &in, lines, cases[n].ui);
        if (cases[n].note[0]) {
            s.ui.note_open = true;
            memcpy(s.ui.note_task.text, cases[n].note, 18);
            s.ui.note_minutes = 30;
        }
        in.today = (wp_date){2027, 1, 15};
        wp_arena *arena;
        if (wp_arena_new(&arena) != WP_ERR_OK)
            vec_die("out of memory");
        wp_screen out;
        wp_err e = wp_screen_build(&in, arena, &out);
        vec_check(e == WP_ERR_OK, NULL, "10.2", "the note state %zu: error %d", n, (int)e);
        vec_check(out.suggestion_count == (cases[n].todo ? 3u : 0u), NULL, "4.5",
                  "the note state %zu: %zu suggestions", n, out.suggestion_count);
        /* The panel beside the To-do view is a state the core never reaches: only no error and no
           leak are asked of it; everywhere else the panel is closed. */
        vec_check(cases[n].tight || !out.panel_open, NULL, "5.3", "the note state %zu: panel %d", n,
                  (int)out.panel_open);
        vec_check(out.note_use != NULL || !cases[n].note[0], NULL, "8.5",
                  "the note state %zu: no opened note", n);
        wp_buf json;
        wp_buf_init(&json);
        screen_json_m4(&json, &out);
        if (e == WP_ERR_OK) {
            vec_file v = {.path = "(note)", .number = (long)n};
            tight_sweep(&v, &in, (const char *)json.data, true, cases[n].tight);
        }
        wp_buf_free(&json);
        wp_arena_free(arena);
        state_close(&s);
    }
#endif
}

/* 6.5 on the screen: the question shows from the snooze's minutes on while the snooze is of this
   run, else from T on; before that its time is in next_change, unless a clock cannot hold it (a
   stored snooze may name any minutes below 2^53).  A task of 60 minutes with this install's timer
   on it for 16 minutes, on the day shown and seen from the To-do view. */
/* 10.10 and next_change: a later start of a task on today is in next_change only while the clock
   reads in range (0.1; waypoint.h: INT64_MAX while it does not). */
static void test_next_start_clock(void)
{
    static state s;
    static char lines[2048];
    lines[0] = '\0';
    add_line(lines, sizeof lines, 1, "[\"t0000000000000001\",\"title\",\"Late\"]");
    add_line(lines, sizeof lines, 2,
             "[\"t0000000000000001\",\"place\",{\"day\":\"2026-12-08\",\"part\":3,\"start\":1439,"
             "\"at\":1}]");
    for (int in_range = 0; in_range < 2; in_range++) {
        wp_screen_in in;
        direct_state(&s, &in, lines, "day,2026-12-08,-");
        in.time_of_day = 600;
        in.clock_in_range = in_range != 0;
        wp_arena *arena;
        if (wp_arena_new(&arena) != WP_ERR_OK)
            vec_die("out of memory");
        wp_screen out;
        garbage(&out);
        wp_err e = wp_screen_build(&in, arena, &out);
        const int64_t want = in_range ? in.today_start + INT64_C(1439) * 60000 : INT64_MAX;
        vec_check(e == WP_ERR_OK && out.next_change == want, NULL, "10.10",
                  "clock in range %d: error %d, next_change %lld, want %lld", in_range, (int)e,
                  (long long)out.next_change, (long long)want);
        wp_arena_free(arena);
        state_close(&s);
    }
}

static void test_question_time(void)
{
    static char lines[4096];
    const int64_t start = INT64_C(1800000000000) - 16 * 60000 - 20000;
    char w[256];
    lines[0] = '\0';
    add_line(lines, sizeof lines, 1, "[\"t0000000000000001\",\"title\",\"Report\"]");
    add_line(lines, sizeof lines, 2, "[\"t0000000000000001\",\"len\",60]");
    add_line(lines, sizeof lines, 3,
             "[\"t0000000000000001\",\"place\",{\"day\":\"2027-01-15\",\"part\":1,\"start\":null,"
             "\"at\":1}]");
    snprintf(w, sizeof w,
             "[\"r" ID "\",\"run\",{\"task\":\"t0000000000000001\",\"start\":%" PRId64 "}]", start);
    add_line(lines, sizeof lines, 4, w);
    static const struct {
        wp_snooze snooze;
        bool question;
        int64_t due; /* minutes after the start at which the question comes; 0: no clock holds it */
    } cases[] = {
        {{true, false, 0, 0}, false, 120},
        {{true, true, 0, 5}, false, 120}, /* a snooze of another run */
        {{true, true, 1, 17}, false, 17}, /* (start is added below) */
        {{true, true, 1, 16}, true, 0},
        {{true, true, 1, 0}, true, 0},
        {{true, true, 1, 300}, false, 300},
        {{true, true, 1, INT64_C(9007199254740991)}, false, 0}, /* start + minutes overflows */
        {{true, true, 1, INT64_C(153722867280913)}, false, 0},
    };
    for (int view = 0; view < 2; view++) {
        int64_t idle = 0; /* next_change when the question's time does not count */
        for (size_t n = 0; n < sizeof cases / sizeof cases[0]; n++) {
            static state s;
            wp_screen_in in;
            direct_state(&s, &in, lines, view == 0 ? "day,2027-01-15,-" : "todo,2027-01-15,-");
            in.today = (wp_date){2027, 1, 15};
            wp_snooze snooze = cases[n].snooze;
            if (snooze.start == 1)
                snooze.start = start;
            in.snooze = &snooze;
            wp_arena *arena;
            if (wp_arena_new(&arena) != WP_ERR_OK)
                vec_die("out of memory");
            wp_screen out;
            garbage(&out);
            wp_err e = wp_screen_build(&in, arena, &out);
            vec_check(e == WP_ERR_OK && (out.question != NULL) == cases[n].question, NULL, "6.5",
                      "view %d, snooze case %zu: error %d, question %d", view, n, (int)e,
                      (int)(e == WP_ERR_OK && out.question != NULL));
            if (e == WP_ERR_OK && cases[n].due == 0 && !cases[n].question) {
                if (idle == 0)
                    idle = out.next_change;
                vec_check(out.next_change > in.now && out.next_change == idle, NULL, "6.5",
                          "view %d, snooze case %zu: next_change %lld, without the question %lld",
                          view, n, (long long)out.next_change, (long long)idle);
            } else if (e == WP_ERR_OK && !cases[n].question) {
                const int64_t due = start + cases[n].due * 60000;
                vec_check(out.next_change == due, NULL, "6.5",
                          "view %d, snooze case %zu: next_change %lld, the question %lld", view, n,
                          (long long)out.next_change, (long long)due);
            }
            wp_arena_free(arena);
            state_close(&s);
        }
        vec_check(idle > 0, NULL, "6.5", "view %d: no case without the question's time", view);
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

/* ---- 10.9, 3.12: the Month view and the add sheet with every allocation failing in turn -------- */

static void test_month_add_sweep(void)
{
#ifdef WP_HAS_M4_SCREEN
    static char lines[16384];
    lines[0] = '\0';
    /* Chips on two days of December 2026 (in three parts, one ticked) and on 9999-12-31 at the end
       of the range; a To-do task beside the month. */
    add_line(lines, sizeof lines, 1,
             "[\"t0000000000000001\",\"title\",\"Run\"],[\"t0000000000000001\",\"icon\",\"run\"],"
             "[\"t0000000000000001\",\"place\",{\"day\":\"2026-12-08\",\"part\":1,\"start\":null,"
             "\"at\":1}],"
             "[\"t0000000000000002\",\"title\",\"Read\"],[\"t0000000000000002\",\"done\",5],"
             "[\"t0000000000000002\",\"place\",{\"day\":\"2026-12-08\",\"part\":0,\"start\":null,"
             "\"at\":1}],"
             "[\"t0000000000000003\",\"title\",\"Cook\"],"
             "[\"t0000000000000003\",\"place\",{\"day\":\"2026-12-30\",\"part\":3,\"start\":1140,"
             "\"at\":1}],"
             "[\"t0000000000000004\",\"title\",\"Later\"]");
    static const struct {
        const char *ui;
        wp_date month;
        bool add, unavailable;
    } cases[] = {
        {"day,2026-12-08,-", {2026, 12, 1}, false, false},
        {"day,2026-12-08,-", {2026, 12, 1}, true, false},
        {"day,2026-12-08,-", {2026, 12, 1}, true, true},
        {"day,9999-12-31,-", {9999, 12, 1}, false, false},
        /* The add sheet over the To-do view: little is built before it, so the arena's own
           allocations of the sheet are among those the tight sweep fails. */
        {"todo,2026-12-08,-", {0, 0, 0}, true, false},
    };
    for (size_t n = 0; n < sizeof cases / sizeof cases[0]; n++) {
        static state s;
        wp_screen_in in;
        direct_state(&s, &in, lines, cases[n].ui);
        if (cases[n].month.year != 0) {
            s.ui.view = WP_VIEW_MONTH;
            s.ui.month = cases[n].month;
        }
        s.store.unavailable = cases[n].unavailable;
        static wp_addsheet draft;
        wp_addsheet_init(&draft);
        if (cases[n].add) {
            s.ui.add_open = true;
            wp_addsheet_put_on_day(&draft, (wp_date){2026, 12, 9}, 2);
            wp_addsheet_set_start(&draft, 840);
            for (int i = 0; i < 3; i++)
                if (wp_addsheet_add_step(&draft, (const uint8_t *)"A step", 6) != WP_ERR_OK)
                    vec_die("out of memory");
            fields_load(&s.fields, "add_title:-:0:506c616e"); /* "Plan" */
        }
        in.add = &draft;
        wp_arena *arena;
        if (wp_arena_new(&arena) != WP_ERR_OK)
            vec_die("out of memory");
        wp_screen out;
        wp_err e = wp_screen_build(&in, arena, &out);
        vec_check(e == WP_ERR_OK && (out.month_day_count >= 28) == (cases[n].month.year != 0) &&
                      (out.add != NULL) == cases[n].add,
                  NULL, "10.9", "the month state %zu: error %d", n, (int)e);
        if (cases[n].add)
            vec_check(out.add != NULL && out.add->step_count == 3 &&
                          out.add->can_save == !cases[n].unavailable,
                      NULL, "3.12", "the month state %zu: the add sheet", n);
        wp_buf json;
        wp_buf_init(&json);
        screen_json_ma(&json, &out);
        wp_arena_free(arena);
        /* The arena's own allocations failing (tight_sweep compares the M4 projection) and every
           allocation failing in turn: an error, or this screen. */
        if (e == WP_ERR_OK) {
            wp_buf m4;
            wp_buf_init(&m4);
            if (wp_arena_new(&arena) != WP_ERR_OK)
                vec_die("out of memory");
            if (wp_screen_build(&in, arena, &out) != WP_ERR_OK)
                vec_die("the second build failed");
            screen_json_m4(&m4, &out);
            wp_arena_free(arena);
            tight_sweep(NULL, &in, (const char *)m4.data, true, true);
            wp_buf_free(&m4);
            bool done = false;
            for (long k = 0; k < 5000 && !done; k++) {
                if (wp_arena_new(&arena) != WP_ERR_OK)
                    vec_die("out of memory");
                wp_buf_fail_after(k);
                e = wp_screen_build(&in, arena, &out);
                wp_buf_fail_after(-1);
                vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "10.9",
                          "the month state %zu, allocation %ld failing: error %d", n, k, (int)e);
                if (e == WP_ERR_OK) {
                    wp_buf got;
                    wp_buf_init(&got);
                    screen_json_ma(&got, &out);
                    vec_check(strcmp((const char *)got.data, (const char *)json.data) == 0, NULL,
                              "10.9", "the month state %zu, allocation %ld failing: differs", n, k);
                    wp_buf_free(&got);
                    done = true;
                }
                wp_arena_free(arena);
            }
            vec_check(done, NULL, "10.9", "the month state %zu still fails", n);
        }
        wp_buf_free(&json);
        wp_addsheet_free(&draft);
        state_close(&s);
    }
#endif
}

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
    test_note_sweep();
    test_month_add_sweep();
    test_newest_out_of_range();
    test_question_time();
    test_next_start_clock();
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
