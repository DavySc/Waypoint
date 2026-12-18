// covers: 0.1, 0.7, 1.15, 2.6, 2.7, 3.11, 4.5, 3.2, 3.3, 3.4, 3.5, 3.6, 3.7, 3.8, 3.9, 4.1, 4.2, 4.3, 4.4, 10.1, 10.2, 10.6, 10.7, 3.12, 3.13, 10.8, 10.9, 10.10, 6.6, 7.5
/* Checks of WO-3.12 (core/src/api_ui.c, and the control tests of api_store.c) on the C fakes of H11:
   every control of waypoint.h, wp_time_passed and wp_screen_now of the real core (wp_open), with
   harness/vectors api_ui.tsv from reference/views.py and reference/storage.py App under the M3
   scope (docs/PLAN.md H13b: later features off, the M3 projection of screen_json.h).  A row is
     seq N LINES OWN NOW0 UI                  as in ui_test.c: a device, its other writer's log, the
                                              own log, the clock, and the view, day and task view
     press NAME ARGS NOW FORCE                the control NAME (waypoint.h without wp_) with ARGS
                                              (',' joined: ids and days as text, booleans 0/1, "~" for
                                              a NULL `before`, an Undo stamp "l:c:d"), the clock NOW,
                                              the 8 bytes of random FORCE; then DELTA DRAWS DIRTY FERR
                                              UNAV TASK (as ui_test.c) and VIEW "view,day"
     screen NOW | time NOW                    wp_screen_now | wp_time_passed; then the six columns
                                              (and for a screen the canonical JSON of screen_json.h)
     chg, ent, pass, thirty, deliver, behind, failappend, failflush, cachefail, unavail, ferr, end
                                              as in ui_test.c
     badicon HEX | goodicon NAME              an icon set_icon refuses | takes
     badday HEX | goodday DAY                 a wp_day (11 bytes) put_on_day refuses | takes
     badint KIND N | goodint KIND N           a prio, part or start (KIND) a call refuses | takes
   Every event also returns WP_OK; every other control of the row is followed by the open panel and
   note being closed (M3 has none).  Then the direct checks: WP_INVALID_ARGUMENT for every bad argument
   of every entry point with nothing done (the own log, the dirty fields, the view state, the host
   calls and the folder error as they were, no refresh); every entry point after each exit status
   (the same status, nothing done; wp_screen_now NULL); every allocation failing in turn on every
   control, wp_time_passed and wp_screen_now (an edit made stays made, what is shown is never half
   changed, the core stays usable, no leak under ASan) and across a scripted session (the survivor
   shows what a new core reading its folder shows); wp_change_folder and wp_change_folder_tapped
   outside Settings do nothing more than the frame; wp_screen_now is not a user action.
   WO-4.09 (WP_HAS_M4_CONTROLS, set by CMake once ui.c or api_ui.c has the panel and the rules of Move
   and Undo; WP_HAS_M4_SCREEN for the screens of the rows): api_ui4.tsv, from the reference App under
   the M4 scope (offers, undo, the panel on; no timer, note or question; the M4 projection of
   screen_json.h), is replayed after api_ui.tsv with the same rows, except that a press row ends
   with "view,day,P" (P the panel open or not), a screen row is compared with screen_json_m4 and the
   panel and the undo lines may be shown.  It has the controls open_panel, move_to_next_day and undo
   with stamps they name (shown, stale, of a line of another view or day), the panel closing after
   the last Move, after an edit of another install read in a pass and after midnight, the Folder
   unavailable mode, a run of this install in its own log.  Then every allocation failing in turn on
   open_panel, move_to_next_day and the three Undo on a state where they act.
   api_ui_test VECTOR_DIR [CACHE_DIR] */
#include <inttypes.h>
#include <sqlite3.h>

#include "buf.h"
#include "cache.h"
#include "core.h"
#include "crc32.h"
#include "fakes.h"
#include "fields.h"
#include "hlc.h"
#include "ownrun.h"
#include "screen.h"
#include "screen_json.h"
#include "sqfail.h"
#include "sqhook.h"
#include "stamp.h"
#include "values.h"
#include "vec.h"
#include "waypoint.h"
#include "waypoint_test.h"

#ifdef WP_HAS_M4_SCREEN
#define SJ_HAS_M4_SCREEN 1
#else
#define SJ_HAS_M4_SCREEN 0
#endif

#define ROOT "/private/logs"
#define NEW "/new/folder"
#define INSTALL "00000000000000aa"
#define OWN_LOG INSTALL ".log"
#define OTHER_LOG "00000000000000bb.log"

/* A request for memory no machine has must fail, not abort, under ASan. */
const char *__asan_default_options(void);
const char *__asan_default_options(void)
{
    return "allocator_may_return_null=1";
}

static const char *cache_dir;
static long cache_serial;
/* The rows of api_ui4.tsv are being replayed (WO-4.09). */
static bool m4_file;
/* The rows of api_ui_sug.tsv (4.5, 3.11): as api_ui4.tsv, the screens with the suggested tasks. */
static bool sug_file;
/* The rows of api_ui_ma.tsv (10.9, 3.12): as api_ui_sug.tsv; a screen also holds "month" and
   "add", and a press row ends with "view,day,P,MONTH,A" (MONTH "-" outside the Month view, A the
   add sheet open or not). */
static bool ma_file;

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

static void hex_of(const uint8_t *data, size_t len, char *out)
{
    if (len == 0) {
        strcpy(out, "-");
        return;
    }
    for (size_t i = 0; i < len; i++)
        snprintf(out + 2 * i, 3, "%02x", data[i]);
}

/* ---- Fields as text (as fields_test.c) ---------------------------------------------------- */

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

static void field_text(const wp_field *f, char *out)
{
    snprintf(out, 64, "%s:%s:%d", kind_name[f->kind], f->item.text[0] ? f->item.text : "-",
             f->index);
}

static int cmp_str(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* The dirty fields as the tsv writes them (sorted, ';'); free() it. */
static char *dump(const wp_fields *f)
{
    enum { SLOTS = WP_DAYS_MAX * WP_PART_COUNT + WP_PRIO_COUNT + 7 };
    const wp_fields_slot *slots[SLOTS];
    size_t count = 0;
    slots[count++] = &f->existing;
    for (int i = 0; i < WP_DAYS_MAX * WP_PART_COUNT; i++)
        slots[count++] = &f->create_task[i];
    for (int i = 0; i < WP_PRIO_COUNT; i++)
        slots[count++] = &f->create_todo[i];
    slots[count++] = &f->create_step;
    slots[count++] = &f->minutes_spent;
    slots[count++] = &f->add_title;
    slots[count++] = &f->add_length;
    slots[count++] = &f->add_step;
    slots[count++] = &f->typed_minutes;
    char *rows[SLOTS];
    size_t n = 0, total = 2;
    for (size_t i = 0; i < count; i++) {
        if (!slots[i]->dirty)
            continue;
        size_t cap = 64 + 2 * slots[i]->content.len + 2;
        char *row = malloc(cap);
        if (!row)
            vec_die("out of memory");
        field_text(&slots[i]->field, row);
        size_t at = strlen(row);
        row[at++] = ':';
        hex_of(slots[i]->content.data, slots[i]->content.len, row + at);
        rows[n++] = row;
        total += strlen(row) + 1;
    }
    char *out = malloc(total);
    if (!out)
        vec_die("out of memory");
    out[0] = '\0';
    qsort(rows, n, sizeof rows[0], cmp_str);
    for (size_t i = 0; i < n; i++) {
        if (i)
            strcat(out, ";");
        strcat(out, rows[i]);
        free(rows[i]);
    }
    if (n == 0)
        strcpy(out, "-");
    return out;
}

/* ---- One device with a core --------------------------------------------------------------- */

typedef struct seq {
    wp_fake dev;
    wp_core *core;
    bool open;
    uint8_t *other; /* the other writer's log, as delivered */
    size_t other_len;
    size_t own_before;
    unsigned long draws_before;
} seq;

static wp_fake_file *own_file(seq *q)
{
    wp_fake_folder *d = wp_fake_folder_find(&q->dev, ROOT);
    return d ? wp_fake_file_find(d, OWN_LOG) : NULL;
}

static size_t own_len(seq *q)
{
    wp_fake_file *f = own_file(q);
    return f && f->exists ? f->len : 0;
}

/* Hex of the own log from `from` on, "-" for none; free() it. */
static char *own_tail_hex(seq *q, size_t from)
{
    wp_fake_file *f = own_file(q);
    size_t len = f && f->exists ? f->len : 0;
    if (len < from)
        vec_die("the own log got shorter");
    char *out = malloc((len - from) * 2 + 2);
    if (!out)
        vec_die("out of memory");
    hex_of(len == from ? NULL : f->data + from, len - from, out);
    return out;
}

static void append_bytes(uint8_t **data, size_t *len, const uint8_t *more, size_t n)
{
    uint8_t *p = realloc(*data, *len + n + 1);
    if (!p)
        vec_die("out of memory");
    if (n)
        memcpy(p + *len, more, n);
    *data = p;
    *len += n;
}

static void append_hex_lines(uint8_t **data, size_t *len, const char *lines)
{
    if (strcmp(lines, "-") == 0)
        return;
    char *copy = dup_text(lines);
    for (char *p = copy; p;) {
        char *next = strchr(p, ';');
        if (next)
            *next++ = '\0';
        size_t n;
        uint8_t *bytes = unhex(p, &n);
        append_bytes(data, len, bytes, n);
        free(bytes);
        p = next;
    }
    free(copy);
}

static void clear_forced(wp_fake *dev)
{
    for (size_t i = 0; i < dev->forced_count; i++)
        free(dev->forced[i].data);
    dev->forced_count = 0;
}

static wp_id id_of(const char *text)
{
    wp_id id;
    memset(&id, 0, sizeof id);
    if (strlen(text) != 17)
        vec_die("bad id %s in a vector", text);
    memcpy(id.text, text, 18);
    return id;
}

/* The view state: the Day view's day, the view, the task view (set as the shell cannot: through
   views.h, which wave 1 checks). */
static void put_ui(wp_core *core, const char *text)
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
    wp_date d;
    if (!wp_day_parse((const uint8_t *)day, strlen(day), &d))
        vec_die("bad ui day %s", day);
    wp_view v = strcmp(view, "day") == 0    ? WP_VIEW_DAY
                : strcmp(view, "todo") == 0 ? WP_VIEW_TODO
                                            : WP_VIEW_SETTINGS;
    wp_views_go(&core->ui, v, d);
    if (strcmp(task, "-") != 0) {
        wp_id id = id_of(task);
        wp_views_open_task(&core->ui, &id);
    }
    free(copy);
}

static void seq_open(seq *q, const char *own_hex, const char *lines_hex, int64_t now)
{
    memset(q, 0, sizeof *q);
    char path[4096];
    snprintf(path, sizeof path, "%s/api_ui_test-%ld.sqlite", cache_dir, cache_serial++);
    wp_fake_init(&q->dev, path, 1);
    q->dev.now_ms = now;
    wp_fake_put(&q->dev, WP_KEY_INSTALL_ID, (const uint8_t *)INSTALL, 16);
    wp_fake_folder *d = wp_fake_mkdir(&q->dev, ROOT);
    append_hex_lines(&q->other, &q->other_len, lines_hex);
    if (q->other_len)
        wp_fake_deliver(d, OTHER_LOG, q->other, q->other_len);
    if (strcmp(own_hex, "-") != 0) {
        uint8_t *own = NULL;
        size_t n = 0;
        append_hex_lines(&own, &n, own_hex);
        wp_fake_deliver(d, OWN_LOG, own, n);
        free(own);
    }
}

/* test_time_of_day_held: the host's start of today, when set. */
static int64_t (*today_start_override)(void *ctx);

static void seq_start(seq *q)
{
    if (today_start_override)
        q->dev.host.clock.today_start_ms = today_start_override;
    wp_status s = wp_open(wp_fake_host(&q->dev), &q->core);
    if (s != WP_OK || !q->core)
        vec_die("wp_open gave status %d on a fresh device", (int)s);
    q->open = true;
}

static void seq_end(seq *q)
{
    if (q->open)
        wp_close(q->core);
    q->open = false;
    clear_forced(&q->dev);
    free(q->other);
    q->other = NULL;
    wp_fake_cache_delete(&q->dev);
    wp_fake_free(&q->dev);
}

static void event_begin(seq *q, int64_t now, const uint8_t *force, size_t force_len)
{
    q->own_before = own_len(q);
    q->draws_before = q->dev.calls[WP_FAKE_CALL_BYTES];
    q->dev.now_ms = now;
    clear_forced(&q->dev);
    if (force && ma_file) { /* 3.12: eight bytes for each id a Save draws */
        for (size_t k = 0; k < force_len; k += 8)
            wp_fake_force(&q->dev, force + k, force_len - k < 8 ? force_len - k : 8);
    } else if (force) {
        wp_fake_force(&q->dev, force, force_len);
    } else {
        /* An event that gives no bytes draws the clock's (6.3: a read pass may write a segment,
           whose id is drawn), as the generator does. */
        uint8_t clock[8];
        for (int i = 0; i < 8; i++)
            clock[i] = (uint8_t)((uint64_t)now >> (56 - 8 * i));
        wp_fake_force(&q->dev, clock, sizeof clock);
    }
}

/* After an event: six columns from `at` on, the status and the exit. */
static void event_check(const vec_file *v, seq *q, wp_status st, int at)
{
    const char *what = vec_str(v, 0);
    vec_check(st == WP_OK, v, "0.7", "%s returned status %d", what, (int)st);
    vec_check(q->core->store.exit == WP_OK, v, "1.9", "%s ended the app (%d)", what,
              (int)q->core->store.exit);
    char *tail = own_tail_hex(q, q->own_before);
    vec_check(strcmp(tail, vec_str(v, at)) == 0, v, "0.1", "%s: the own log gained %s, want %s",
              what, tail, vec_str(v, at));
    free(tail);
    vec_check(q->dev.calls[WP_FAKE_CALL_BYTES] - q->draws_before ==
                  (unsigned long)vec_int(v, at + 1),
              v, "3.2", "%s drew %lu times, want %s", what,
              q->dev.calls[WP_FAKE_CALL_BYTES] - q->draws_before, vec_str(v, at + 1));
    char *d = dump(&q->core->fields);
    vec_check(strcmp(d, vec_str(v, at + 2)) == 0, v, "0.7", "%s: the dirty fields are %s, want %s",
              what, d, vec_str(v, at + 2));
    free(d);
    vec_check(q->core->store.folder_error == (strcmp(vec_str(v, at + 3), "1") == 0), v, "3.10",
              "%s: folder_error is %d, want %s", what, (int)q->core->store.folder_error,
              vec_str(v, at + 3));
    vec_check(q->core->store.unavailable == (strcmp(vec_str(v, at + 4), "1") == 0), v, "1.10",
              "%s: unavailable is %d, want %s", what, (int)q->core->store.unavailable,
              vec_str(v, at + 4));
    const char *task = vec_str(v, at + 5);
    bool open = strcmp(task, "-") != 0;
    vec_check(q->core->ui.task_open == open && (!open || strcmp(q->core->ui.task.text, task) == 0),
              v, "10.7", "%s: the task view is %s, want %s", what,
              q->core->ui.task_open ? q->core->ui.task.text : "closed", task);
}

/* A content or `before` of a row as the shell passes it: NUL-terminated; NULL for "~". */
static char *c_text(const vec_file *v, int i, bool *none)
{
    *none = strcmp(vec_str(v, i), "~") == 0;
    if (*none)
        return NULL;
    size_t len;
    uint8_t *b = vec_bytes(v, i, &len);
    char *out = malloc(len + 1);
    if (!out)
        vec_die("out of memory");
    if (len)
        memcpy(out, b, len);
    out[len] = '\0';
    free(b);
    return out;
}

/* ---- The controls of a row ---------------------------------------------------------------- */

static wp_view view_of(const char *s)
{
    return strcmp(s, "day") == 0        ? WP_VIEW_DAY
           : strcmp(s, "todo") == 0     ? WP_VIEW_TODO
           : strcmp(s, "settings") == 0 ? WP_VIEW_SETTINGS
                                        : WP_VIEW_MONTH;
}

static const char *view_name(wp_view v)
{
    return v == WP_VIEW_DAY        ? "day"
           : v == WP_VIEW_TODO     ? "todo"
           : v == WP_VIEW_SETTINGS ? "settings"
                                   : "month";
}

static wp_day day_of(const char *s)
{
    wp_day d;
    memset(&d, 0, sizeof d);
    if (strlen(s) != 10)
        vec_die("bad day %s in a vector", s);
    memcpy(d.text, s, 11);
    return d;
}

/* The first day the Day view shows (10.2): the day total a press of the panel with no day names. */
static wp_day first_day(const wp_core *core)
{
    wp_day d;
    memset(&d, 0, sizeof d);
    wp_day_format(core->ui.day, d.text);
    return d;
}

/* 3.13: "~" is Never, else an `every` of 2.1. */
static wp_repeat repeat_of(const char *s)
{
    static const char *every[] = {"day", "weekday", "week", "month"};
    for (int k = 0; k < 4; k++)
        if (strcmp(s, every[k]) == 0)
            return (wp_repeat)(WP_REPEAT_DAY + k);
    return WP_REPEAT_NEVER;
}

static int undo_field_of(const char *s)
{
    return strcmp(s, "place") == 0 ? WP_UNDO_PLACE
           : strcmp(s, "len") == 0 ? WP_UNDO_LENGTH
           : strcmp(s, "seg") == 0 ? WP_UNDO_SEGMENT
                                   : WP_UNDO_DELETED;
}

/* The control `name` of the row, with its arguments (the column of the row). */
static wp_status do_press(wp_core *core, const char *name, const char *args)
{
    char *copy = dup_text(args);
    char *a[4] = {NULL, NULL, NULL, NULL};
    size_t n = 0;
    if (strcmp(args, "-") != 0)
        for (char *p = copy; p && n < 4;) {
            a[n++] = p;
            char *comma = strchr(p, ',');
            if (comma)
                *comma++ = '\0';
            p = comma;
        }
#define IS(x) (strcmp(name, x) == 0)
    wp_status st;
    if (IS("show_view"))
        st = wp_show_view(core, view_of(a[0]));
    else if (IS("show_previous_day"))
        st = wp_show_previous_day(core);
    else if (IS("show_next_day"))
        st = wp_show_next_day(core);
    else if (IS("show_today"))
        st = wp_show_today(core);
    else if (IS("open_task"))
        st = wp_open_task(core, id_of(a[0]));
    else if (IS("close_task"))
        st = wp_close_task(core, id_of(a[0]));
    else if (IS("open_panel"))
        st = wp_open_panel(core, n > 0 ? day_of(a[0]) : first_day(core));
    else if (IS("set_day_count"))
        st = wp_set_day_count(core, atoi(a[0]));
    else if (IS("close_panel"))
        st = wp_close_panel(core);
    else if (IS("open_note"))
        st = wp_open_note(core, id_of(a[0]), strcmp(a[1], "1") == 0);
    else if (IS("close_note"))
        st = wp_close_note(core, id_of(a[0]));
    else if (IS("fold_steps"))
        st = wp_fold_steps(core, id_of(a[0]));
    else if (IS("unfold_steps"))
        st = wp_unfold_steps(core, id_of(a[0]));
    else if (IS("set_icon"))
        st = wp_set_icon(core, id_of(a[0]), a[1]);
    else if (IS("set_priority"))
        st = wp_set_priority(core, id_of(a[0]), atoi(a[1]));
    else if (IS("tick"))
        st = wp_tick(core, id_of(a[0]));
    else if (IS("untick"))
        st = wp_untick(core, id_of(a[0]));
    else if (IS("delete_task"))
        st = wp_delete_task(core, id_of(a[0]));
    else if (IS("put_on_todo"))
        st = wp_put_on_todo(core, id_of(a[0]));
    else if (IS("put_on_day"))
        st = wp_put_on_day(core, id_of(a[0]), day_of(a[1]), atoi(a[2]));
    else if (IS("set_start"))
        st = wp_set_start(core, id_of(a[0]), atoi(a[1]));
    else if (IS("clear_start"))
        st = wp_clear_start(core, id_of(a[0]));
    else if (IS("tick_step"))
        st = wp_tick_step(core, id_of(a[0]));
    else if (IS("untick_step"))
        st = wp_untick_step(core, id_of(a[0]));
    else if (IS("delete_step"))
        st = wp_delete_step(core, id_of(a[0]));
    else if (IS("set_step_icon"))
        st = wp_set_step_icon(core, id_of(a[0]), a[1]);
    else if (IS("tick_step_of"))
        st = wp_tick_step_of(core, id_of(a[0]), id_of(a[1]));
    else if (IS("untick_step_of"))
        st = wp_untick_step_of(core, id_of(a[0]), id_of(a[1]));
    else if (IS("set_repeat"))
        st = wp_set_repeat(core, id_of(a[0]), repeat_of(a[1]));
    else if (IS("move_step")) {
        wp_id before = {{0}};
        if (strcmp(a[1], "~") != 0)
            before = id_of(a[1]);
        st = wp_move_step(core, id_of(a[0]), strcmp(a[1], "~") == 0 ? NULL : &before);
    } else if (IS("drop_on_todo") || IS("drop_on_day")) {
        const char *b = IS("drop_on_todo") ? a[1] : a[3];
        wp_id before = {{0}};
        if (strcmp(b, "~") != 0)
            before = id_of(b);
        st = IS("drop_on_todo")
                 ? wp_drop_on_todo(core, id_of(a[0]), strcmp(b, "~") == 0 ? NULL : &before)
                 : wp_drop_on_day(core, id_of(a[0]), day_of(a[1]), atoi(a[2]),
                                  strcmp(b, "~") == 0 ? NULL : &before);
    } else if (IS("change_folder_tapped"))
        st = wp_change_folder_tapped(core);
    else if (IS("change_folder"))
        st = wp_change_folder(core, a[0]);
    else if (IS("move_to_next_day"))
        st = wp_move_to_next_day(core, id_of(a[0]));
    else if (IS("start_timer"))
        st = wp_start_timer(core, id_of(a[0]));
    else if (IS("stop_timer"))
        st = wp_stop_timer(core, id_of(a[0]));
    else if (IS("still_working"))
        st = wp_still_working(core);
    else if (IS("stop_now"))
        st = wp_stop_now(core);
    else if (IS("save_minutes_spent"))
        st = wp_save_minutes_spent(core);
    else if (IS("set_device_name")) { /* 1.15: the name in hex, "-" for none */
        size_t len = 0;
        uint8_t *bytes = unhex(n > 0 ? a[0] : "-", &len);
        char *text = calloc(len + 1, 1);
        if (!text)
            vec_die("out of memory");
        memcpy(text, bytes, len);
        st = wp_set_device_name(core, text);
        free(text);
        free(bytes);
    } else if (IS("save_typed_minutes")) /* 6.6 */
        st = wp_save_typed_minutes(core, id_of(a[0]), (int64_t)strtoll(a[1], NULL, 10));
    else if (IS("undo")) {
        wp_stamp stamp;
        memset(&stamp, 0, sizeof stamp);
        long long l, c;
        char d[17] = "";
        if (sscanf(a[2], "%lld:%lld:%16s", &l, &c, d) != 3)
            vec_die("bad stamp %s in a vector", a[2]);
        stamp.l = l;
        stamp.c = c;
        memcpy(stamp.d, d, sizeof stamp.d);
        st = wp_undo(core, id_of(a[0]), (wp_undo_field)undo_field_of(a[1]), stamp);
    } else if (IS("use_usual"))
        st = wp_use_usual(core, id_of(a[0]), atoi(a[1]));
    else if (IS("keep_length"))
        st = wp_keep_length(core, id_of(a[0]));
    else if (IS("add_suggestion") || IS("take_back_suggestion")) {
        /* 4.5, 3.11: the title and the reason as hex (UTF-8), NUL-terminated here. */
        size_t tn, rn;
        uint8_t *t = unhex(a[0], &tn), *r = unhex(a[1], &rn);
        t[tn] = '\0';
        r[rn] = '\0';
        st = IS("add_suggestion") ? wp_add_suggestion(core, (const char *)t, (const char *)r)
                                  : wp_take_back_suggestion(core, (const char *)t, (const char *)r);
        free(t);
        free(r);
    } else if (IS("show_other_suggestions"))
        st = wp_show_other_suggestions(core);
    else if (IS("show_previous_month")) /* 10.9 */
        st = wp_show_previous_month(core);
    else if (IS("show_next_month"))
        st = wp_show_next_month(core);
    else if (IS("show_this_month"))
        st = wp_show_this_month(core);
    else if (IS("show_day"))
        st = wp_show_day(core, day_of(a[0]));
    else if (IS("open_add")) { /* 3.12: "~" is the To-do list */
        wp_day d = {{0}};
        if (strcmp(a[0], "~") != 0)
            d = day_of(a[0]);
        st = wp_open_add(core, strcmp(a[0], "~") == 0 ? NULL : &d, atoi(a[1]));
    } else if (IS("add_set_icon"))
        st = wp_add_set_icon(core, a[0]);
    else if (IS("add_set_priority"))
        st = wp_add_set_priority(core, atoi(a[0]));
    else if (IS("add_put_on_todo"))
        st = wp_add_put_on_todo(core);
    else if (IS("add_put_on_day"))
        st = wp_add_put_on_day(core, day_of(a[0]), atoi(a[1]));
    else if (IS("add_set_start"))
        st = wp_add_set_start(core, atoi(a[0]));
    else if (IS("add_clear_start"))
        st = wp_add_clear_start(core);
    else if (IS("add_delete_step"))
        st = wp_add_delete_step(core, atoi(a[0]));
    else if (IS("add_save"))
        st = wp_add_save(core);
    else if (IS("add_cancel"))
        st = wp_add_cancel(core);
    else
        vec_die("unknown control %s in a vector", name);
#undef IS
    free(copy);
    return st;
}

static void check_ui_state(const vec_file *v, seq *q, const char *want)
{
    char day[11], got[96];
    const wp_ui *ui = &q->core->ui;
    wp_day_format(ui->day, day);
    if (ma_file) { /* 10.9, 3.12: the month shown and the add sheet */
        char month[11] = "-";
        if (ui->view == WP_VIEW_MONTH) {
            wp_day_format(ui->month, month);
            month[7] = '\0';
        }
        snprintf(got, sizeof got, "%s,%s,%d,%s,%d", view_name(ui->view), day, (int)ui->panel, month,
                 (int)ui->add_open);
    } else if (m4_file && ui->note_open) /* 8.5: the open note's task and N */
        snprintf(got, sizeof got, "%s,%s,%d,%s:%d", view_name(ui->view), day, (int)ui->panel,
                 ui->note_task.text, ui->note_minutes);
    else if (m4_file)
        snprintf(got, sizeof got, "%s,%s,%d", view_name(ui->view), day, (int)ui->panel);
    else
        snprintf(got, sizeof got, "%s,%s", view_name(ui->view), day);
    vec_check(strcmp(got, want) == 0, v, "10.2",
              "%s: the view, day, panel and note are %s, want %s", vec_str(v, 0), got, want);
    /* In M3 no panel and no note: its corpus has no task with a "usually". */
    vec_check(m4_file || (!ui->panel && !ui->note_open), v, "10.2",
              "%s: the panel or a note is open (M3 shows none)", vec_str(v, 0));
}

/* The bad and good arguments of the vector file, for the direct checks. */
typedef struct bad_args {
    uint8_t *icons[32];
    size_t icon_count;
    char *good_icons[32];
    size_t good_icon_count;
    wp_day days[32];
    size_t day_count;
    char *good_days[16];
    size_t good_day_count;
    int prio[16], part[16], start[16];
    size_t prio_count, part_count, start_count;
    int good_prio[4], good_part[4], good_start[4];
    size_t good_prio_count, good_part_count, good_start_count;
} bad_args;

static bad_args args;

static void take_arg(const vec_file *v)
{
    const char *op = vec_str(v, 0);
    size_t n;
    if (strcmp(op, "badicon") == 0) {
        uint8_t *b = vec_bytes(v, 1, &n);
        uint8_t *z = malloc(n + 1);
        if (!z || args.icon_count == 32)
            vec_die("too many bad icons");
        if (n)
            memcpy(z, b, n);
        z[n] = 0;
        free(b);
        args.icons[args.icon_count++] = z;
    } else if (strcmp(op, "goodicon") == 0) {
        args.good_icons[args.good_icon_count++] = dup_text(vec_str(v, 1));
    } else if (strcmp(op, "badday") == 0) {
        uint8_t *b = vec_bytes(v, 1, &n);
        if (n != sizeof(wp_day) || args.day_count == 32)
            vec_die("a bad day is not 11 bytes");
        memcpy(args.days[args.day_count++].text, b, n);
        free(b);
    } else if (strcmp(op, "goodday") == 0) {
        args.good_days[args.good_day_count++] = dup_text(vec_str(v, 1));
    } else {
        const char *kind = vec_str(v, 1);
        int value = (int)vec_int(v, 2);
        bool bad = strcmp(op, "badint") == 0;
        int *list = strcmp(kind, "prio") == 0   ? (bad ? args.prio : args.good_prio)
                    : strcmp(kind, "part") == 0 ? (bad ? args.part : args.good_part)
                                                : (bad ? args.start : args.good_start);
        size_t *count = strcmp(kind, "prio") == 0 ? (bad ? &args.prio_count : &args.good_prio_count)
                        : strcmp(kind, "part") == 0
                            ? (bad ? &args.part_count : &args.good_part_count)
                            : (bad ? &args.start_count : &args.good_start_count);
        list[(*count)++] = value;
    }
}

static void run_seq(vec_file *v, long *events)
{
    static seq q;
    seq_open(&q, vec_str(v, 3), vec_str(v, 2), vec_int(v, 4));
    seq_start(&q);
    put_ui(q.core, vec_str(v, 5));
    wp_fake_folder *d = wp_fake_folder_find(&q.dev, ROOT);
    while (vec_next(v)) {
        const char *op = vec_str(v, 0);
        size_t n;
        if (strcmp(op, "end") == 0)
            break;
        if (strcmp(op, "chg") == 0 || strcmp(op, "ent") == 0) {
            bool chg = op[0] == 'c';
            wp_field f = parse_field(vec_str(v, 1));
            int nowat = chg ? 4 : 2;
            uint8_t *force = vec_bytes(v, nowat + 1, &n);
            event_begin(&q, vec_int(v, nowat), force, n);
            wp_status st;
            if (chg) {
                bool none, nobefore;
                char *content = c_text(v, 2, &none);
                char *before = c_text(v, 3, &nobefore);
                st = wp_field_changed(q.core, f, content, before);
                free(content);
                free(before);
            } else {
                st = wp_field_enter(q.core, f);
            }
            free(force);
            clear_forced(&q.dev);
            event_check(v, &q, st, nowat + 2);
            (*events)++;
        } else if (strcmp(op, "press") == 0) {
            uint8_t *force = vec_bytes(v, 4, &n);
            event_begin(&q, vec_int(v, 3), force, n);
            wp_status st = do_press(q.core, vec_str(v, 1), vec_str(v, 2));
            free(force);
            clear_forced(&q.dev);
            event_check(v, &q, st, 5);
            check_ui_state(v, &q, vec_str(v, 11));
            (*events)++;
        } else if (strcmp(op, "screen") == 0) {
            event_begin(&q, vec_int(v, 1), NULL, 0);
            const wp_screen *s = wp_screen_now(q.core);
            if (!s) {
                vec_check(false, v, "10.2", "wp_screen_now gave NULL");
            } else {
#ifdef WP_HAS_M4_SCREEN
                const char *unset = m4_file ? screen_unset_mode(s, 2) : screen_unset(s);
#else
                const char *unset = screen_unset(s);
#endif
                vec_check(unset == NULL, v, "10.2", "the screen leaves %s set", unset);
                wp_buf got;
                wp_buf_init(&got);
#ifdef WP_HAS_M4_SCREEN
                if (ma_file)
                    screen_json_ma(&got, s);
                else if (sug_file)
                    screen_json_sug(&got, s);
                else if (m4_file)
                    screen_json_m4(&got, s);
                else
#endif
                    screen_json(&got, s);
                if (!m4_file || SJ_HAS_M4_SCREEN)
                    vec_check(strcmp((const char *)got.data, vec_str(v, 8)) == 0, v, "10.2",
                              "the screen is\n  %s\nwant\n  %s", (const char *)got.data,
                              vec_str(v, 8));
                wp_buf_free(&got);
            }
            event_check(v, &q, WP_OK, 2);
            (*events)++;
        } else if (strcmp(op, "time") == 0) {
            event_begin(&q, vec_int(v, 1), NULL, 0);
            wp_status st = wp_time_passed(q.core);
            event_check(v, &q, st, 2);
            (*events)++;
        } else if (strcmp(op, "pass") == 0 || strcmp(op, "thirty") == 0) {
            event_begin(&q, vec_int(v, 1), NULL, 0);
            wp_status st =
                op[0] == 'p' ? wp_folder_changed(q.core) : wp_thirty_seconds_passed(q.core);
            event_check(v, &q, st, 2);
            (*events)++;
        } else if (strcmp(op, "deliver") == 0) {
            uint8_t *line = unhex(vec_str(v, 1), &n);
            append_bytes(&q.other, &q.other_len, line, n);
            free(line);
            wp_fake_deliver(d, OTHER_LOG, q.other, q.other_len);
        } else if (strcmp(op, "file") == 0) { /* 1.15: a file of any name in the folder */
            size_t name_len = 0;
            uint8_t *name = unhex(vec_str(v, 1), &name_len);
            char *path = calloc(name_len + 1, 1);
            if (!path)
                vec_die("out of memory");
            memcpy(path, name, name_len);
            uint8_t *data = unhex(vec_str(v, 2), &n);
            wp_fake_deliver(d, path, data, n);
            free(data);
            free(path);
            free(name);
        } else if (strcmp(op, "behind") == 0) {
            uint8_t *line = unhex(vec_str(v, 1), &n);
            wp_fake_file *f = own_file(&q);
            uint8_t *all = NULL;
            size_t len = 0;
            if (f && f->exists)
                append_bytes(&all, &len, f->data, f->len);
            append_bytes(&all, &len, line, n);
            wp_fake_deliver(d, OWN_LOG, all, len);
            free(all);
            free(line);
        } else if (strcmp(op, "failappend") == 0) {
            d->fail_append = 1;
        } else if (strcmp(op, "failflush") == 0) {
            d->fail_flush = 1;
        } else if (strcmp(op, "cachefail") == 0) {
            wp_test_fail_cache(q.core, (size_t)vec_int(v, 1), (size_t)vec_int(v, 2));
        } else if (strcmp(op, "unavail") == 0) {
            d->available = strcmp(vec_str(v, 1), "1") == 0;
        } else if (strcmp(op, "ferr") == 0) {
            q.core->store.folder_error = true;
        } else {
            vec_die("%s:%ld: unknown event %s", v->path, v->number, op);
        }
    }
    seq_end(&q);
}

/* ---- A small state for the direct checks -------------------------------------------------- */

#define T1 "t0000000000000001"
#define T2 "t0000000000000002"
#define T3 "t0000000000000003"
#define S1 "s0000000000000001"
#define S2 "s0000000000000002"

static size_t make_line(uint8_t *out, size_t cap, int64_t l, const char *writes)
{
    char json[2048];
    int n =
        snprintf(json, sizeof json,
                 "{\"l\":%" PRId64 ",\"c\":1,\"d\":\"00000000000000bb\",\"w\":[%s]}", l, writes);
    if (n < 0 || (size_t)n >= sizeof json)
        vec_die("line too long");
    uint32_t crc = wp_crc32((const uint8_t *)json, (size_t)n);
    int m = snprintf((char *)out, cap, "%08" PRIx32 " %s\n", crc, json);
    if (m < 0 || (size_t)m >= cap)
        vec_die("line too long");
    return (size_t)m;
}

/* The other writer's log: T1 on 2026-12-08 (Anytime) with the steps S1 and S2 (done); T2 done, on
   that day at 09:30; T3 on the To-do list.  A core on it, in the view, day and task view given. */
static void api_start(seq *q, const char *view_day_task)
{
    memset(q, 0, sizeof *q);
    char path[4096];
    snprintf(path, sizeof path, "%s/api_ui_test-d%ld.sqlite", cache_dir, cache_serial++);
    wp_fake_init(&q->dev, path, 1);
    q->dev.now_ms = 1800000000000;
    wp_fake_put(&q->dev, WP_KEY_INSTALL_ID, (const uint8_t *)INSTALL, 16);
    wp_fake_folder *d = wp_fake_mkdir(&q->dev, ROOT);
    uint8_t buf[8192];
    size_t len = 0;
    char w[2048];
    snprintf(w, sizeof w,
             "[\"%s\",\"title\",\"Task\"],[\"%s\",\"len\",30],"
             "[\"%s\",\"place\",{\"day\":\"2026-12-08\",\"part\":0,\"start\":null,\"at\":5}],"
             "[\"%s\",\"title\",\"Two\"],[\"%s\",\"done\",5],"
             "[\"%s\",\"place\",{\"day\":\"2026-12-08\",\"part\":1,\"start\":570,\"at\":5}],"
             "[\"%s\",\"title\",\"Three\"]",
             T1, T1, T1, T2, T2, T2, T3);
    len += make_line(buf + len, sizeof buf - len, 10, w);
    snprintf(w, sizeof w,
             "[\"%s\",\"task\",\"%s\"],[\"%s\",\"title\",\"a\"],[\"%s\",\"pos\",1],"
             "[\"%s\",\"task\",\"%s\"],[\"%s\",\"title\",\"b\"],[\"%s\",\"pos\",2],"
             "[\"%s\",\"done\",true]",
             S1, T1, S1, S1, S2, T1, S2, S2, S2);
    len += make_line(buf + len, sizeof buf - len, 11, w);
    wp_fake_deliver(d, OTHER_LOG, buf, len);
    wp_fake_mkdir(&q->dev, NEW);
    seq_start(q);
    put_ui(q->core, view_day_task);
}

static unsigned long all_calls(const wp_fake *dev)
{
    unsigned long n = 0;
    for (int i = 0; i < WP_FAKE_CALL_COUNT; i++)
        n += dev->calls[i];
    return n;
}

/* An id as a shell may pass it: up to 18 bytes copied, a longer text leaves no NUL. */
static wp_id raw_id(const char *s)
{
    wp_id id;
    memset(&id, 0, sizeof id);
    for (size_t i = 0; s[i] && i < sizeof id.text; i++)
        id.text[i] = s[i];
    return id;
}

/* What a call that does nothing must leave as it was. */
typedef struct snap {
    size_t own;
    char *dirty;
    bool ferr;
    char ui[160];
    unsigned long calls;       /* every call of the host */
    unsigned long calls_other; /* all but those that read the clock or the date */
} snap;

static void ui_text(const wp_core *core, char *out, size_t cap)
{
    char day[11];
    wp_day_format(core->ui.day, day);
    snprintf(out, cap, "%s,%s,%s,%d,%d,%s", view_name(core->ui.view), day,
             core->ui.task_open ? core->ui.task.text : "-", (int)core->ui.panel,
             (int)core->ui.note_open, core->ui.note_open ? core->ui.note_task.text : "-");
}

static void take(seq *q, snap *s)
{
    s->own = own_len(q);
    s->dirty = dump(&q->core->fields);
    s->ferr = q->core->store.folder_error;
    ui_text(q->core, s->ui, sizeof s->ui);
    s->calls = all_calls(&q->dev);
    s->calls_other = s->calls - q->dev.calls[WP_FAKE_CALL_NOW] - q->dev.calls[WP_FAKE_CALL_DATE];
}

/* `strict`: no call of the host at all; else reading the clock is allowed. */
static bool same_snap(const snap *a, const snap *b, bool strict)
{
    return a->own == b->own && strcmp(a->dirty, b->dirty) == 0 && a->ferr == b->ferr &&
           strcmp(a->ui, b->ui) == 0 &&
           (strict ? a->calls == b->calls : a->calls_other == b->calls_other);
}

/* ---- WP_INVALID_ARGUMENT -------------------------------------------------------------------- */

typedef struct bad_ctx {
    seq *q;
    snap before;
    long n;
} bad_ctx;

static void bad_done(bad_ctx *b, const char *what, wp_status st)
{
    snap now;
    take(b->q, &now);
    vec_check(st == WP_INVALID_ARGUMENT, NULL, "0.1", "%s (case %ld) gave status %d", what, b->n,
              (int)st);
    vec_check(same_snap(&b->before, &now, true), NULL, "0.7",
              "%s (case %ld) did something: own log %zu was %zu, dirty %s was %s, error %d was %d, "
              "view %s was %s, host calls %lu was %lu",
              what, b->n, now.own, b->before.own, now.dirty, b->before.dirty, (int)now.ferr,
              (int)b->before.ferr, now.ui, b->before.ui, now.calls, b->before.calls);
    free(now.dirty);
}
#define BAD(expr) bad_done(&b, #expr, (expr))

static const char *const bad_task_ids[] = {
    "",
    S1,
    "T0000000000000001",
    "t000000000000001",
    "t00000000000000001",
    "t0000000000000A01",
    "t00000000000000g1",
    "x0000000000000001",
    "g0000000000000001",
    "r0000000000000001",
    "xxxxxxxxxxxxxxxxxx",
    "t0000000000000001 ",
    " t000000000000001",
};
static const char *const bad_step_ids[] = {
    "",
    T1,
    "S0000000000000001",
    "s000000000000001",
    "s00000000000000001",
    "s0000000000000A01",
    "s00000000000000g1",
    "x0000000000000001",
    "g0000000000000001",
    "xxxxxxxxxxxxxxxxxx",
    "s0000000000000001 ",
};
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static void test_invalid_arguments(void)
{
    static seq q;
    api_start(&q, "day,2026-12-08," T1);
    wp_core *core = q.core;
    /* A dirty title, then the task disappears from the cache without a refresh: a refresh would
       close the task view and discard the title, and an invalid call must not refresh. */
    vec_check(wp_field_changed(core, (wp_field){WP_FIELD_TITLE, {{0}}, 0}, "Changed", NULL) ==
                  WP_OK,
              NULL, "0.7", "setup: input in the title");
    uint8_t line[512];
    size_t n = make_line(line, sizeof line, 1800000000500, "[\"" T1 "\",\"deleted\",true]");
    bool valid = false;
    vec_check(wp_test_apply_line(core, line, n, &valid) == WP_OK && valid, NULL, "2.6",
              "setup: the task is deleted");
    core->store.folder_error = true;
    bad_ctx b = {&q, {0}, 0};
    take(&q, &b.before);
    wp_id t1 = id_of(T1), s1 = id_of(S1);
    wp_day day = day_of("2026-12-08");
    const wp_stamp stamp = {1, 2, "0123456789abcdef"};

    for (long v = -2; v <= 5; v++)
        if (v < 0 || v > 3) { /* 0..3: Day, To-do, Settings, Month */
            b.n = v;
            BAD(wp_show_view(core, (wp_view)v));
        }
    b.n = 99;
    BAD(wp_show_view(core, (wp_view)99));
    /* 10.2: a number of days other than 1, 3 and 14. */
    static const int bad_counts[] = {-1, 0, 2, 4, 7, 13, 15, 99, 2000000000};
    for (size_t i = 0; i < COUNT(bad_counts); i++) {
        b.n = bad_counts[i];
        BAD(wp_set_day_count(core, bad_counts[i]));
    }
    /* waypoint.h: an index outside 0..55 (WP_FIELD_CREATE_TASK) or 0..3
       (WP_FIELD_CREATE_TODO, the priority of a To-do group, SPEC 4.1). */
    static const int bad_task_inputs[] = {-1, WP_DAYS_MAX * WP_PART_COUNT, 99, -2000000000};
    for (size_t i = 0; i < COUNT(bad_task_inputs); i++) {
        b.n = bad_task_inputs[i];
        BAD(wp_field_changed(core, (wp_field){WP_FIELD_CREATE_TASK, {{0}}, bad_task_inputs[i]}, "x",
                             NULL));
        BAD(wp_field_enter(core, (wp_field){WP_FIELD_CREATE_TASK, {{0}}, bad_task_inputs[i]}));
    }
    static const int bad_todo_inputs[] = {-1, WP_PRIO_COUNT, 5, 2000000000, -2000000000};
    for (size_t i = 0; i < COUNT(bad_todo_inputs); i++) {
        b.n = bad_todo_inputs[i];
        BAD(wp_field_changed(core, (wp_field){WP_FIELD_CREATE_TODO, {{0}}, bad_todo_inputs[i]}, "x",
                             NULL));
        BAD(wp_field_enter(core, (wp_field){WP_FIELD_CREATE_TODO, {{0}}, bad_todo_inputs[i]}));
    }
    /* 5.3: the day of a day total that is not a day. */
    for (size_t i = 0; i < args.day_count; i++) {
        b.n = (long)i;
        BAD(wp_open_panel(core, args.days[i]));
    }
    b.n = 2000000000;
    BAD(wp_show_view(core, (wp_view)2000000000));

    for (size_t i = 0; i < COUNT(bad_task_ids); i++) {
        wp_id bad = raw_id(bad_task_ids[i]);
        b.n = (long)i;
        BAD(wp_open_task(core, bad));
        if (i != 0) /* all zero: a close or stop control none was shown of */
            BAD(wp_close_task(core, bad));
        BAD(wp_open_note(core, bad, false));
        BAD(wp_open_note(core, bad, true));
        if (i != 0) /* all zero: a close or stop control none was shown of */
            BAD(wp_close_note(core, bad));
        BAD(wp_set_icon(core, bad, "task"));
        BAD(wp_set_priority(core, bad, 1));
        BAD(wp_tick(core, bad));
        BAD(wp_untick(core, bad));
        BAD(wp_delete_task(core, bad));
        BAD(wp_put_on_todo(core, bad));
        BAD(wp_put_on_day(core, bad, day, 1));
        BAD(wp_set_start(core, bad, 600));
        BAD(wp_clear_start(core, bad));
        BAD(wp_move_to_next_day(core, bad));
        BAD(wp_start_timer(core, bad));
        if (i != 0) /* all zero: a close or stop control none was shown of */
            BAD(wp_stop_timer(core, bad));
        BAD(wp_undo(core, bad, WP_UNDO_PLACE, stamp));
        BAD(wp_use_usual(core, bad, 7));
        BAD(wp_keep_length(core, bad));
        BAD(wp_fold_steps(core, bad));
        BAD(wp_unfold_steps(core, bad));
    }
    for (size_t i = 0; i < COUNT(bad_step_ids); i++) {
        wp_id bad = raw_id(bad_step_ids[i]);
        b.n = (long)i;
        BAD(wp_tick_step(core, bad));
        BAD(wp_untick_step(core, bad));
        BAD(wp_delete_step(core, bad));
        BAD(wp_set_step_icon(core, bad, "task"));
        BAD(wp_move_step(core, bad, NULL));
        BAD(wp_move_step(core, bad, &s1));
        BAD(wp_move_step(core, s1, &bad)); /* `before` is checked as a step id too */
    }
    /* A task id where a step is asked for, a step id where a task is: also with `before`. */
    b.n = 0;
    BAD(wp_move_step(core, s1, &t1));
    BAD(wp_move_step(core, t1, &s1));
    BAD(wp_tick_step(core, t1));
    BAD(wp_unfold_steps(core, s1));
    BAD(wp_set_icon(core, s1, "task"));
    for (size_t i = 0; i < args.icon_count; i++) {
        b.n = (long)i;
        BAD(wp_set_icon(core, t1, (const char *)args.icons[i]));
    }
    b.n = 0;
    BAD(wp_set_icon(core, t1, NULL));
    /* wp_set_step_icon (D-I-4): as wp_set_icon, for a step. */
    BAD(wp_set_step_icon(core, t1, "task"));
    BAD(wp_set_step_icon(core, s1, NULL));
    for (size_t i = 0; i < args.icon_count; i++) {
        b.n = (long)i;
        BAD(wp_set_step_icon(core, s1, (const char *)args.icons[i]));
    }
    for (size_t i = 0; i < args.prio_count; i++) {
        b.n = args.prio[i];
        BAD(wp_set_priority(core, t1, args.prio[i]));
    }
    for (size_t i = 0; i < args.day_count; i++) {
        b.n = (long)i;
        BAD(wp_put_on_day(core, t1, args.days[i], 1));
    }
    for (size_t i = 0; i < args.part_count; i++) {
        b.n = args.part[i];
        BAD(wp_put_on_day(core, t1, day, args.part[i]));
    }
    for (size_t i = 0; i < args.start_count; i++) {
        b.n = args.start[i];
        BAD(wp_set_start(core, t1, args.start[i]));
    }
    /* 10.9, 3.12: a day that is not a day, a part outside 0..3, an icon, priority or start time
       outside what the control gives, a draft step key below 1. */
    for (size_t i = 0; i < args.day_count; i++) {
        b.n = (long)i;
        BAD(wp_show_day(core, args.days[i]));
        BAD(wp_open_add(core, &args.days[i], 1));
        BAD(wp_add_put_on_day(core, args.days[i], 1));
    }
    for (size_t i = 0; i < args.part_count; i++) {
        b.n = args.part[i];
        BAD(wp_open_add(core, &day, args.part[i]));
        BAD(wp_add_put_on_day(core, day, args.part[i]));
    }
    b.n = 0;
    BAD(wp_add_set_icon(core, NULL));
    for (size_t i = 0; i < args.icon_count; i++) {
        b.n = (long)i;
        BAD(wp_add_set_icon(core, (const char *)args.icons[i]));
    }
    for (size_t i = 0; i < args.prio_count; i++) {
        b.n = args.prio[i];
        BAD(wp_add_set_priority(core, args.prio[i]));
    }
    for (size_t i = 0; i < args.start_count; i++) {
        b.n = args.start[i];
        BAD(wp_add_set_start(core, args.start[i]));
    }
    static const int bad_keys[] = {0, -1, -2000000000};
    for (size_t i = 0; i < COUNT(bad_keys); i++) {
        b.n = bad_keys[i];
        BAD(wp_add_delete_step(core, bad_keys[i]));
    }
    /* wp_undo: a field outside its enum; a stamp whose d is not 16 lowercase hex and a NUL. */
    static const int bad_fields[] = {-1, 3, 4, 99, 2000000000, -2000000000};
    for (size_t i = 0; i < COUNT(bad_fields); i++) {
        b.n = bad_fields[i];
        BAD(wp_undo(core, t1, (wp_undo_field)bad_fields[i], stamp));
    }
    /* An empty d is an Undo none was shown of (waypoint.h wp_undo): test_empty_id. */
    static const char *const bad_d[] = {"0123456789abcde",  "0123456789ABCDEF",
                                        "0123456789abcdeg", "0123456789abcdef0",
                                        "0123456789abcd f", "-123456789abcdef"};
    for (size_t i = 0; i < COUNT(bad_d); i++) {
        wp_stamp s = stamp;
        memset(s.d, 0, sizeof s.d);
        for (size_t k = 0; k < sizeof s.d && bad_d[i][k]; k++)
            s.d[k] = bad_d[i][k];
        b.n = (long)i;
        BAD(wp_undo(core, t1, WP_UNDO_PLACE, s));
        BAD(wp_undo(core, t1, WP_UNDO_DELETED, s));
    }
    wp_stamp no_nul = stamp;
    memset(no_nul.d, 'a', sizeof no_nul.d); /* 17 bytes, none of them NUL */
    b.n = 0;
    BAD(wp_undo(core, t1, WP_UNDO_LENGTH, no_nul));
    /* WP_UNDO_SEGMENT names a segment id (6.6): one with no NUL, a task id, a bad one. */
    wp_id seg_no_nul;
    memset(seg_no_nul.text, 'g', sizeof seg_no_nul.text);
    BAD(wp_undo(core, seg_no_nul, WP_UNDO_SEGMENT, stamp));
    BAD(wp_undo(core, id_of("g000000000000000G"), WP_UNDO_SEGMENT, stamp));
    BAD(wp_undo(core, id_of("g0000000000000001"), WP_UNDO_PLACE, stamp));
    BAD(wp_save_typed_minutes(core, seg_no_nul, 0));
    BAD(wp_save_typed_minutes(core, id_of("g0000000000000001"), 0));
    BAD(wp_change_folder(core, NULL));
    BAD(wp_set_device_name(core, NULL)); /* 1.15 */
    free(b.before.dirty);

    /* A good call does refresh: the task view of a task that is gone closes, its title goes, and
       nothing is committed for it.  wp_time_passed is such a call (it is no user action). */
    vec_check(core->ui.task_open && core->store.folder_error, NULL, "10.7",
              "an invalid call refreshed or ended the folder error");
    size_t own = own_len(&q);
    vec_check(wp_time_passed(core) == WP_OK, NULL, "10.7", "wp_time_passed after the invalid ones");
    vec_check(!core->ui.task_open, NULL, "10.7",
              "wp_time_passed did not close the task view of a deleted task");
    char *d = dump(&core->fields);
    vec_check(strcmp(d, "-") == 0 && own_len(&q) == own, NULL, "0.7",
              "the dirty title of the closed task view: %s", d);
    free(d);
    vec_check(core->store.folder_error, NULL, "3.10",
              "wp_time_passed ended the folder error (it is no user action)");
    seq_end(&q);

    /* What the controls can give at the edges of the checks is taken (and does what its rule says;
       the vectors check what). */
    api_start(&q, "day,2026-12-08," T1);
    core = q.core;
    wp_status st = WP_OK;
    for (size_t i = 0; i < args.good_icon_count && st == WP_OK; i++)
        st = wp_set_icon(core, t1, args.good_icons[i]);
    for (size_t i = 0; i < args.good_icon_count && st == WP_OK; i++)
        st = wp_set_step_icon(core, s1, args.good_icons[i]);
    for (size_t i = 0; i < args.good_prio_count && st == WP_OK; i++)
        st = wp_set_priority(core, t1, args.good_prio[i]);
    for (size_t i = 0; i < args.good_day_count && st == WP_OK; i++)
        for (size_t k = 0; k < args.good_part_count && st == WP_OK; k++)
            st = wp_put_on_day(core, t1, day_of(args.good_days[i]), args.good_part[k]);
    for (size_t i = 0; i < args.good_start_count && st == WP_OK; i++)
        st = wp_set_start(core, t1, args.good_start[i]);
    /* The add sheet's controls at the same edges (3.12). */
    for (size_t i = 0; i < args.good_day_count && st == WP_OK; i++)
        for (size_t k = 0; k < args.good_part_count && st == WP_OK; k++) {
            const wp_day good = day_of(args.good_days[i]);
            st = wp_open_add(core, &good, args.good_part[k]);
            if (st == WP_OK)
                st = wp_add_put_on_day(core, good, args.good_part[k]);
        }
    for (size_t i = 0; i < args.good_icon_count && st == WP_OK; i++)
        st = wp_add_set_icon(core, args.good_icons[i]);
    for (size_t i = 0; i < args.good_prio_count && st == WP_OK; i++)
        st = wp_add_set_priority(core, args.good_prio[i]);
    for (size_t i = 0; i < args.good_start_count && st == WP_OK; i++)
        st = wp_add_set_start(core, args.good_start[i]);
    vec_check(st == WP_OK, NULL, "3.3",
              "an argument at the edge of what a control gives: status %d", (int)st);
    seq_end(&q);
}

/* ---- After an exit status ------------------------------------------------------------------- */

/* Every entry point once with good arguments and once with bad ones; the statuses go to `out`. */
static size_t run_all(wp_core *core, wp_status *out)
{
    size_t n = 0;
    wp_day bad_day;
    memset(&bad_day, 0, sizeof bad_day);
    memcpy(bad_day.text, "2026-02-30", 11);
    wp_id t1 = id_of(T1), s1 = id_of(S1), s2 = id_of(S2), none = raw_id("");
    wp_day day = day_of("2026-12-08");
    wp_stamp stamp = {1, 2, "0123456789abcdef"}, bad_stamp = {1, 2, "nothex"};
#define R(expr) out[n++] = (expr)
    R(wp_folder_changed(core));
    R(wp_thirty_seconds_passed(core));
    R(wp_field_changed(core, (wp_field){WP_FIELD_CREATE_TODO, {{0}}, 0}, "x", NULL));
    R(wp_field_changed(core, (wp_field){WP_FIELD_BUDGET, {{0}}, 9}, "x", NULL));
    R(wp_field_enter(core, (wp_field){WP_FIELD_CREATE_TODO, {{0}}, 0}));
    R(wp_field_enter(core, (wp_field){(wp_field_kind)77, {{0}}, 0}));
    R(wp_show_view(core, WP_VIEW_TODO));
    R(wp_show_view(core, (wp_view)9));
    R(wp_show_previous_day(core));
    R(wp_show_next_day(core));
    R(wp_show_today(core));
    R(wp_open_task(core, t1));
    R(wp_open_task(core, none));
    R(wp_close_task(core, t1));
    R(wp_close_task(core, none));
    R(wp_open_panel(core, first_day(core)));
    R(wp_open_panel(core, bad_day));
    R(wp_set_day_count(core, 3));
    R(wp_set_day_count(core, 2));
    R(wp_close_panel(core));
    R(wp_open_note(core, t1, true));
    R(wp_open_note(core, none, false));
    R(wp_close_note(core, t1));
    R(wp_close_note(core, none));
    R(wp_unfold_steps(core, t1));
    R(wp_unfold_steps(core, none));
    R(wp_fold_steps(core, t1));
    R(wp_fold_steps(core, none));
    R(wp_set_icon(core, t1, "task"));
    R(wp_set_icon(core, t1, NULL));
    R(wp_set_icon(core, none, "task"));
    R(wp_set_priority(core, t1, 2));
    R(wp_set_priority(core, t1, 9));
    R(wp_tick(core, t1));
    R(wp_tick(core, none));
    R(wp_untick(core, t1));
    R(wp_untick(core, none));
    R(wp_delete_task(core, t1));
    R(wp_delete_task(core, none));
    R(wp_put_on_todo(core, t1));
    R(wp_put_on_todo(core, none));
    R(wp_put_on_day(core, t1, day, 1));
    R(wp_put_on_day(core, t1, day, 9));
    R(wp_put_on_day(core, none, day, 1));
    R(wp_set_start(core, t1, 600));
    R(wp_set_start(core, t1, 5000));
    R(wp_set_start(core, none, 600));
    R(wp_clear_start(core, t1));
    R(wp_clear_start(core, none));
    R(wp_tick_step(core, s1));
    R(wp_tick_step(core, none));
    R(wp_untick_step(core, s2));
    R(wp_untick_step(core, none));
    R(wp_delete_step(core, s1));
    R(wp_delete_step(core, none));
    R(wp_set_step_icon(core, s1, "code"));
    R(wp_set_step_icon(core, s1, NULL));
    R(wp_move_step(core, s1, NULL));
    R(wp_move_step(core, s1, &s2));
    R(wp_move_step(core, none, NULL));
    R(wp_move_step(core, s1, &t1));
    R(wp_change_folder_tapped(core));
    R(wp_change_folder(core, NEW));
    R(wp_change_folder(core, NULL));
    R(wp_move_to_next_day(core, t1));
    R(wp_move_to_next_day(core, none));
    R(wp_start_timer(core, t1));
    R(wp_start_timer(core, none));
    R(wp_stop_timer(core, t1));
    R(wp_stop_timer(core, none));
    R(wp_still_working(core));
    R(wp_stop_now(core));
    R(wp_save_minutes_spent(core));
    R(wp_undo(core, t1, WP_UNDO_PLACE, stamp));
    R(wp_undo(core, t1, (wp_undo_field)9, stamp));
    R(wp_undo(core, t1, WP_UNDO_PLACE, bad_stamp));
    R(wp_use_usual(core, t1, 7));
    R(wp_use_usual(core, none, 7));
    R(wp_keep_length(core, t1));
    R(wp_keep_length(core, none));
    R(wp_show_previous_month(core));
    R(wp_show_next_month(core));
    R(wp_show_this_month(core));
    R(wp_show_day(core, day));
    R(wp_show_day(core, bad_day));
    R(wp_open_add(core, &day, 1));
    R(wp_open_add(core, &bad_day, 1));
    R(wp_open_add(core, NULL, 0));
    R(wp_add_set_icon(core, "task"));
    R(wp_add_set_icon(core, NULL));
    R(wp_add_set_priority(core, 2));
    R(wp_add_set_priority(core, 9));
    R(wp_add_put_on_todo(core));
    R(wp_add_put_on_day(core, day, 1));
    R(wp_add_put_on_day(core, day, 9));
    R(wp_add_set_start(core, 600));
    R(wp_add_set_start(core, 5000));
    R(wp_add_clear_start(core));
    R(wp_add_delete_step(core, 1));
    R(wp_add_delete_step(core, 0));
    R(wp_add_save(core));
    R(wp_add_cancel(core));
    R(wp_time_passed(core));
    R(wp_set_device_name(core, "Office PC"));
    R(wp_set_device_name(core, NULL));
#undef R
    return n;
}

/* 0.1 and waypoint.h: after an exit status every entry point returns it, also with an argument that
   is invalid, does nothing (no host call, the dirty fields and the view as they were), and
   wp_screen_now returns NULL. */
static void check_after_exit(seq *q, wp_status want, const char *how)
{
    wp_core *core = q->core;
    snap before, after;
    take(q, &before);
    wp_status out[192];
    size_t n = run_all(core, out);
    for (size_t i = 0; i < n; i++)
        vec_check(out[i] == want, NULL, "0.1", "%s: entry point %zu returned %d, want %d", how, i,
                  (int)out[i], (int)want);
    const wp_screen *s = wp_screen_now(core);
    vec_check(s == NULL, NULL, "10.2", "%s: wp_screen_now gave a screen", how);
    s = wp_screen_now(core);
    vec_check(s == NULL, NULL, "10.2", "%s: wp_screen_now gave a screen the second time", how);
    take(q, &after);
    vec_check(same_snap(&before, &after, true), NULL, "0.1",
              "%s: an entry point after the exit did something (own log %zu was %zu, dirty %s was "
              "%s, view %s was %s, host calls %lu was %lu)",
              how, after.own, before.own, after.dirty, before.dirty, after.ui, before.ui,
              after.calls, before.calls);
    free(before.dirty);
    free(after.dirty);
}

static void test_after_exit(void)
{
    static const wp_status exits[] = {WP_EXIT_ALREADY_RUNNING, WP_EXIT_NO_LOCAL_DATA, WP_RESTART};
    static seq q;
    for (size_t e = 0; e < COUNT(exits); e++) {
        api_start(&q, "day,2026-12-08," T1);
        /* A dirty field and a folder error are there: nothing of them is touched. */
        wp_field_changed(q.core, (wp_field){WP_FIELD_TITLE, {{0}}, 0}, "Typed", NULL);
        q.core->store.folder_error = true;
        q.core->store.exit = exits[e];
        check_after_exit(&q, exits[e], "an exit set");
        seq_end(&q);
    }
    /* The real restart of 3.10: the app has ended with WP_RESTART. */
    api_start(&q, "settings,2026-12-08,-");
    wp_status s = wp_change_folder(q.core, NEW);
    vec_check(s == WP_RESTART, NULL, "3.10", "setup: wp_change_folder in Settings gave %d", (int)s);
    check_after_exit(&q, WP_RESTART, "after the folder change");
    seq_end(&q);
}

/* ---- wp_change_folder outside Settings -------------------------------------------------------- */

static bool private_is(wp_fake *dev, const char *key, const char *text)
{
    size_t len;
    const uint8_t *v = wp_fake_get(dev, key, &len);
    return v && len == strlen(text) && memcmp(v, text, len) == 0;
}

static void test_change_folder_view(void)
{
    static seq q;
    const char *outside[] = {"day,2026-12-08,-", "todo,2026-12-08,-", ("day,2026-12-08," T1)};
    for (size_t i = 0; i < COUNT(outside); i++) {
        api_start(&q, outside[i]);
        wp_core *core = q.core;
        core->store.folder_error = true;
        wp_field f = {WP_FIELD_CREATE_TODO, {{0}}, 0};
        wp_field_changed(core, f, "typed", NULL);
        wp_fake_folder *nf = wp_fake_folder_find(&q.dev, NEW);
        size_t files = nf->count;
        char ui0[160], ui1[160];
        ui_text(core, ui0, sizeof ui0);
        wp_status s = wp_change_folder(core, NEW);
        ui_text(core, ui1, sizeof ui1);
        vec_check(s == WP_OK, NULL, "3.10", "%s: wp_change_folder outside Settings gave %d",
                  outside[i], (int)s);
        vec_check(private_is(&q.dev, WP_KEY_FOLDER, ROOT) && nf->count == files &&
                      core->store.exit == WP_OK,
                  NULL, "3.10", "%s: wp_change_folder outside Settings changed the folder",
                  outside[i]);
        vec_check(strcmp(ui0, ui1) == 0, NULL, "10.2", "%s: the view changed: %s, was %s",
                  outside[i], ui1, ui0);
        vec_check(!core->store.folder_error, NULL, "3.10",
                  "%s: the call outside Settings is a user action: the folder error stays",
                  outside[i]);
        core->store.folder_error = true;
        s = wp_change_folder_tapped(core);
        vec_check(s == WP_OK && !core->store.folder_error && core->store.exit == WP_OK, NULL,
                  "3.10", "%s: the tap outside Settings: status %d, folder error %d", outside[i],
                  (int)s, (int)core->store.folder_error);
        /* In Settings the same call changes the folder. */
        vec_check(wp_show_view(core, WP_VIEW_SETTINGS) == WP_OK, NULL, "10.2", "setup: Settings");
        s = wp_change_folder(core, NEW);
        vec_check(s == WP_RESTART && private_is(&q.dev, WP_KEY_FOLDER, NEW), NULL, "3.10",
                  "%s: wp_change_folder in Settings gave %d", outside[i], (int)s);
        seq_end(&q);
    }
    /* A dirty field is committed by the tap and by the call, in any view (0.7). */
    api_start(&q, "day,2026-12-08," T1);
    wp_field title = {WP_FIELD_TITLE, {{0}}, 0};
    wp_field_changed(q.core, title, "Typed", NULL);
    size_t own = own_len(&q);
    vec_check(wp_change_folder_tapped(q.core) == WP_OK && own_len(&q) > own, NULL, "0.7",
              "the tap on Change outside Settings did not commit the dirty title");
    vec_check(q.core->ui.task_open && q.core->ui.view == WP_VIEW_DAY, NULL, "10.2",
              "the tap on Change outside Settings changed the view");
    seq_end(&q);
}

/* ---- wp_screen_now is no user action ---------------------------------------------------------- */

static void test_screen_not_an_action(void)
{
    static seq q;
    api_start(&q, "day,2026-12-08," T1);
    wp_core *core = q.core;
    wp_field_changed(core, (wp_field){WP_FIELD_TITLE, {{0}}, 0}, "Typed", NULL);
    core->store.folder_error = true;
    snap before, after;
    take(&q, &before);
    const wp_screen *s = wp_screen_now(core);
    vec_check(s != NULL && s->view == WP_VIEW_DAY && s->task != NULL, NULL, "10.7",
              "wp_screen_now: no screen of the open task view");
    vec_check(s && s->task_title.content && strcmp(s->task_title.content, "Typed") == 0, NULL,
              "0.7", "the shown title is not the dirty content");
    take(&q, &after);
    vec_check(same_snap(&before, &after, false), NULL, "3.10",
              "wp_screen_now committed a field, ended the folder error or called the host");
    /* It does what happens by itself: the task view of a task that is gone closes. */
    uint8_t line[512];
    size_t n = make_line(line, sizeof line, 1800000000500, "[\"" T1 "\",\"deleted\",true]");
    bool valid = false;
    wp_test_apply_line(core, line, n, &valid);
    s = wp_screen_now(core);
    vec_check(s != NULL && s->task == NULL && !core->ui.task_open, NULL, "10.7",
              "wp_screen_now left the task view of a deleted task open");
    char *d = dump(&core->fields);
    vec_check(strcmp(d, "-") == 0 && core->store.folder_error, NULL, "0.7",
              "after the task view closed: dirty %s, folder error %d", d,
              (int)core->store.folder_error);
    free(d);
    /* Two screens in a row are the same, and an earlier one is not needed any more. */
    wp_buf a, b2;
    wp_buf_init(&a);
    wp_buf_init(&b2);
    s = wp_screen_now(core);
    screen_json(&a, s);
    s = wp_screen_now(core);
    screen_json(&b2, s);
    vec_check(strcmp((const char *)a.data, (const char *)b2.data) == 0, NULL, "10.2",
              "two screens of the same state differ");
    wp_buf_free(&a);
    wp_buf_free(&b2);
    free(before.dirty);
    free(after.dirty);
    seq_end(&q);
}

/* ---- Every allocation failing in turn --------------------------------------------------------- */

static void force_id(seq *q, uint8_t tag)
{
    uint8_t id[8] = {0, 0, 0, 0, 0, 0, 0x77, tag};
    clear_forced(&q->dev);
    wp_fake_force(&q->dev, id, sizeof id);
}

#define CALL(name, expr)                                                                           \
    static wp_status name(wp_core *core)                                                           \
    {                                                                                              \
        return (expr);                                                                             \
    }
#define ID1 id_of(T1)
#define ID2 id_of(T2)
#define ID3 id_of(T3)
CALL(c_show_todo, wp_show_view(core, WP_VIEW_TODO))
CALL(c_show_settings, wp_show_view(core, WP_VIEW_SETTINGS))
CALL(c_show_day, wp_show_view(core, WP_VIEW_DAY))
CALL(c_previous, wp_show_previous_day(core))
CALL(c_next, wp_show_next_day(core))
CALL(c_today, wp_show_today(core))
CALL(c_open_task, wp_open_task(core, ID2))
CALL(c_close_task, wp_close_task(core, ID1))
CALL(c_open_panel, wp_open_panel(core, first_day(core)))
CALL(c_close_panel, wp_close_panel(core))
CALL(c_open_note, wp_open_note(core, ID1, true))
CALL(c_close_note, wp_close_note(core, ID1))
CALL(c_set_icon, wp_set_icon(core, ID1, wp_values_icon_name(2)))
CALL(c_set_prio, wp_set_priority(core, ID1, 2))
CALL(c_tick, wp_tick(core, ID1))
CALL(c_untick, wp_untick(core, ID2))
CALL(c_delete_task, wp_delete_task(core, ID1))
CALL(c_to_todo, wp_put_on_todo(core, ID1))
CALL(c_to_day, wp_put_on_day(core, ID3, day_of("2026-12-09"), 2))
CALL(c_set_start, wp_set_start(core, ID1, 600))
CALL(c_clear_start, wp_clear_start(core, ID2))
CALL(c_tick_step, wp_tick_step(core, id_of(S1)))
CALL(c_unfold, wp_unfold_steps(core, ID1))
CALL(c_fold, wp_fold_steps(core, ID1))
CALL(c_untick_step, wp_untick_step(core, id_of(S2)))
CALL(c_delete_step, wp_delete_step(core, id_of(S1)))
CALL(c_step_icon, wp_set_step_icon(core, id_of(S1), wp_values_icon_name(3)))
CALL(c_move_step, wp_move_step(core, id_of(S2), &(wp_id){S1}))
CALL(c_move_step_end, wp_move_step(core, id_of(S1), NULL))
CALL(c_tapped, wp_change_folder_tapped(core))
CALL(c_change, wp_change_folder(core, NEW))
CALL(c_move_next, wp_move_to_next_day(core, ID1))
CALL(c_start_timer, wp_start_timer(core, ID1))
CALL(c_stop_timer, wp_stop_timer(core, ID1))
CALL(c_still, wp_still_working(core))
CALL(c_stop_now, wp_stop_now(core))
CALL(c_save, wp_save_minutes_spent(core))
CALL(c_undo, wp_undo(core, ID1, WP_UNDO_PLACE, ((wp_stamp){1, 2, "0123456789abcdef"})))
CALL(c_use, wp_use_usual(core, ID1, 7))
CALL(c_keep, wp_keep_length(core, ID1))
CALL(c_time, wp_time_passed(core))
CALL(c_enter_length, wp_field_enter(core, (wp_field){WP_FIELD_LENGTH, {{0}}, 0}))
CALL(c_add_save, wp_add_save(core))
CALL(c_enter_add_title, wp_field_enter(core, (wp_field){WP_FIELD_ADD_TITLE, {{0}}, 0}))
CALL(c_enter_add_step, wp_field_enter(core, (wp_field){WP_FIELD_ADD_STEP, {{0}}, 0}))
CALL(c_open_add, wp_open_add(core, NULL, 0))
CALL(c_show_month, wp_show_view(core, WP_VIEW_MONTH))
/* 6.6, 7.3: what type_in left (TYPE_TYPED, TYPE_SAVED): the `done` the task view showed and the
   offer of the typed segment. */
static int64_t typed_done_seen;
static wp_undo_offer typed_offer_seen;
CALL(c_save_typed, wp_save_typed_minutes(core, ID1, typed_done_seen))
CALL(c_undo_typed, wp_undo(core, typed_offer_seen.task, WP_UNDO_SEGMENT, typed_offer_seen.stamp))

typedef enum {
    TYPE_NONE,
    TYPE_TITLE,
    TYPE_BUDGET,
    TYPE_ADD,
    TYPE_ADD_TODO,
    TYPE_TYPED, /* 6.6: T1 ticked now, its task view open, "25" in "How long did it take?" */
    TYPE_SAVED  /* and saved: a typed segment on offer (7.5) */
} typed_in;

typedef struct ocase {
    const char *name;
    const char *ui;
    wp_status (*call)(wp_core *);
    typed_in typed;
    bool cache_fail; /* the next cache transaction fails: step 6 of 1.12, then 1.9's rebuild */
} ocase;

static void type_in(wp_core *core, typed_in t)
{
    if (t == TYPE_TITLE)
        wp_field_changed(core, (wp_field){WP_FIELD_TITLE, {{0}}, 0}, "New title", NULL);
    else if (t == TYPE_BUDGET)
        wp_field_changed(core, (wp_field){WP_FIELD_BUDGET, {{0}}, 3}, "120", NULL);
    else if (t == TYPE_TYPED || t == TYPE_SAVED) {
        wp_tick(core, ID1);
        wp_open_task(core, ID1);
        wp_field_changed(core, (wp_field){WP_FIELD_TYPED_MINUTES, {{0}}, 0}, "25", NULL);
        const wp_screen *s = wp_screen_now(core);
        typed_done_seen = s ? s->typed_done : 0;
        if (t == TYPE_SAVED) {
            wp_save_typed_minutes(core, ID1, typed_done_seen);
            s = wp_screen_now(core);
            memset(&typed_offer_seen, 0, sizeof typed_offer_seen);
            if (s && s->task)
                typed_offer_seen = s->task->typed_undo;
            vec_check(typed_offer_seen.text != NULL && typed_offer_seen.field == WP_UNDO_SEGMENT,
                      NULL, "7.5", "setup: no \"Saved 25 min\" offer after the Save");
        }
    } else if (t == TYPE_ADD || t == TYPE_ADD_TODO) {
        /* 3.12: a draft with a title, a length, a start time and two steps (on the To-do list:
           the title alone), and a third step typed but not entered. */
        const wp_day d = day_of("2026-12-08");
        wp_open_add(core, t == TYPE_ADD ? &d : NULL, 1);
        wp_field_changed(core, (wp_field){WP_FIELD_ADD_TITLE, {{0}}, 0}, "New task", NULL);
        if (t == TYPE_ADD) {
            wp_add_set_start(core, 600);
            wp_add_set_priority(core, 2);
            wp_add_set_icon(core, "run");
            wp_field_changed(core, (wp_field){WP_FIELD_ADD_LENGTH, {{0}}, 0}, "45", NULL);
            const wp_field step = {WP_FIELD_ADD_STEP, {{0}}, 0};
            wp_field_changed(core, step, "One", NULL);
            wp_field_enter(core, step);
            wp_field_changed(core, step, "Two", NULL);
            wp_field_enter(core, step);
            wp_field_changed(core, step, "Three", NULL);
        }
    }
}

static wp_status run_ocase(seq *q, const ocase *c)
{
    force_id(q, 0x42);
    if (c->cache_fail)
        wp_test_fail_cache(q->core, 0, 1);
    return c->call(q->core);
}

/* What a case left: own log (hex of what it gained), view state, dirty fields. */
typedef struct outcome {
    char *tail;
    char ui[160];
    char *dirty;
} outcome;

static void outcome_take(seq *q, size_t from, outcome *o)
{
    o->tail = own_tail_hex(q, from);
    ui_text(q->core, o->ui, sizeof o->ui);
    o->dirty = dump(&q->core->fields);
}

static void outcome_free(outcome *o)
{
    free(o->tail);
    free(o->dirty);
}

static void sweep_case(const ocase *c)
{
    static seq q;
    outcome start, clean;
    /* The clean run: what the call does with memory and with the state. */
    api_start(&q, c->ui);
    type_in(q.core, c->typed);
    size_t len0 = own_len(&q);
    outcome_take(&q, len0, &start);
    wp_status st = run_ocase(&q, c);
    vec_check(st == WP_OK, NULL, "0.1", "%s: the clean run gave status %d", c->name, (int)st);
    outcome_take(&q, len0, &clean);
    seq_end(&q);

    bool done = false;
    for (long k = 0; k < 3000 && !done; k++) {
        api_start(&q, c->ui);
        type_in(q.core, c->typed);
        wp_buf_fail_after(k);
        st = run_ocase(&q, c);
        wp_buf_fail_after(-1);
        outcome got;
        outcome_take(&q, len0, &got);
        vec_check(st == WP_OK || st == WP_NO_MEMORY, NULL, "0.1",
                  "%s: allocation %ld failing: status %d", c->name, k, (int)st);
        if (st == WP_OK) {
            vec_check(
                strcmp(got.tail, clean.tail) == 0 && strcmp(got.ui, clean.ui) == 0 &&
                    strcmp(got.dirty, clean.dirty) == 0,
                NULL, "0.1",
                "%s: allocation %ld failing but the call went well: own log %s ui %s dirty %s",
                c->name, k, got.tail, got.ui, got.dirty);
            done = true;
        } else {
            /* waypoint.h WP_NO_MEMORY: an edit that was made stays made; what is shown is
               never half changed: the view state and the dirty fields are as before the call or
               as after it, whole. */
            vec_check(strcmp(got.tail, "-") == 0 || strcmp(got.tail, clean.tail) == 0, NULL, "0.1",
                      "%s: allocation %ld failing: the own log gained %s, want nothing or %s",
                      c->name, k, got.tail, clean.tail);
            /* (Not after a failed cache transaction: 1.9's rebuild that ran out of memory leaves
               a cache that holds less than the folder until the next read pass, and a task view
               whose task is not in it closes by itself, 10.7.  Reported to the planner.) */
            if (!c->cache_fail)
                vec_check(strcmp(got.ui, start.ui) == 0 || strcmp(got.ui, clean.ui) == 0, NULL,
                          "10.2",
                          "%s: allocation %ld failing: the view state is %s, was %s, would be %s",
                          c->name, k, got.ui, start.ui, clean.ui);
            vec_check(strcmp(got.dirty, start.dirty) == 0 || strcmp(got.dirty, clean.dirty) == 0,
                      NULL, "0.7",
                      "%s: allocation %ld failing: the dirty fields are %s, were %s, would be %s",
                      c->name, k, got.dirty, start.dirty, clean.dirty);
            if (strcmp(got.tail, "-") != 0)
                vec_check(strcmp(got.dirty, clean.dirty) == 0, NULL, "0.7",
                          "%s: allocation %ld failing after the edit: dirty %s, want %s", c->name,
                          k, got.dirty, clean.dirty);
            /* The core stays usable: what a failed rebuild left over is cleared, the line an
               edit left unapplied is applied by a read pass, a screen can be drawn. */
            wp_test_fail_cache(q.core, 0, 0);
            wp_status r = wp_folder_changed(q.core);
            vec_check(r == WP_OK, NULL, "1.12", "%s: the read pass after allocation %ld: %d",
                      c->name, k, (int)r);
            const wp_screen *s = wp_screen_now(q.core);
            vec_check(s != NULL && screen_unset(s) == NULL, NULL, "10.2",
                      "%s: no screen after allocation %ld failed", c->name, k);
        }
        outcome_free(&got);
        seq_end(&q);
    }
    vec_check(done, NULL, "0.1", "%s still fails with 3000 allocations allowed", c->name);
    outcome_free(&start);
    outcome_free(&clean);
}

/* 10.10: the time of day of a clock read before the start of today the host gives, or more than
   1439 minutes after it (a day of 25 hours where the clocks go back, or midnight passing between
   the two reads): held to 0..1439, the screen still drawn. */
static int64_t today_start_shift;
static int64_t shifted_today_start(void *ctx)
{
    const wp_fake *f = ctx;
    return f->now_ms / 86400000 * 86400000 + today_start_shift; /* the fake's offset is 0 */
}

static void test_time_of_day_held(void)
{
    static seq q;
    const int64_t shifts[] = {9 * 3600000LL, -25 * 3600000LL};
    for (size_t i = 0; i < COUNT(shifts); i++) {
        today_start_shift = shifts[i];
        today_start_override = shifted_today_start;
        api_start(&q, "day,2026-12-08,-");
        today_start_override = NULL;
        const wp_screen *s = wp_screen_now(q.core);
        vec_check(s != NULL && screen_unset(s) == NULL, NULL, "10.10",
                  "no screen with the start of today %lld ms from midnight", (long long)shifts[i]);
        seq_end(&q);
    }
}

/* 6.6, 7.3, 7.5: the Undo of a typed segment of T1 while its card is not shown does nothing; a
   segment another install wrote over is not offered and T1 is untimed again; a second Save offers
   its own segment, whatever the order of the two ids; the controls do nothing while the folder is
   unavailable (1.10). */
static const char *typed_line(wp_core *core)
{
    const wp_screen *s = wp_screen_now(core);
    return s && s->task ? s->task->typed_undo.text : NULL;
}

static void test_typed_offers(void)
{
    static seq q;
    api_start(&q, "day,2026-12-08," T1);
    wp_core *core = q.core;
    type_in(core, TYPE_TYPED);
    const uint8_t high[8] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xf0};
    const uint8_t mid[8] = {0x80, 0, 0, 0, 0, 0, 0, 1};
    const uint8_t low[8] = {0, 0, 0, 0, 0, 0, 0, 1};
    clear_forced(&q.dev);
    wp_fake_force(&q.dev, high, sizeof high);
    vec_check(wp_save_typed_minutes(core, ID1, typed_done_seen) == WP_OK && typed_line(core), NULL,
              "6.6", "setup: Save of 25 minutes offers no Undo");
    const wp_undo_offer first = wp_screen_now(core)->task->typed_undo;
    size_t own = own_len(&q);

    /* Not on the card shown: Settings. */
    vec_check(wp_show_view(core, WP_VIEW_SETTINGS) == WP_OK &&
                  wp_undo(core, first.task, WP_UNDO_SEGMENT, first.stamp) == WP_OK &&
                  own_len(&q) == own,
              NULL, "7.5", "Undo of a typed segment whose card is not shown did something");
    vec_check(wp_show_view(core, WP_VIEW_DAY) == WP_OK, NULL, "10.1", "setup: the day");

    /* The field is not there with no task view open (Settings closed it). */
    wp_field_changed(core, (wp_field){WP_FIELD_TYPED_MINUTES, {{0}}, 0}, "40", NULL);
    vec_check(!core->fields.typed_minutes.dirty && wp_open_task(core, ID1) == WP_OK, NULL, "6.6",
              "the typed field changed with no task view open");

    /* Another install writes the segment over, later: no offer, the field is back. */
    char w[256];
    uint8_t buf[512];
    snprintf(w, sizeof w, "[\"%s\",\"seg\",null]", first.task.text);
    const size_t n = make_line(buf, sizeof buf, q.dev.now_ms + 600000, w);
    wp_fake_file *f = wp_fake_file_find(wp_fake_folder_find(&q.dev, ROOT), OTHER_LOG);
    uint8_t *all = malloc(f->len + n);
    if (!all)
        vec_die("out of memory");
    memcpy(all, f->data, f->len);
    memcpy(all + f->len, buf, n);
    wp_fake_deliver(wp_fake_folder_find(&q.dev, ROOT), OTHER_LOG, all, f->len + n);
    free(all);
    vec_check(wp_folder_changed(core) == WP_OK && typed_line(core) == NULL &&
                  wp_screen_now(core)->typed_label != NULL,
              NULL, "7.5", "a typed segment written over by another install is still offered");

    /* T3 ticked on the To-do list and saved, its segment's id before every other: each card
       offers its own, T3's an older segment before a newer one of T1 in the slots. */
    vec_check(wp_show_view(core, WP_VIEW_TODO) == WP_OK && wp_tick(core, id_of(T3)) == WP_OK &&
                  wp_open_task(core, id_of(T3)) == WP_OK &&
                  wp_field_changed(core, (wp_field){WP_FIELD_TYPED_MINUTES, {{0}}, 0}, "10",
                                   NULL) == WP_OK,
              NULL, "6.6", "setup: T3 ticked, its task view open, 10 typed");
    clear_forced(&q.dev);
    wp_fake_force(&q.dev, low, sizeof low);
    vec_check(wp_save_typed_minutes(core, id_of(T3), wp_screen_now(core)->typed_done) == WP_OK &&
                  typed_line(core) &&
                  strcmp(wp_screen_now(core)->task->typed_undo.task.text + 1, "0000000000000001") ==
                      0,
              NULL, "7.5", "T3's typed segment is not the one offered on its card");
    vec_check(wp_show_view(core, WP_VIEW_DAY) == WP_OK && wp_open_task(core, ID1) == WP_OK, NULL,
              "6.6", "setup: T1's task view again");

    /* A second Save, its id before the first's (the slots are kept in the order of the ids). */
    wp_field_changed(core, (wp_field){WP_FIELD_TYPED_MINUTES, {{0}}, 0}, "40", NULL);
    clear_forced(&q.dev);
    wp_fake_force(&q.dev, mid, sizeof mid);
    const int64_t done = wp_screen_now(core)->typed_done;
    vec_check(wp_save_typed_minutes(core, ID1, done) == WP_OK && typed_line(core) &&
                  strcmp(wp_screen_now(core)->task->typed_undo.task.text, first.task.text) != 0,
              NULL, "7.5", "the second typed segment is not the one offered");
    vec_check(wp_show_view(core, WP_VIEW_TODO) == WP_OK && wp_open_task(core, id_of(T3)) == WP_OK &&
                  typed_line(core) &&
                  strcmp(wp_screen_now(core)->task->typed_undo.task.text + 1, "0000000000000001") ==
                      0,
              NULL, "7.5", "T3's typed segment is not offered on its card after T1's");

    /* 1.10: unavailable, the Save does nothing. */
    own = own_len(&q);
    wp_fake_folder_find(&q.dev, ROOT)->available = false;
    vec_check(wp_folder_changed(core) == WP_OK && core->store.unavailable &&
                  wp_save_typed_minutes(core, ID1, done) == WP_OK && own_len(&q) == own,
              NULL, "1.10", "Save of typed minutes did something in Folder unavailable mode");
    seq_end(&q);
}

/* 1.9 at every place Save of the typed minutes, or the screen with that field typed in, reads
   the cache (6.6): the statement running there is interrupted, at each instruction of SQLite in
   turn.  The cache is remade and the app goes on (the screen drawn), or, when the cache cannot be
   deleted, ends; or the first allocation after the interrupt fails, and the next screen is drawn. */
static void fail_next_allocation(void)
{
    wp_buf_fail_after(0);
}

static void test_typed_cache_interrupted(void)
{
    static seq q;
    for (int what = 0; what < 6; what++) {
        const bool ends = what == 2 || what == 3, oom = what >= 4, save = what % 2 == 0;
        const char *name = save ? "Save" : "screen";
        long exits = 0;
        bool fired = true;
        for (long k = 0; fired; k++) {
            if (k > 60000)
                vec_die("typed: more than 60000 instructions");
            api_start(&q, "day,2026-12-08,-");
            type_in(q.core, TYPE_TYPED);
            sqlite3 *db = wp_cache_db(q.core->store.cache);
            const uint64_t serial = q.core->store.cache_serial;
            q.dev.fail_delete_cache = ends;
            sqh_on_fire = oom ? fail_next_allocation : NULL;
            sqh_arm(db, SQH_INTERRUPT, k);
            const wp_screen *s = NULL;
            wp_status st = WP_OK;
            if (save)
                st = wp_save_typed_minutes(q.core, ID1, typed_done_seen);
            else
                s = wp_screen_now(q.core);
            fired = sqh_fired();
            sqh_on_fire = NULL;
            wp_buf_fail_after(-1);
            if (q.core->store.cache != NULL && q.core->store.cache_serial == serial)
                sqh_unarm(db);
            else
                sqh_left = -1;
            q.dev.fail_delete_cache = false;
            if (!save)
                st = s != NULL || oom ? WP_OK : q.core->store.exit;
            else if (oom && st == WP_NO_MEMORY)
                st = WP_OK; /* the core stays usable */
            vec_check(st == q.core->store.exit &&
                          (st == WP_OK || (ends && fired && st == WP_EXIT_NO_LOCAL_DATA)),
                      NULL, "1.9", "typed (%s), instruction %ld interrupted: status %d, exit %d",
                      name, k, (int)st, (int)q.core->store.exit);
            if (st != WP_OK)
                exits++;
            vec_check((st == WP_OK) == (wp_screen_now(q.core) != NULL), NULL, "1.9",
                      "typed (%s), instruction %ld interrupted: status %d and the screen", name, k,
                      (int)st);
            seq_end(&q);
        }
        vec_check(!ends || exits > 0, NULL, "1.9", "typed (%s): no interrupted run ended the app",
                  name);
    }
}

static void test_out_of_memory(void)
{
    const char *day = "day,2026-12-08,-", *day_t1 = "day,2026-12-08," T1,
               *todo = "todo,2026-12-08,-", *settings = "settings,2026-12-08,-";
    const ocase cases[] = {
        {"wp_show_view todo", day, c_show_todo, TYPE_NONE, false},
        {"wp_show_view settings", day_t1, c_show_settings, TYPE_NONE, false},
        {"wp_show_view day (the view shown)", day, c_show_day, TYPE_NONE, false},
        {"wp_show_view with a dirty title", day_t1, c_show_todo, TYPE_TITLE, false},
        {"wp_show_previous_day", day_t1, c_previous, TYPE_NONE, false},
        {"wp_show_next_day", day, c_next, TYPE_NONE, false},
        {"wp_show_today", day_t1, c_today, TYPE_NONE, false},
        {"wp_show_today with a dirty title", day_t1, c_today, TYPE_TITLE, false},
        {"wp_field_enter in another field than the dirty title", day_t1, c_enter_length, TYPE_TITLE,
         false},
        {"wp_field_enter in another field, the cache failing", day_t1, c_enter_length, TYPE_TITLE,
         true},
        {"wp_open_task", day, c_open_task, TYPE_NONE, false},
        {"wp_open_task with a dirty title", day_t1, c_open_task, TYPE_TITLE, false},
        {"wp_close_task", day_t1, c_close_task, TYPE_NONE, false},
        {"wp_close_task with a dirty title", day_t1, c_close_task, TYPE_TITLE, false},
        {"wp_open_panel", day, c_open_panel, TYPE_NONE, false},
        {"wp_close_panel", day, c_close_panel, TYPE_NONE, false},
        {"wp_open_note", day_t1, c_open_note, TYPE_NONE, false},
        {"wp_close_note", day_t1, c_close_note, TYPE_NONE, false},
        {"wp_set_icon", day_t1, c_set_icon, TYPE_NONE, false},
        {"wp_set_priority", day_t1, c_set_prio, TYPE_NONE, false},
        {"wp_tick", day, c_tick, TYPE_NONE, false},
        {"wp_untick", day, c_untick, TYPE_NONE, false},
        {"wp_delete_task", day_t1, c_delete_task, TYPE_NONE, false},
        {"wp_put_on_todo", day, c_to_todo, TYPE_NONE, false},
        {"wp_put_on_day", todo, c_to_day, TYPE_NONE, false},
        {"wp_set_start", day_t1, c_set_start, TYPE_NONE, false},
        {"wp_clear_start", day_t1, c_clear_start, TYPE_NONE, false},
        {"wp_tick_step", day_t1, c_tick_step, TYPE_NONE, false},
        {"wp_unfold_steps", day, c_unfold, TYPE_NONE, false},
        {"wp_unfold_steps with a dirty title", day_t1, c_unfold, TYPE_TITLE, false},
        {"wp_fold_steps", day, c_fold, TYPE_NONE, false},
        {"wp_untick_step", day_t1, c_untick_step, TYPE_NONE, false},
        {"wp_delete_step", day_t1, c_delete_step, TYPE_NONE, false},
        {"wp_set_step_icon", day_t1, c_step_icon, TYPE_NONE, false},
        {"wp_move_step before", day_t1, c_move_step, TYPE_NONE, false},
        {"wp_move_step at the end", day_t1, c_move_step_end, TYPE_NONE, false},
        {"wp_change_folder_tapped", settings, c_tapped, TYPE_NONE, false},
        {"wp_change_folder_tapped with a dirty budget", settings, c_tapped, TYPE_BUDGET, false},
        {"wp_change_folder outside Settings", day, c_change, TYPE_NONE, false},
        {"wp_move_to_next_day", day, c_move_next, TYPE_NONE, false},
        {"wp_start_timer", day, c_start_timer, TYPE_NONE, false},
        {"wp_stop_timer", day, c_stop_timer, TYPE_NONE, false},
        {"wp_still_working", day, c_still, TYPE_NONE, false},
        {"wp_stop_now", day, c_stop_now, TYPE_NONE, false},
        {"wp_save_minutes_spent", day, c_save, TYPE_NONE, false},
        {"wp_undo", day, c_undo, TYPE_NONE, false},
        {"wp_use_usual", day_t1, c_use, TYPE_NONE, false},
        {"wp_keep_length", day_t1, c_keep, TYPE_NONE, false},
        {"wp_use_usual with a dirty title", day_t1, c_use, TYPE_TITLE, false},
        {"wp_time_passed", day_t1, c_time, TYPE_NONE, false},
        /* 3.12: Save writes the task and its steps in one edit; Enter in the title is Save;
           Enter in the step input adds a draft step (no edit). */
        {"wp_add_save", day, c_add_save, TYPE_ADD, false},
        {"wp_add_save on the To-do list", day, c_add_save, TYPE_ADD_TODO, false},
        {"wp_field_enter in the add sheet's title", day, c_enter_add_title, TYPE_ADD, false},
        {"wp_field_enter in the add sheet's step input", day, c_enter_add_step, TYPE_ADD, false},
        {"wp_open_add", day, c_open_add, TYPE_NONE, false},
        {"wp_show_view month", day_t1, c_show_month, TYPE_NONE, false},
        /* 6.6, 7.3: Save of the typed minutes writes one segment; its Undo writes `seg` null. */
        {"wp_save_typed_minutes", day, c_save_typed, TYPE_TYPED, false},
        {"wp_save_typed_minutes, the cache fails", day, c_save_typed, TYPE_TYPED, true},
        {"wp_undo of a typed segment", day, c_undo_typed, TYPE_SAVED, false},
        {"wp_add_save, the cache fails", day, c_add_save, TYPE_ADD, true},
        /* 1.9: the cache fails at step 6 of an edit; the rebuild runs after it (and may run out of
           memory): the edit stays made. */
        {"wp_tick, the cache fails", day, c_tick, TYPE_NONE, true},
        {"wp_delete_task, the cache fails", day_t1, c_delete_task, TYPE_NONE, true},
        {"wp_set_start, the cache fails", day_t1, c_set_start, TYPE_NONE, true},
        {"wp_move_step, the cache fails", day_t1, c_move_step, TYPE_NONE, true},
        {"wp_put_on_day, the cache fails", todo, c_to_day, TYPE_NONE, true},
        {"wp_show_view with a dirty title, the cache fails", day_t1, c_show_todo, TYPE_TITLE, true},
    };
    for (size_t i = 0; i < COUNT(cases); i++)
        sweep_case(&cases[i]);
}

/* wp_screen_now with every allocation failing in turn: NULL, or the screen of a clean run; after a
   NULL the state shown is as it was and the next call gives the screen. */
static void test_screen_out_of_memory(void)
{
    const char *states[] = {"day,2026-12-08,-",      ("day,2026-12-08," T1), "todo,2026-12-08,-",
                            "settings,2026-12-08,-", "month (10.9)",         "the add sheet (3.12)",
                            "typed (6.6)",           "saved (6.6, 7.5)"};
    static seq q;
    for (size_t i = 0; i < COUNT(states); i++) {
        api_start(&q, i < 4 ? states[i] : "day,2026-12-08,-");
        wp_core *core = q.core;
        wp_field_changed(core, (wp_field){WP_FIELD_CREATE_TODO, {{0}}, 0}, "typed", NULL);
        if (i == 4)
            vec_check(wp_show_view(core, WP_VIEW_MONTH) == WP_OK, NULL, "10.9", "setup: month");
        if (i == 5)
            type_in(core, TYPE_ADD);
        if (i >= 6)
            type_in(core, i == 6 ? TYPE_TYPED : TYPE_SAVED);
        wp_buf clean;
        wp_buf_init(&clean);
        const wp_screen *s = wp_screen_now(core);
        vec_check(s != NULL, NULL, "10.2", "%s: the clean screen is NULL", states[i]);
        if (!s) {
            seq_end(&q);
            continue;
        }
        screen_json(&clean, s);
        bool done = false;
        for (long k = 0; k < 3000 && !done; k++) {
            snap before, after;
            take(&q, &before);
            wp_buf_fail_after(k);
            s = wp_screen_now(core);
            wp_buf_fail_after(-1);
            take(&q, &after);
            vec_check(same_snap(&before, &after, false), NULL, "0.1",
                      "%s: allocation %ld failing in wp_screen_now changed the state", states[i],
                      k);
            free(before.dirty);
            free(after.dirty);
            if (s) {
                wp_buf got;
                wp_buf_init(&got);
                screen_json(&got, s);
                vec_check(strcmp((const char *)got.data, (const char *)clean.data) == 0, NULL,
                          "10.2", "%s: allocation %ld failing but a screen came, and it differs",
                          states[i], k);
                wp_buf_free(&got);
                done = true;
            }
        }
        vec_check(done, NULL, "10.2", "%s: wp_screen_now still fails with 3000 allocations allowed",
                  states[i]);
        s = wp_screen_now(core);
        wp_buf again;
        wp_buf_init(&again);
        if (s)
            screen_json(&again, s);
        vec_check(s != NULL && strcmp((const char *)again.data, (const char *)clean.data) == 0,
                  NULL, "10.2", "%s: the screen after the failures differs", states[i]);
        wp_buf_free(&again);
        wp_buf_free(&clean);
        seq_end(&q);
    }
}

/* ---- A scripted session with every allocation failing in turn --------------------------------- */

static void copy_folder(wp_fake *from, wp_fake *to)
{
    wp_fake_folder *src = wp_fake_folder_find(from, ROOT);
    wp_fake_folder *dst = wp_fake_mkdir(to, ROOT);
    for (size_t i = 0; src && i < src->count; i++)
        if (src->files[i]->exists)
            wp_fake_deliver(dst, src->files[i]->name, src->files[i]->data, src->files[i]->len);
}

/* The calls of a session: the task views, a tick, a put on a day, a start time, a step move, a
   typed title and an Enter, the views and days, a delete.  Returns false when a call gave a status
   other than WP_OK or WP_NO_MEMORY. */
static bool run_session(seq *q, bool *all_ok)
{
    wp_core *core = q->core;
    wp_field title = {WP_FIELD_TITLE, {{0}}, 0}, create = {WP_FIELD_CREATE_TODO, {{0}}, 0};
    wp_status st[40];
    size_t n = 0;
    *all_ok = true;
#define STEP(expr)                                                                                 \
    do {                                                                                           \
        force_id(q, (uint8_t)n);                                                                   \
        st[n++] = (expr);                                                                          \
    } while (0)
    STEP(wp_open_task(core, id_of(T1)));
    STEP(wp_field_changed(core, title, "Renamed", NULL));
    STEP(wp_tick_step(core, id_of(S1)));
    STEP(wp_set_start(core, id_of(T1), 600));
    STEP(wp_set_priority(core, id_of(T1), 3));
    STEP(wp_move_step(core, id_of(S2), &(wp_id){S1}));
    STEP(wp_close_task(core, id_of(T1)));
    STEP(wp_show_next_day(core));
    STEP(wp_show_previous_day(core));
    STEP(wp_tick(core, id_of(T2)));
    STEP(wp_untick(core, id_of(T2)));
    STEP(wp_field_changed(core, create, "Fresh", NULL));
    STEP(wp_show_view(core, WP_VIEW_TODO));
    STEP(wp_put_on_day(core, id_of(T3), day_of("2026-12-09"), 2));
    STEP(wp_put_on_todo(core, id_of(T2)));
    STEP(wp_field_enter(core, create));
    STEP(wp_show_view(core, WP_VIEW_DAY));
    STEP(wp_open_task(core, id_of(T1)));
    STEP(wp_clear_start(core, id_of(T1)));
    STEP(wp_delete_step(core, id_of(S2)));
    STEP(wp_time_passed(core));
    STEP(wp_delete_task(core, id_of(T1)));
    STEP(wp_show_today(core));
    STEP(wp_show_view(core, WP_VIEW_SETTINGS));
    STEP(wp_field_changed(core, (wp_field){WP_FIELD_BUDGET, {{0}}, 1}, "90", NULL));
    STEP(wp_change_folder_tapped(core));
    STEP(wp_show_view(core, WP_VIEW_DAY));
    (void)wp_screen_now(core);
#undef STEP
    for (size_t i = 0; i < n; i++) {
        if (st[i] != WP_OK)
            *all_ok = false;
        if (st[i] != WP_OK && st[i] != WP_NO_MEMORY)
            return false;
    }
    return true;
}

static void test_session(void)
{
    static seq q;
    bool done = false;
    for (long k = 0; k < 6000 && !done; k++) {
        api_start(&q, "day,2026-12-08,-");
        bool all_ok;
        wp_buf_fail_after(k);
        bool sane = run_session(&q, &all_ok);
        wp_buf_fail_after(-1);
        vec_check(sane, NULL, "0.1",
                  "the session with allocation %ld failing: a status that is neither OK nor out of "
                  "memory",
                  k);
        if (all_ok)
            done = true;
        /* The survivor is usable: what a failed rebuild left over is cleared, a read pass applies
           what the own log holds, the screen can be drawn, and it is what a new core reading the
           same folder shows once it is in the same view. */
        wp_test_fail_cache(q.core, 0, 0);
        /* 10 seconds on, the survivor's undo slots are gone (7.4), as a new core has none: its
           next_change is then the same. */
        q.dev.now_ms += WP_UNDO_MS;
        vec_check(wp_folder_changed(q.core) == WP_OK, NULL, "1.12",
                  "the read pass after the session with allocation %ld failing", k);
        vec_check(wp_show_view(q.core, WP_VIEW_DAY) == WP_OK && wp_show_today(q.core) == WP_OK,
                  NULL, "10.2", "the views after the session with allocation %ld failing", k);
        /* A create input left dirty by an Enter that ran out of memory is not in the folder, and
           the Day view shows the To-do list's (10.2): such content is not compared. */
        wp_fields_discard_all(&q.core->fields);
        const wp_screen *s = wp_screen_now(q.core);
        wp_buf mine;
        wp_buf_init(&mine);
        vec_check(s != NULL, NULL, "10.2",
                  "no screen after the session with allocation %ld failing", k);
        if (s) {
            vec_check(screen_unset(s) == NULL, NULL, "10.2",
                      "the screen after allocation %ld failing leaves %s set", k, screen_unset(s));
            screen_json(&mine, s);
            wp_fake dev2;
            char path[4096];
            snprintf(path, sizeof path, "%s/api_ui_test-n%ld.sqlite", cache_dir, cache_serial++);
            wp_fake_init(&dev2, path, 1);
            dev2.now_ms = q.dev.now_ms;
            wp_fake_put(&dev2, WP_KEY_INSTALL_ID, (const uint8_t *)INSTALL, 16);
            copy_folder(&q.dev, &dev2);
            wp_core *copy = NULL;
            vec_check(wp_open(wp_fake_host(&dev2), &copy) == WP_OK && copy, NULL, "10.1",
                      "a new core on the folder of allocation %ld failing", k);
            if (copy) {
                wp_views_go(&copy->ui, WP_VIEW_DAY, q.core->ui.day);
                const wp_screen *s2 = wp_screen_now(copy);
                wp_buf theirs;
                wp_buf_init(&theirs);
                if (s2)
                    screen_json(&theirs, s2);
                vec_check(s2 != NULL &&
                              strcmp((const char *)mine.data, (const char *)theirs.data) == 0,
                          NULL, "2.6",
                          "allocation %ld failing: the survivor shows\n  %s\nbut a new core on its "
                          "folder shows\n  %s",
                          k, (const char *)mine.data, s2 ? (const char *)theirs.data : "(NULL)");
                wp_buf_free(&theirs);
                wp_close(copy);
            }
            wp_fake_cache_delete(&dev2);
            wp_fake_free(&dev2);
        }
        wp_buf_free(&mine);
        seq_end(&q);
    }
    vec_check(done, NULL, "0.1", "the session still fails with 6000 allocations allowed");
}

/* ---- A cache read that fails twice (D-M3-8) ----------------------------------------------- */

/* A cache whose snapshot cannot be read (wp_items_get: WP_ERR_CACHE). */
static void spoil_cache(wp_core *core)
{
    char *msg = NULL;
    if (sqlite3_exec(wp_cache_db(core->store.cache), "DROP TABLE entries", NULL, NULL, &msg) !=
        SQLITE_OK)
        vec_die("cannot drop entries: %s", msg ? msg : "?");
}

/* The last step of the rebuild's read pass spoils the new cache: the second read of the
   snapshot (wp_ui_items) fails too. */
static void spoil_again(void *ctx, int64_t now)
{
    (void)now;
    wp_core *core = ctx;
    core->store.last_step = NULL;
    spoil_cache(core);
}

/* The open task view of T1, a snapshot to read again, and both reads of it failing. */
static void two_failing_reads(seq *q)
{
    api_start(q, "day,2026-12-08," T1);
    vec_check(wp_screen_now(q->core) != NULL, NULL, "10.2", "no screen before the cache fails");
    q->core->items.loaded = false;
    q->core->store.last_step = spoil_again;
    q->core->store.last_step_ctx = q->core;
    spoil_cache(q->core);
}

typedef struct rcase {
    const char *name;
    wp_status (*call)(wp_core *);
} rcase;

CALL(r_tick, wp_tick(core, id_of(T1)))
CALL(r_untick, wp_untick(core, id_of(T1)))
CALL(r_set_start, wp_set_start(core, id_of(T1), 600))
CALL(r_clear_start, wp_clear_start(core, id_of(T1)))
CALL(r_put_on_todo, wp_put_on_todo(core, id_of(T1)))
CALL(r_put_on_day, wp_put_on_day(core, id_of(T1), (wp_day){"2026-12-09"}, 2))
CALL(r_set_icon, wp_set_icon(core, id_of(T1), wp_values_icon_name(2)))
CALL(r_set_prio, wp_set_priority(core, id_of(T1), 2))
CALL(r_delete, wp_delete_task(core, id_of(T1)))
CALL(r_tick_step, wp_tick_step(core, id_of(S1)))
CALL(r_open_task, wp_open_task(core, id_of(T1)))
CALL(r_enter, wp_field_enter(core, (wp_field){WP_FIELD_TITLE, {{0}}, 0}))
CALL(r_time, wp_time_passed(core))

static void test_cache_read_fails_twice(void)
{
    static const rcase cases[] = {
        {"wp_tick", r_tick},
        {"wp_untick", r_untick},
        {"wp_set_start", r_set_start},
        {"wp_clear_start", r_clear_start},
        {"wp_put_on_todo", r_put_on_todo},
        {"wp_put_on_day", r_put_on_day},
        {"wp_set_icon", r_set_icon},
        {"wp_set_priority", r_set_prio},
        {"wp_delete_task", r_delete},
        {"wp_tick_step", r_tick_step},
        {"wp_open_task", r_open_task},
        {"wp_field_enter", r_enter},
        {"wp_time_passed", r_time},
    };
    static seq q;
    for (size_t i = 0; i <= COUNT(cases); i++) {
        const char *name = i < COUNT(cases) ? cases[i].name : "wp_screen_now";
        two_failing_reads(&q);
        size_t own = own_len(&q);
        if (i < COUNT(cases)) {
            wp_status st = cases[i].call(q.core);
            vec_check(st == WP_OK, NULL, "1.9", "%s after two failing reads: status %d", name,
                      (int)st);
        } else {
            vec_check(wp_screen_now(q.core) == NULL, NULL, "1.9",
                      "wp_screen_now after two failing reads: a screen of an empty snapshot");
        }
        vec_check(q.core->store.last_step == NULL, NULL, "1.9",
                  "%s: the first read did not fail (no rebuild)", name);
        vec_check(q.core->store.exit == WP_OK && q.core->store.due == WP_DUE_REBUILD, NULL,
                  "D-M3-8", "%s after two failing reads: exit %d, due %d (want a rebuild due)",
                  name, (int)q.core->store.exit, (int)q.core->store.due);
        vec_check(own_len(&q) == own, NULL, "D-M3-8",
                  "%s after two failing reads: the action was carried out", name);
        /* The next call reads the snapshot again and shows the task view. */
        const wp_screen *s = wp_screen_now(q.core);
        vec_check(s != NULL && s->task != NULL && q.core->ui.task_open, NULL, "10.7",
                  "%s: no screen of the task view once the cache reads again", name);
        seq_end(&q);
    }
}

/* 1.9: a stored value that is not JSON text means the cache was altered outside the core: the
   snapshot's read gives a cache error, the cache is remade from the logs, and the screen shows
   the logged values (not the defaults of the fields). */
static void test_non_json_value(void)
{
    static seq q;
    api_start(&q, "day,2026-12-08," T1);
    const wp_screen *s = wp_screen_now(q.core);
    wp_buf want, got;
    wp_buf_init(&want);
    wp_buf_init(&got);
    vec_check(s != NULL, NULL, "10.2", "setup: no screen");
    if (s)
        screen_json(&want, s);
    char *msg = NULL;
    if (sqlite3_exec(wp_cache_db(q.core->store.cache),
                     "UPDATE entries SET value = X'7b' WHERE field = CAST('title' AS BLOB)", NULL,
                     NULL, &msg) != SQLITE_OK)
        vec_die("cannot spoil the values: %s", msg ? msg : "?");
    q.core->items.loaded = false; /* the token does not show a change made outside the core */
    s = wp_screen_now(q.core);
    vec_check(s != NULL, NULL, "1.9", "no screen after a stored value that is not JSON");
    if (s)
        screen_json(&got, s);
    vec_check(want.data && got.data && strcmp((const char *)got.data, (const char *)want.data) == 0,
              NULL, "1.9", "the screen after the rebuild shows\n  %s\nwant\n  %s",
              got.data ? (const char *)got.data : "(none)",
              want.data ? (const char *)want.data : "(none)");
    vec_check(q.core->store.exit == WP_OK && q.core->store.due == WP_DUE_NONE, NULL, "1.9",
              "the cache was not remade: exit %d, due %d", (int)q.core->store.exit,
              (int)q.core->store.due);
    wp_buf_free(&want);
    wp_buf_free(&got);
    seq_end(&q);
}

/* An empty id is "none" whatever follows its NUL (waypoint.h wp_close_task, wp_field); so is
   an empty stamp of wp_undo. */
static void test_empty_id(void)
{
    static seq q;
    api_start(&q, "day,2026-12-08," T1);
    wp_id empty;
    memset(&empty, 'x', sizeof empty);
    empty.text[0] = '\0';
    wp_field title = {WP_FIELD_TITLE, empty, 0};
    vec_check(wp_close_task(q.core, empty) == WP_OK && wp_close_note(q.core, empty) == WP_OK &&
                  wp_stop_timer(q.core, empty) == WP_OK,
              NULL, "0.1", "a close or stop control with an empty id that is not all zero");
    vec_check(q.core->ui.task_open, NULL, "0.1", "an empty id closed the task view");
    wp_stamp none_shown;
    memset(&none_shown, 'x', sizeof none_shown);
    none_shown.d[0] = '\0';
    vec_check(wp_undo(q.core, id_of(T1), WP_UNDO_PLACE, none_shown) == WP_OK &&
                  wp_undo(q.core, id_of(T1), WP_UNDO_DELETED, (wp_stamp){0}) == WP_OK,
              NULL, "0.1", "an Undo with an empty stamp (none shown)");
    vec_check(wp_field_changed(q.core, title, "Typed", NULL) == WP_OK &&
                  wp_field_enter(q.core, title) == WP_OK,
              NULL, "0.7", "a field of the task view with an empty id that is not all zero");
    const wp_screen *s = wp_screen_now(q.core);
    vec_check(s != NULL && s->task_title.content && strcmp(s->task_title.content, "Typed") == 0,
              NULL, "0.7", "the field with an empty id is not the open task view's title");
    seq_end(&q);
}

/* ---- main --------------------------------------------------------------------------------- */

#ifdef WP_HAS_M4_CONTROLS
/* ---- WO-4.09: every allocation failing in turn on the controls of M4 ---------------------------- */

#define DAY4 "2027-01-15" /* the day of the fake clock: a Friday */
#define TOMORROW4 "2027-01-16"
#define A4 "t00000000000000a1"
#define B4 "t00000000000000a2"
#define C4 "t00000000000000a3"
#define D4 "t00000000000000b1"

/* A core on the other writer's log: A (60), B (60) and C (30 minutes) on today, Friday, whose budget
   is 100 (free -110: over, and all three are offered), D (30) on Saturday; the view, day and task
   view given.  Today is the day of the clock, 2027-01-15. */
static void api_start4(seq *q, const char *view_day_task)
{
    memset(q, 0, sizeof *q);
    char path[4096];
    snprintf(path, sizeof path, "%s/api_ui_test-m%ld.sqlite", cache_dir, cache_serial++);
    wp_fake_init(&q->dev, path, 1);
    q->dev.now_ms = 1800000000000;
    wp_fake_put(&q->dev, WP_KEY_INSTALL_ID, (const uint8_t *)INSTALL, 16);
    wp_fake_folder *d = wp_fake_mkdir(&q->dev, ROOT);
    uint8_t buf[8192];
    size_t len = 0;
    char w[2048];
    snprintf(w, sizeof w,
             "[\"settings\",\"budget\",[480,480,480,480,100,480,480]],"
             "[\"" A4 "\",\"title\",\"Alpha\"],[\"" A4 "\",\"len\",60],"
             "[\"" A4 "\",\"place\",{\"day\":\"" DAY4 "\",\"part\":0,\"start\":null,\"at\":5}],"
             "[\"" B4 "\",\"title\",\"Beta\"],[\"" B4 "\",\"len\",60],"
             "[\"" B4 "\",\"place\",{\"day\":\"" DAY4 "\",\"part\":1,\"start\":null,\"at\":5}],"
             "[\"" C4 "\",\"title\",\"Gamma\"],[\"" C4 "\",\"len\",30],"
             "[\"" C4 "\",\"place\",{\"day\":\"" DAY4 "\",\"part\":2,\"start\":null,\"at\":5}],"
             "[\"" D4 "\",\"title\",\"Delta\"],[\"" D4 "\",\"len\",30],"
             "[\"" D4 "\",\"place\",{\"day\":\"" TOMORROW4
             "\",\"part\":0,\"start\":null,\"at\":5}]");
    len += make_line(buf + len, sizeof buf - len, 10, w);
    wp_fake_deliver(d, OTHER_LOG, buf, len);
    seq_start(q);
    put_ui(q->core, view_day_task);
}

static wp_status undo_slot(wp_core *core, const char *task, wp_undo_field field)
{
    wp_id id = id_of(task);
    const wp_undo_slot *slot = wp_undo_find(&core->undo, &id, field);
    vec_check(slot != NULL, NULL, "7.1", "setup: no undo slot for %s", task);
    if (!slot)
        return WP_OK;
    return wp_undo(core, id, field, slot->stamp);
}

CALL(m_open_panel, wp_open_panel(core, first_day(core)))
CALL(m_move, wp_move_to_next_day(core, id_of(A4)))
CALL(m_undo_place, undo_slot(core, A4, WP_UNDO_PLACE))
CALL(m_undo_len, undo_slot(core, A4, WP_UNDO_LENGTH))
CALL(m_undo_deleted, undo_slot(core, A4, WP_UNDO_DELETED))

static void setup_panel(seq *q)
{
    vec_check(wp_open_panel(q->core, first_day(q->core)) == WP_OK && q->core->ui.panel, NULL, "5.3",
              "setup: the panel did not open");
}

static void setup_moved(seq *q)
{
    vec_check(wp_put_on_day(q->core, id_of(A4), day_of(TOMORROW4), 1) == WP_OK, NULL, "3.6",
              "setup: put on tomorrow");
}

static void setup_length(seq *q)
{
    wp_field f = {WP_FIELD_LENGTH, {{0}}, 0};
    vec_check(wp_open_task(q->core, id_of(A4)) == WP_OK &&
                  wp_field_changed(q->core, f, "45", NULL) == WP_OK &&
                  wp_field_enter(q->core, f) == WP_OK,
              NULL, "3.3", "setup: the length");
}

static void setup_deleted(seq *q)
{
    vec_check(wp_open_task(q->core, id_of(A4)) == WP_OK &&
                  wp_delete_task(q->core, id_of(A4)) == WP_OK,
              NULL, "3.5", "setup: delete");
}

typedef struct case4 {
    const char *name;
    const char *ui;
    wp_status (*call)(wp_core *);
    void (*setup)(seq *);
    typed_in typed;
    int change; /* 1: the call writes a line; 2: it changes the view state (the panel) */
} case4;

static wp_status run_case4(seq *q, const case4 *c)
{
    force_id(q, 0x42);
    return c->call(q->core);
}

static void sweep_case4(const case4 *c)
{
    static seq q;
    outcome start, clean;
    api_start4(&q, c->ui);
    if (c->setup)
        c->setup(&q);
    type_in(q.core, c->typed);
    size_t len0 = own_len(&q);
    outcome_take(&q, len0, &start);
    wp_status st = run_case4(&q, c);
    vec_check(st == WP_OK, NULL, "0.1", "%s: the clean run gave status %d", c->name, (int)st);
    outcome_take(&q, len0, &clean);
    vec_check(c->change != 1 || strcmp(clean.tail, "-") != 0, NULL, "7.3",
              "%s: the clean run wrote nothing", c->name);
    vec_check(c->change != 2 || strcmp(clean.ui, start.ui) != 0, NULL, "5.3",
              "%s: the clean run changed no view state (%s)", c->name, clean.ui);
    seq_end(&q);

    bool done = false;
    for (long k = 0; k < 3000 && !done; k++) {
        api_start4(&q, c->ui);
        if (c->setup)
            c->setup(&q);
        type_in(q.core, c->typed);
        wp_buf_fail_after(k);
        st = run_case4(&q, c);
        wp_buf_fail_after(-1);
        outcome got;
        outcome_take(&q, len0, &got);
        vec_check(st == WP_OK || st == WP_NO_MEMORY, NULL, "0.1",
                  "%s: allocation %ld failing: status %d", c->name, k, (int)st);
        if (st == WP_OK) {
            vec_check(
                strcmp(got.tail, clean.tail) == 0 && strcmp(got.ui, clean.ui) == 0 &&
                    strcmp(got.dirty, clean.dirty) == 0,
                NULL, "0.1",
                "%s: allocation %ld failing but the call went well: own log %s ui %s dirty %s",
                c->name, k, got.tail, got.ui, got.dirty);
            done = true;
        } else {
            vec_check(strcmp(got.tail, "-") == 0 || strcmp(got.tail, clean.tail) == 0, NULL, "0.1",
                      "%s: allocation %ld failing: the own log gained %s, want nothing or %s",
                      c->name, k, got.tail, clean.tail);
            vec_check(strcmp(got.ui, start.ui) == 0 || strcmp(got.ui, clean.ui) == 0, NULL, "10.2",
                      "%s: allocation %ld failing: the view state is %s, was %s, would be %s",
                      c->name, k, got.ui, start.ui, clean.ui);
            vec_check(strcmp(got.dirty, start.dirty) == 0 || strcmp(got.dirty, clean.dirty) == 0,
                      NULL, "0.7", "%s: allocation %ld failing: the dirty fields are %s", c->name,
                      k, got.dirty);
            wp_test_fail_cache(q.core, 0, 0);
            wp_status r = wp_folder_changed(q.core);
            vec_check(r == WP_OK, NULL, "1.12", "%s: the read pass after allocation %ld: %d",
                      c->name, k, (int)r);
            const wp_screen *sc = wp_screen_now(q.core);
#ifdef WP_HAS_M4_SCREEN
            vec_check(sc != NULL && screen_unset_mode(sc, 2) == NULL, NULL, "10.2",
                      "%s: no screen after allocation %ld failed", c->name, k);
#else
            vec_check(sc != NULL, NULL, "10.2", "%s: no screen after allocation %ld failed",
                      c->name, k);
#endif
        }
        outcome_free(&got);
        seq_end(&q);
    }
    vec_check(done, NULL, "0.1", "%s still fails with 3000 allocations allowed", c->name);
    outcome_free(&start);
    outcome_free(&clean);
}

static void test_m4_out_of_memory(void)
{
    const char *day = "day," DAY4 ",-", *day_a = "day," DAY4 "," A4;
    const case4 cases[] = {
        {"wp_open_panel", day, m_open_panel, NULL, TYPE_NONE, 2},
        {"wp_open_panel with the task view open", day_a, m_open_panel, NULL, TYPE_TITLE, 2},
        {"wp_open_panel with a dirty budget", day, m_open_panel, NULL, TYPE_BUDGET, 2},
        {"wp_move_to_next_day", day, m_move, setup_panel, TYPE_NONE, 1},
        {"wp_move_to_next_day with a dirty budget", day, m_move, setup_panel, TYPE_BUDGET, 1},
        {"wp_undo of the move", day, m_undo_place, setup_moved, TYPE_NONE, 1},
        {"wp_undo of the length", day, m_undo_len, setup_length, TYPE_NONE, 1},
        {"wp_undo of the delete", day, m_undo_deleted, setup_deleted, TYPE_NONE, 1},
        {"wp_undo of the length, the task view open", day_a, m_undo_len, setup_length, TYPE_NONE,
         1},
    };
    for (size_t i = 0; i < COUNT(cases); i++)
        sweep_case4(&cases[i]);
}
#endif

#ifdef WP_HAS_M4_CONTROLS

/* ---- WO-E4: the outcomes of api_ui.c and ui.c that no row reaches ------------------------------- */

#define N1 "t00000000000000e1"
#define N2 "t00000000000000e2"

/* A line of the own log (the install's own writer d), as another install's make_line writes it. */
static size_t make_own_line(uint8_t *out, size_t cap, int64_t l, const char *writes)
{
    char json[2048];
    int n = snprintf(json, sizeof json,
                     "{\"l\":%" PRId64 ",\"c\":1,\"d\":\"" INSTALL "\",\"w\":[%s]}", l, writes);
    if (n < 0 || (size_t)n >= sizeof json)
        vec_die("line too long");
    uint32_t crc = wp_crc32((const uint8_t *)json, (size_t)n);
    int m = snprintf((char *)out, cap, "%08" PRIx32 " %s\n", crc, json);
    if (m < 0 || (size_t)m >= cap)
        vec_die("line too long");
    return (size_t)m;
}

/* The own log gets a line behind the app's back (1.12 step 2: the next action finds it behind). */
static void own_log_behind(seq *q)
{
    uint8_t line[1024];
    size_t n = make_own_line(line, sizeof line, 1700000000000,
                             "[\"t00000000000000ff\",\"title\",\"Behind\"]");
    wp_fake_folder *d = wp_fake_folder_find(&q->dev, ROOT);
    wp_fake_file *f = own_file(q);
    uint8_t *all = NULL;
    size_t len = 0;
    if (f && f->exists)
        append_bytes(&all, &len, f->data, f->len);
    append_bytes(&all, &len, line, n);
    wp_fake_deliver(d, OWN_LOG, all, len);
    free(all);
}

/* The other writer's log: three done tasks "Report" with 30, 31 and 29 minutes measured (8.2); N1
   "Report" of 60 minutes in the morning of today and N2 "Report" of 90 on the To-do list (an amber
   "usually 30 min" on each); four tasks with a step done and one to do, "Plan 0" to "Plan 3" (four
   suggestions, "Next 0" to "Next 3", for 4.5).  Today is 2027-01-15; the view, day and task view
   as given. */
static void api_device5(seq *q)
{
    memset(q, 0, sizeof *q);
    char path[4096];
    snprintf(path, sizeof path, "%s/api_ui_test-n%ld.sqlite", cache_dir, cache_serial++);
    wp_fake_init(&q->dev, path, 1);
    q->dev.now_ms = 1800000000000;
    wp_fake_put(&q->dev, WP_KEY_INSTALL_ID, (const uint8_t *)INSTALL, 16);
    wp_fake_folder *d = wp_fake_mkdir(&q->dev, ROOT);
    static uint8_t buf[16384];
    size_t len = 0;
    char w[2048];
    static const struct {
        const char *id, *seg;
        int64_t start, end;
    } done[3] = {{"t00000000000000c1", "g00000000000000d1", 1799964000000, 1799965800000},
                 {"t00000000000000c2", "g00000000000000d2", 1799965860000, 1799967720000},
                 {"t00000000000000c3", "g00000000000000d3", 1799967780000, 1799969520000}};
    int64_t l = 1;
    /* 30 minutes a day: the 60 minutes of N1 on a day are over (5.3). */
    len += make_line(buf + len, sizeof buf - len, l++,
                     "[\"settings\",\"budget\",[30,30,30,30,30,30,30]]");
    for (int i = 0; i < 3; i++) {
        snprintf(w, sizeof w,
                 "[\"%s\",\"title\",\"Report\"],[\"%s\",\"done\",%" PRId64 "],[\"%s\",\"seg\","
                 "{\"task\":\"%s\",\"by\":\"00000000000000bb\",\"start\":%" PRId64
                 ",\"end\":%" PRId64 "}]",
                 done[i].id, done[i].id, done[i].end, done[i].seg, done[i].id, done[i].start,
                 done[i].end);
        len += make_line(buf + len, sizeof buf - len, l++, w);
    }
    snprintf(w, sizeof w,
             "[\"" N1 "\",\"title\",\"Report\"],[\"" N1 "\",\"len\",60],"
             "[\"" N1 "\",\"place\",{\"day\":\"" DAY4 "\",\"part\":1,\"start\":null,\"at\":1}],"
             "[\"" N2 "\",\"title\",\"Report\"],[\"" N2 "\",\"len\",90]");
    len += make_line(buf + len, sizeof buf - len, l++, w);
    for (int i = 0; i < 4; i++) {
        char task[18], first[18], next[18];
        snprintf(task, sizeof task, "t00000000000000f%d", i);
        snprintf(first, sizeof first, "s0000000000000f%da", i);
        snprintf(next, sizeof next, "s0000000000000f%db", i);
        snprintf(w, sizeof w,
                 "[\"%s\",\"title\",\"Plan %d\"],"
                 "[\"%s\",\"task\",\"%s\"],[\"%s\",\"title\",\"First %d\"],[\"%s\",\"pos\",1],"
                 "[\"%s\",\"done\",true],"
                 "[\"%s\",\"task\",\"%s\"],[\"%s\",\"title\",\"Next %d\"],[\"%s\",\"pos\",2],"
                 "[\"%s\",\"done\",false]",
                 task, i, first, task, first, i, first, first, next, task, next, i, next, next);
        len += make_line(buf + len, sizeof buf - len, l++, w);
    }
    wp_fake_deliver(d, OTHER_LOG, buf, len);
}

static void api_start5(seq *q, const char *view_day_task)
{
    api_device5(q);
    seq_start(q);
    put_ui(q->core, view_day_task);
}

static void load_items(seq *q)
{
    vec_check(wp_screen_now(q->core) != NULL, NULL, "10.2", "no screen to load the snapshot");
}

/* 8.5, 3.4: the taps and closes of a note of another task do nothing; Keep then Keep again is a
   write dropped by 1.12 step 1, which closes the note; a tap behind the app's back is not done and
   leaves the note open. */
static void test_e4_notes(void)
{
    static seq q;
    api_start5(&q, "day," DAY4 ",-");
    wp_core *core = q.core;
    vec_check(wp_open_note(core, id_of(N1), false) == WP_OK && core->ui.note_open &&
                  core->ui.note_minutes == 30,
              NULL, "8.5", "the note of the Report card did not open with 30");
    size_t own = own_len(&q);
    vec_check(wp_close_note(core, id_of(N2)) == WP_OK && core->ui.note_open, NULL, "10.2",
              "closing the note of another task closed it");
    vec_check(wp_close_note(core, id_of(N1)) == WP_OK && !core->ui.note_open &&
                  wp_open_note(core, id_of(N1), false) == WP_OK && core->ui.note_open,
              NULL, "10.2", "closing the note of its task did not close it");
    vec_check(wp_use_usual(core, id_of(N2), 30) == WP_OK && core->ui.note_open &&
                  own_len(&q) == own,
              NULL, "8.5", "Use of another task's note did something");
    vec_check(wp_keep_length(core, id_of(N2)) == WP_OK && core->ui.note_open && own_len(&q) == own,
              NULL, "8.5", "Keep of another task's note did something");
    vec_check(wp_keep_length(core, id_of(N1)) == WP_OK && !core->ui.note_open && own_len(&q) > own,
              NULL, "8.5", "Keep did not write and close the note");
    own = own_len(&q);
    vec_check(wp_open_note(core, id_of(N1), false) == WP_OK && core->ui.note_open, NULL, "8.4",
              "the grey note (kept = U) did not open");
    vec_check(wp_keep_length(core, id_of(N1)) == WP_OK && !core->ui.note_open && own_len(&q) == own,
              NULL, "8.5", "Keep again: the write is dropped (1.12 step 1) and the note closes");
    vec_check(wp_open_note(core, id_of(N1), false) == WP_OK && core->ui.note_open, NULL, "8.4",
              "the grey note did not open again");
    own_log_behind(&q);
    own = own_len(&q);
    vec_check(wp_use_usual(core, id_of(N1), 30) == WP_OK && own_len(&q) == own &&
                  core->ui.note_open,
              NULL, "8.5", "Use behind the app's back: written, or the note closed");
    seq_end(&q);
}

/* 0.1: the `before` of a drop is a visible task on the target; a bad argument is refused. */
static void test_e4_drops(void)
{
    static seq q;
    api_start4(&q, "day," DAY4 ",-");
    wp_core *core = q.core;
    /* A, B, C on today in parts 0, 1, 2; D on tomorrow, part 0.  C is deleted, B goes to the list. */
    const wp_id a = id_of(A4), b = id_of(B4), c = id_of(C4), d = id_of(D4);
    const wp_id unknown = id_of("t00000000000000ee");
    vec_check(wp_set_day_count(core, 3) == WP_OK && wp_open_task(core, c) == WP_OK &&
                  wp_delete_task(core, c) == WP_OK && wp_put_on_todo(core, b) == WP_OK,
              NULL, "3.5", "setup: delete C, B to the list");
    size_t own = own_len(&q);
    /* Not a visible task on the target: unknown, deleted, a task of the list when the target is a
       day, a task of a day when it is the list, another day, another part: nothing is done. */
    vec_check(wp_drop_on_day(core, a, (wp_day){TOMORROW4}, 0, &unknown) == WP_OK &&
                  wp_drop_on_day(core, a, (wp_day){TOMORROW4}, 0, &c) == WP_OK &&
                  wp_drop_on_day(core, a, (wp_day){TOMORROW4}, 0, &b) == WP_OK &&
                  wp_drop_on_todo(core, a, &d) == WP_OK &&
                  wp_drop_on_day(core, a, (wp_day){DAY4}, 0, &d) == WP_OK &&
                  wp_drop_on_day(core, a, (wp_day){TOMORROW4}, 1, &d) == WP_OK &&
                  own_len(&q) == own,
              NULL, "0.1", "a drop before a task that is not on the target wrote something");
    vec_check(wp_drop_on_day(core, a, (wp_day){TOMORROW4}, 0, &d) == WP_OK && own_len(&q) > own,
              NULL, "3.6", "a drop before a task of the target (a day) wrote nothing");
    own = own_len(&q);
    vec_check(wp_drop_on_todo(core, d, &b) == WP_OK && own_len(&q) > own, NULL, "3.6",
              "a drop before a task of the target (the list) wrote nothing");
    /* A bad argument: nothing is done. */
    own = own_len(&q);
    const wp_id bad = raw_id("bad");
    vec_check(wp_drop_on_day(core, a, (wp_day){"2027-13-01"}, 1, NULL) == WP_INVALID_ARGUMENT &&
                  wp_drop_on_day(core, a, (wp_day){DAY4}, -1, NULL) == WP_INVALID_ARGUMENT &&
                  wp_drop_on_day(core, a, (wp_day){DAY4}, 4, NULL) == WP_INVALID_ARGUMENT &&
                  wp_drop_on_day(core, bad, (wp_day){DAY4}, 1, NULL) == WP_INVALID_ARGUMENT &&
                  wp_drop_on_day(core, a, (wp_day){DAY4}, 1, &bad) == WP_INVALID_ARGUMENT &&
                  wp_drop_on_todo(core, bad, NULL) == WP_INVALID_ARGUMENT &&
                  wp_drop_on_todo(core, a, &bad) == WP_INVALID_ARGUMENT && own_len(&q) == own,
              NULL, "0.1", "a drop with a bad argument");
    core->store.exit = WP_EXIT_NO_LOCAL_DATA;
    vec_check(wp_drop_on_day(core, a, (wp_day){DAY4}, 1, NULL) == WP_EXIT_NO_LOCAL_DATA &&
                  wp_drop_on_todo(core, a, NULL) == WP_EXIT_NO_LOCAL_DATA,
              NULL, "1.9", "a drop after the app has ended");
    seq_end(&q);
}

/* ---- The cache failing under the controls ------------------------------------------------------- */

/* The snapshot is loaded, then the cache's entries are gone: what reads the cache (this install's
   run, an undo line, the offers) meets WP_ERR_CACHE (1.9) while the snapshot reads well. */
static void spoil_loaded(seq *q)
{
    load_items(q);
    spoil_cache(q->core);
}

typedef struct cache_case {
    const char *name;
    void (*setup)(seq *);
    wp_status (*call)(wp_core *);
} cache_case;

CALL(k_open_panel, wp_open_panel(core, first_day(core)))
CALL(k_open_note, wp_open_note(core, id_of(N1), false))
CALL(k_undo_length, undo_slot(core, N1, WP_UNDO_LENGTH))
CALL(k_undo_place, undo_slot(core, N1, WP_UNDO_PLACE))
CALL(k_undo_deleted, undo_slot(core, N2, WP_UNDO_DELETED))
CALL(k_move, wp_move_to_next_day(core, id_of(N1)))
CALL(k_tick, wp_tick(core, id_of(N1)))

static void k_none(seq *q)
{
    (void)q;
}

static void k_panel(seq *q)
{
    vec_check(wp_open_panel(q->core, first_day(q->core)) == WP_OK && q->core->ui.panel, NULL, "5.3",
              "setup: the panel did not open");
}

/* N1's length set to 45 in its task view (an undo slot of the length), the view closed again. */
static void k_len(seq *q)
{
    wp_core *core = q->core;
    wp_field len = {WP_FIELD_LENGTH, {{0}}, 0};
    vec_check(wp_open_task(core, id_of(N1)) == WP_OK &&
                  wp_field_changed(core, len, "45", NULL) == WP_OK &&
                  wp_field_enter(core, len) == WP_OK && wp_close_task(core, id_of(N1)) == WP_OK,
              NULL, "7.1", "setup: the length of N1");
}

static void k_place(seq *q)
{
    vec_check(wp_set_day_count(q->core, 3) == WP_OK &&
                  wp_put_on_day(q->core, id_of(N1), (wp_day){TOMORROW4}, 1) == WP_OK,
              NULL, "7.1", "setup: N1 on tomorrow");
}

static void k_deleted(seq *q)
{
    vec_check(wp_delete_task(q->core, id_of(N2)) == WP_OK, NULL, "7.1", "setup: N2 deleted");
}

/* 1.9: a cache that cannot be read is remade and the control goes on; when the remaking ends the app
   (the cache cannot be deleted, 1.9) the status is the exit's and nothing more is done. */
static void test_e4_cache_read(void)
{
    static const cache_case cases[] = {
        {"wp_open_panel", k_none, k_open_panel},
        {"wp_open_note", k_none, k_open_note},
        {"wp_undo (length)", k_len, k_undo_length},
        {"wp_undo (place)", k_place, k_undo_place},
        {"wp_undo (deleted)", k_deleted, k_undo_deleted},
        {"wp_move_to_next_day", k_panel, k_move},
        {"wp_tick", k_none, k_tick},
    };
    static seq q;
    for (int ends = 0; ends < 2; ends++) {
        for (size_t i = 0; i < COUNT(cases); i++) {
            api_start5(&q, "day," DAY4 ",-");
            cases[i].setup(&q);
            spoil_loaded(&q);
            q.dev.fail_delete_cache = ends == 1;
            wp_status st = cases[i].call(q.core);
            if (ends == 1)
                vec_check(st == WP_EXIT_NO_LOCAL_DATA &&
                              q.core->store.exit == WP_EXIT_NO_LOCAL_DATA,
                          NULL, "1.9", "%s with the cache unreadable and undeletable: status %d",
                          cases[i].name, (int)st);
            else
                vec_check(st == WP_OK && q.core->store.exit == WP_OK, NULL, "1.9",
                          "%s with the cache unreadable: status %d", cases[i].name, (int)st);
            seq_end(&q);
        }
    }
}

/* ---- 4.5, 3.11: the controls of the suggested tasks --------------------------------------------- */

typedef struct sug {
    char title[64], reason[64];
    bool added;
} sug;

/* The suggestions of the page shown, copied; returns how many. */
static size_t sugs_of(wp_core *core, sug out[3])
{
    const wp_screen *s = wp_screen_now(core);
    if (!s)
        return 0;
    for (size_t i = 0; i < s->suggestion_count && i < 3; i++) {
        snprintf(out[i].title, sizeof out[i].title, "%s", s->suggestions[i].title);
        snprintf(out[i].reason, sizeof out[i].reason, "%s", s->suggestions[i].reason);
        out[i].added = s->suggestions[i].added;
    }
    return s->suggestion_count;
}

static size_t count_added(wp_core *core)
{
    sug s[3];
    size_t n = sugs_of(core, s), added = 0;
    for (size_t i = 0; i < n; i++)
        added += s[i].added;
    return added;
}

/* The number of suggestions in all (4.5), over every page. */
static size_t sug_total(wp_core *core)
{
    wp_arena *arena;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    const wp_suggest_item *list = NULL;
    size_t count = 0;
    const wp_items *items = &core->items;
    if (wp_suggest_list(items->tasks, items->task_count, items->steps, items->step_count,
                        core->today, core->today_start, core->suggest.added,
                        core->suggest.added_count, arena, &list, &count) != WP_ERR_OK)
        vec_die("out of memory");
    wp_arena_free(arena);
    return count;
}

static void test_e4_suggestions(void)
{
    static seq q;
    sug s[3];
    api_start5(&q, "day," DAY4 ",-");
    wp_core *core = q.core;
    vec_check(sugs_of(core, s) == 3 && sug_total(core) == 4, NULL, "4.5",
              "setup: %zu suggestions, want four", sug_total(core));
    /* A NULL title or reason is refused with nothing done, and an ended app answers its status. */
    size_t own = own_len(&q);
    vec_check(wp_add_suggestion(core, NULL, s[0].reason) == WP_INVALID_ARGUMENT &&
                  wp_add_suggestion(core, s[0].title, NULL) == WP_INVALID_ARGUMENT &&
                  wp_take_back_suggestion(core, NULL, s[0].reason) == WP_INVALID_ARGUMENT &&
                  wp_take_back_suggestion(core, s[0].title, NULL) == WP_INVALID_ARGUMENT &&
                  own_len(&q) == own,
              NULL, "0.1", "a suggestion control with a NULL title or reason");
    /* Two suggestions of titles of one length are added, then one is taken back: only the tasks of
       its own key go. */
    vec_check(wp_add_suggestion(core, s[0].title, s[0].reason) == WP_OK &&
                  wp_add_suggestion(core, s[1].title, s[1].reason) == WP_OK &&
                  count_added(core) == 2 && core->suggest.added_count == 2,
              NULL, "3.11", "two suggestions added");
    vec_check(wp_take_back_suggestion(core, s[0].title, s[0].reason) == WP_OK &&
                  core->suggest.added_count == 2 && count_added(core) == 1,
              NULL, "3.11", "one of two taken back");
    /* An add behind the app's back is not made: the suggestion is not an added task. */
    own_log_behind(&q);
    own = own_len(&q);
    vec_check(wp_add_suggestion(core, s[0].title, s[0].reason) == WP_OK && own_len(&q) == own, NULL,
              "1.12", "an add behind the app's back wrote");
    /* The page */
    /* 4.5: the added tasks go; their keys are then taken, so the page is 0 again (3 x 1 is not below
       the three suggestions left). */
    vec_check(wp_show_other_suggestions(core) == WP_OK && core->suggest.added_count == 0 &&
                  core->suggest.page == 0 && sug_total(core) == 3,
              NULL, "4.5", "the other suggestions: page %zu, %zu added, %zu suggestions",
              core->suggest.page, core->suggest.added_count, sug_total(core));
    core->store.exit = WP_EXIT_NO_LOCAL_DATA;
    vec_check(wp_add_suggestion(core, s[0].title, s[0].reason) == WP_EXIT_NO_LOCAL_DATA &&
                  wp_take_back_suggestion(core, s[0].title, s[0].reason) == WP_EXIT_NO_LOCAL_DATA &&
                  wp_show_other_suggestions(core) == WP_EXIT_NO_LOCAL_DATA,
              NULL, "1.9", "the suggestion controls after the app has ended");
    seq_end(&q);
}

typedef enum { SG_ADD, SG_TAKE, SG_OTHER } sg_kind;

static wp_status sg_call(wp_core *core, sg_kind kind, const sug *s)
{
    if (kind == SG_ADD)
        return wp_add_suggestion(core, s->title, s->reason);
    if (kind == SG_TAKE)
        return wp_take_back_suggestion(core, s->title, s->reason);
    return wp_show_other_suggestions(core);
}

/* Every allocation failing in turn on a control of the suggested tasks: WP_NO_MEMORY or the status
   of a clean run, and the core stays usable (waypoint.h WP_NO_MEMORY). */
static void sweep_suggestion(sg_kind kind, const char *name)
{
    static seq q;
    bool failed = false;
    int clean = 0;
    for (long k = 0; k < 600 && clean < 5; k++) {
        sug s[3];
        api_start5(&q, "day," DAY4 ",-");
        vec_check(sugs_of(q.core, s) == 3, NULL, "4.5", "%s: setup", name);
        if (kind == SG_TAKE)
            vec_check(wp_add_suggestion(q.core, s[0].title, s[0].reason) == WP_OK, NULL, "3.11",
                      "%s: setup: add", name);
        wp_buf_fail_after(k);
        wp_status st = sg_call(q.core, kind, &s[0]);
        wp_buf_fail_after(-1);
        vec_check(st == WP_OK || st == WP_NO_MEMORY, NULL, "0.1",
                  "%s: allocation %ld failing: status %d", name, k, (int)st);
        if (st == WP_NO_MEMORY) {
            failed = true;
            clean = 0;
            vec_check(wp_folder_changed(q.core) == WP_OK && wp_screen_now(q.core) != NULL, NULL,
                      "0.1", "%s: the core is not usable after allocation %ld failed", name, k);
        } else {
            clean++;
        }
        seq_end(&q);
    }
    vec_check(failed && clean == 5, NULL, "0.1", "%s: no allocation failed, or none went well",
              name);
}

/* The arena of the action holds the counts and ids of the added tasks: a great number of them
   (added in this run, as 3.11 keeps them) needs a new block of the arena, which may fail. */
static void sweep_take_back_many(size_t extra)
{
    static seq q;
    sug s[3];
    api_start5(&q, "day," DAY4 ",-");
    wp_core *core = q.core;
    vec_check(sugs_of(core, s) == 3 && wp_add_suggestion(core, s[0].title, s[0].reason) == WP_OK,
              NULL, "3.11", "setup: one added");
    const wp_id filler = id_of("t00000000000000ee"); /* a task that is not there: it never counts */
    for (size_t i = 0; i < extra; i++)
        vec_check(wp_suggest_state_reserve(&core->suggest, (const uint8_t *)"zz", 2) == WP_ERR_OK,
                  NULL, "4.5", "setup: filler"),
            wp_suggest_state_commit(&core->suggest, &filler, true);
    bool failed = false;
    wp_status st = WP_NO_MEMORY;
    for (long k = 0; k < 400 && st == WP_NO_MEMORY; k++) {
        wp_buf_fail_after(k);
        st = wp_take_back_suggestion(core, s[0].title, s[0].reason);
        wp_buf_fail_after(-1);
        vec_check(st == WP_OK || st == WP_NO_MEMORY, NULL, "0.1",
                  "take back with %zu added, allocation %ld failing: status %d", extra, k, (int)st);
        failed = failed || st == WP_NO_MEMORY;
    }
    vec_check(st == WP_OK && failed && core->suggest.added_count == extra + 1, NULL, "3.11",
              "take back with %zu added: status %d, %zu added", extra, (int)st,
              core->suggest.added_count);
    seq_end(&q);
}

static void test_e4_suggestions_memory(void)
{
    sweep_suggestion(SG_ADD, "wp_add_suggestion");
    sweep_suggestion(SG_TAKE, "wp_take_back_suggestion");
    sweep_suggestion(SG_OTHER, "wp_show_other_suggestions");
    sweep_take_back_many(4000);
    sweep_take_back_many(70000);
}

/* ---- wp_screen_now and wp_ui_begin with the cache failing ---------------------------------------- */

static int spoil_left;

/* The last step of each of the next `spoil_left` rebuilds spoils the cache it made. */
static void spoil_n(void *ctx, int64_t now)
{
    (void)now;
    wp_core *core = ctx;
    if (--spoil_left <= 0)
        core->store.last_step = NULL;
    spoil_cache(core);
}

/* Without a cache (a rebuild ran out of memory): the next call makes it (wp_store_ensure_cache). */
static void lose_cache(wp_core *core)
{
    wp_cache_close(core->store.cache);
    core->store.cache = NULL;
    core->store.cache_serial++;
    core->store.due = WP_DUE_REBUILD;
}

static void test_e4_screen_cache(void)
{
    static seq q;
    /* The screen's own read of the cache fails: the cache is remade, the screen is built again. */
    api_start5(&q, "day," DAY4 ",-");
    spoil_loaded(&q);
    vec_check(wp_screen_now(q.core) != NULL && q.core->store.exit == WP_OK, NULL, "1.9",
              "no screen after the cache failed under the build");
    seq_end(&q);
    /* ... and cannot be deleted: the app ends. */
    api_start5(&q, "day," DAY4 ",-");
    spoil_loaded(&q);
    q.dev.fail_delete_cache = true;
    vec_check(wp_screen_now(q.core) == NULL && q.core->store.exit == WP_EXIT_NO_LOCAL_DATA, NULL,
              "1.9", "a screen after the cache failed under the build and could not be deleted");
    seq_end(&q);
    /* ... and the cache made again fails to be read, twice: no screen, a rebuild is due (D-M3-8). */
    for (int panel = 0; panel < 2; panel++) {
        api_start5(&q, "day," DAY4 ",-");
        if (panel)
            k_panel(&q);
        spoil_loaded(&q);
        spoil_left = 2;
        q.core->store.last_step = spoil_n;
        q.core->store.last_step_ctx = q.core;
        vec_check(wp_screen_now(q.core) == NULL && q.core->store.exit == WP_OK, NULL, "1.9",
                  "a screen though the cache read failed twice (panel %d)", panel);
        vec_check(wp_screen_now(q.core) != NULL, NULL, "1.9",
                  "no screen once the cache reads again (panel %d)", panel);
        seq_end(&q);
    }
    /* No cache (D-M3-8): the next call remakes it; or the app ends; or memory runs out. */
    api_start5(&q, "day," DAY4 ",-");
    load_items(&q);
    lose_cache(q.core);
    q.dev.fail_delete_cache = true;
    vec_check(wp_screen_now(q.core) == NULL && q.core->store.exit == WP_EXIT_NO_LOCAL_DATA, NULL,
              "1.9", "a screen without a cache that cannot be remade");
    seq_end(&q);
    for (int call = 0; call < 3; call++) {
        bool failed = false;
        for (long k = 0; k < 120; k++) {
            api_start5(&q, "day," DAY4 ",-");
            load_items(&q);
            lose_cache(q.core);
            wp_buf_fail_after(k);
            const wp_screen *s = NULL;
            wp_status st = WP_OK;
            if (call == 0)
                s = wp_screen_now(q.core);
            else if (call == 1)
                st = wp_tick(q.core, id_of(N1));
            else
                st = wp_time_passed(q.core);
            wp_buf_fail_after(-1);
            const bool bad = call == 0 ? s == NULL : st != WP_OK;
            vec_check(!bad || q.core->store.cache == NULL || q.core->store.exit == WP_OK, NULL,
                      "1.9", "call %d, allocation %ld failing: the state", call, k);
            failed = failed || bad;
            if (bad)
                vec_check(wp_screen_now(q.core) != NULL, NULL, "1.9",
                          "call %d: no screen after allocation %ld failed", call, k);
            seq_end(&q);
        }
        vec_check(failed, NULL, "1.9", "call %d: no allocation failure", call);
    }
    /* The panel's offers read the cache in the refresh: the cache is remade there, so the snapshot of
       the screen is read again, and that may run out of memory. */
    {
        bool failed = false;
        int clean = 0;
        for (long k = 0; k < 400 && clean < 3; k++) {
            api_start5(&q, "day," DAY4 ",-");
            k_panel(&q);
            spoil_loaded(&q);
            wp_buf_fail_after(k);
            const wp_screen *s = wp_screen_now(q.core);
            wp_buf_fail_after(-1);
            failed = failed || s == NULL;
            clean = s == NULL ? 0 : clean + 1;
            if (s == NULL)
                vec_check(wp_screen_now(q.core) != NULL, NULL, "1.9",
                          "no screen after allocation %ld failed (panel)", k);
            seq_end(&q);
        }
        vec_check(failed && clean == 3, NULL, "1.9", "panel: no failure, or none went well");
    }
}

/* ---- ui.c: the running card, the note's refresh, the cache failing in the frame ------------------ */

/* The run of this install (6.1, 5.3): started on `task`, delivered as another install's line (the
   cache holds it whoever wrote it). */
static void deliver_run(seq *q, const char *task)
{
    char w[512];
    snprintf(w, sizeof w, "[\"r" INSTALL "\",\"run\",{\"task\":\"%s\",\"start\":1799999000000}]",
             task);
    uint8_t line[1024];
    size_t n = make_line(line, sizeof line, 500, w);
    wp_fake_deliver(wp_fake_folder_find(&q->dev, ROOT), "00000000000000dd.log", line, n);
    vec_check(wp_folder_changed(q->core) == WP_OK, NULL, "1.8", "setup: the pass of the run");
}

/* 10.4, 8.5: a note is not given to the running card; the opened note of a card that becomes the
   running card closes (not while it is a grey note, which stays). */
/* 1.15: wp_set_device_name when the cache cannot be made (the app ends, nothing is written), and
   with every allocation failing in turn (WP_NO_MEMORY or the clean status, the core usable). */
static void test_device_name_api(void)
{
    static seq q;
    api_start5(&q, "settings," DAY4 ",-");
    load_items(&q);
    lose_cache(q.core);
    q.dev.fail_delete_cache = true;
    size_t own = own_len(&q);
    vec_check(wp_set_device_name(q.core, "Office PC") == WP_EXIT_NO_LOCAL_DATA &&
                  own_len(&q) == own,
              NULL, "1.15", "the name without a cache that cannot be remade");
    seq_end(&q);
    bool failed = false;
    int clean = 0;
    for (long k = 0; k < 600 && clean < 5; k++) {
        api_start5(&q, "settings," DAY4 ",-");
        wp_buf_fail_after(k);
        wp_status st = wp_set_device_name(q.core, " Office\tPC ");
        wp_buf_fail_after(-1);
        vec_check(st == WP_OK || st == WP_NO_MEMORY, NULL, "0.1",
                  "wp_set_device_name: allocation %ld failing: status %d", k, (int)st);
        if (st == WP_NO_MEMORY) {
            failed = true;
            clean = 0;
            vec_check(wp_folder_changed(q.core) == WP_OK && wp_screen_now(q.core) != NULL, NULL,
                      "0.1", "wp_set_device_name: the core is not usable after allocation %ld", k);
        } else {
            clean++;
        }
        seq_end(&q);
    }
    vec_check(failed && clean == 5, NULL, "0.1",
              "wp_set_device_name: no allocation failed, or none went well");
}

static void test_e4_running_note(void)
{
    static seq q;
    api_start5(&q, "day," DAY4 ",-");
    wp_core *core = q.core;
    deliver_run(&q, N2);
    /* The run is of N2: the note of N1 opens; the note of N2 (the running card) does not. */
    vec_check(wp_open_note(core, id_of(N2), false) == WP_OK && !core->ui.note_open, NULL, "10.4",
              "the note of the running card opened");
    vec_check(wp_open_note(core, id_of(N1), false) == WP_OK && core->ui.note_open, NULL, "8.5",
              "the note of another card did not open beside a running card");
    seq_end(&q);
    /* A grey note stays open through a refresh; a note that becomes the running card's closes. */
    api_start5(&q, "day," DAY4 ",-");
    core = q.core;
    vec_check(wp_open_note(core, id_of(N1), false) == WP_OK &&
                  wp_keep_length(core, id_of(N1)) == WP_OK &&
                  wp_open_note(core, id_of(N1), false) == WP_OK && core->ui.note_open,
              NULL, "8.4", "setup: the grey note");
    vec_check(wp_time_passed(core) == WP_OK && core->ui.note_open, NULL, "8.5",
              "a grey note closed in a refresh");
    deliver_run(&q, N1);
    vec_check(wp_time_passed(core) == WP_OK && !core->ui.note_open, NULL, "8.5",
              "the note of a card that became the running card stayed open");
    seq_end(&q);
}

/* 1.9: the cache that cannot be read under the refresh of an opened note, or under the snapshot's
   own read; the control then goes on, or the app ends, or memory runs out. */
static void test_e4_refresh_cache(void)
{
    static seq q;
    for (int what = 0; what < 2; what++) {
        for (int ends = 0; ends < 2; ends++) {
            api_start5(&q, "day," DAY4 ",-");
            if (what == 0) {
                vec_check(wp_open_note(q.core, id_of(N1), false) == WP_OK && q.core->ui.note_open,
                          NULL, "8.5", "setup: the note");
                spoil_loaded(&q);
            } else {
                load_items(&q);
                q.core->items.loaded = false;
                spoil_cache(q.core);
            }
            q.dev.fail_delete_cache = ends == 1;
            wp_status st = wp_time_passed(q.core);
            vec_check(ends == 1 ? st == WP_EXIT_NO_LOCAL_DATA : st == WP_OK, NULL, "1.9",
                      "refresh (%s), the cache %s: status %d", what ? "the snapshot" : "the note",
                      ends ? "undeletable" : "remade", (int)st);
            seq_end(&q);
        }
        bool failed = false;
        for (long k = 0; k < 40; k++) {
            api_start5(&q, "day," DAY4 ",-");
            if (what == 0) {
                vec_check(wp_open_note(q.core, id_of(N1), false) == WP_OK, NULL, "8.5",
                          "setup: the note");
                spoil_loaded(&q);
            } else {
                load_items(&q);
                q.core->items.loaded = false;
                spoil_cache(q.core);
            }
            wp_buf_fail_after(k);
            wp_status st = wp_time_passed(q.core);
            wp_buf_fail_after(-1);
            vec_check(st == WP_OK || st == WP_NO_MEMORY, NULL, "0.1", "refresh: status %d",
                      (int)st);
            failed = failed || st == WP_NO_MEMORY;
            vec_check(wp_screen_now(q.core) != NULL, NULL, "1.9", "no screen after allocation %ld",
                      k);
            seq_end(&q);
        }
        vec_check(failed, NULL, "1.9", "refresh (%d): no allocation failed", what);
    }
}

static int dc_calls;
static int dc_mode; /* 0: the rebuild's cache creation runs out of memory; 1: the deletion fails */
static bool (*dc_real)(void *);

/* delete_cache of the host, the first call of each rebuild: its cache creation (the next
   allocation) fails, and in the second rebuild the deletion fails (dc_mode 1) or the creation
   fails again (dc_mode 0). */
static bool dc_hook(void *ctx)
{
    dc_calls++;
    if (dc_calls == 2 && dc_mode == 1)
        return false;
    wp_buf_fail_after(0);
    return dc_real(ctx);
}

/* A control whose edit fails at the cache (step 6 of 1.12) and whose rebuild runs out of memory
   leaves no cache: the refresh at the end of the control makes it, and that fails too. */
static void test_e4_no_cache_in_the_frame(void)
{
    static seq q;
    for (dc_mode = 0; dc_mode < 2; dc_mode++) {
        api_start5(&q, "day," DAY4 ",-");
        load_items(&q);
        dc_calls = 0;
        dc_real = q.core->store.host.private_storage.delete_cache;
        q.core->store.host.private_storage.delete_cache = dc_hook;
        wp_test_fail_cache(q.core, 0, 1);
        wp_status st = wp_tick(q.core, id_of(N1));
        wp_buf_fail_after(-1);
        vec_check(dc_calls == 2, NULL, "1.9", "mode %d: %d deletions of the cache", dc_mode,
                  dc_calls);
        vec_check(dc_mode == 0 ? st == WP_NO_MEMORY && q.core->store.exit == WP_OK
                               : st == WP_EXIT_NO_LOCAL_DATA,
                  NULL, "1.9", "mode %d: status %d", dc_mode, (int)st);
        q.core->store.host.private_storage.delete_cache = dc_real;
        wp_test_fail_cache(q.core, 0, 0);
        vec_check(dc_mode == 1 || (wp_folder_changed(q.core) == WP_OK && wp_screen_now(q.core)),
                  NULL, "1.9", "mode %d: the core is not usable", dc_mode);
        seq_end(&q);
    }
}

/* 0.7, 1.9: a dirty field's commit before a control whose cache then fails for good: the control
   does nothing more. */
static void test_e4_commit_then_exit(void)
{
    static seq q;
    api_start5(&q, "day," DAY4 "," N1);
    wp_core *core = q.core;
    vec_check(wp_field_changed(core, (wp_field){WP_FIELD_TITLE, {{0}}, 0}, "New", NULL) == WP_OK,
              NULL, "0.7", "setup: a dirty title");
    wp_test_fail_cache(core, 0, 1);
    q.dev.fail_delete_cache = true;
    size_t own = own_len(&q);
    wp_status st = wp_tick(core, id_of(N1));
    vec_check(st == WP_EXIT_NO_LOCAL_DATA && own_len(&q) > own, NULL, "1.9",
              "a control after a commit whose cache failed and could not be remade: status %d",
              (int)st);
    seq_end(&q);
}

/* ---- M5: the timer and the question of 6.5 under the controls -------------------------------- */

#define RUN6 INT64_C(1799999000000) /* the start of deliver_run's run */
#define MIN6 INT64_C(60000)
static const wp_field MINUTES6 = {WP_FIELD_MINUTES_SPENT, {{0}}, 0};

/* api_start5 with this install's timer on N1 (60 minutes: T is 120) and the clock `minutes`
   elapsed minutes after its start. */
static void api_start6(seq *q, const char *view_day_task, int64_t minutes)
{
    api_start5(q, view_day_task);
    deliver_run(q, N1);
    q->dev.now_ms = RUN6 + minutes * MIN6 + 30000;
}

static bool timer6(seq *q, const char *task, int64_t start)
{
    bool running = false;
    wp_id id;
    int64_t at = 0;
    memset(&id, 0, sizeof id);
    if (wp_test_own_run(q->core, &running, &id, &at) != WP_OK)
        return false;
    return task == NULL ? !running : running && strcmp(id.text, task) == 0 && at == start;
}

static bool question6(seq *q)
{
    const wp_screen *s = wp_screen_now(q->core);
    return s != NULL && s->question != NULL;
}

static bool tail_has(seq *q, size_t from, const char *text)
{
    const wp_fake_file *f = own_file(q);
    const size_t n = strlen(text);
    for (size_t i = from; f && f->exists && i + n <= f->len; i++)
        if (memcmp(f->data + i, text, n) == 0)
            return true;
    return false;
}

/* 6.5, 0.7: the question comes at T elapsed minutes; input in its field makes it dirty and no
   edit; Enter in it does nothing; "Save" with a value above the elapsed minutes makes no edit and
   empties the field; "Save" with a value ends the timer at run.start + m minutes; then the question
   is gone and the field with it.  10.2: fourteen days. */
static void test_m5_question(void)
{
    static seq q;
    api_start6(&q, "day," DAY4 ",-", 119);
    wp_core *core = q.core;
    vec_check(!question6(&q) && timer6(&q, N1, RUN6), NULL, "6.5",
              "the question shows at 119 elapsed minutes of a task of 60");
    vec_check(wp_field_changed(core, MINUTES6, "5", NULL) == WP_OK &&
                  !core->fields.minutes_spent.dirty,
              NULL, "0.7", "input in the field of a question that is not shown was taken");
    q.dev.now_ms += MIN6;
    vec_check(question6(&q), NULL, "6.5", "no question at 120 elapsed minutes of a task of 60");
    size_t own = own_len(&q);
    vec_check(wp_set_day_count(core, 14) == WP_OK && core->ui.day_count == 14 &&
                  wp_set_day_count(core, 1) == WP_OK && core->ui.day_count == 1 && question6(&q),
              NULL, "10.2", "fourteen days, then one, beside the question");
    vec_check(wp_field_changed(core, MINUTES6, "7x", NULL) == WP_OK &&
                  core->fields.minutes_spent.dirty && own_len(&q) == own,
              NULL, "0.7", "input in the field of the question");
    char *dirty = dump(&core->fields);
    vec_check(wp_field_enter(core, MINUTES6) == WP_OK && own_len(&q) == own &&
                  timer6(&q, N1, RUN6) && core->fields.minutes_spent.dirty,
              NULL, "0.7", "Enter in the field of the question did something");
    char *after = dump(&core->fields);
    vec_check(strcmp(dirty, after) == 0, NULL, "0.7", "Enter changed the field of the question: %s",
              after);
    free(dirty);
    free(after);
    /* 121 is above the elapsed minutes: no edit, the question stays, the field is empty */
    vec_check(wp_field_changed(core, MINUTES6, "121", NULL) == WP_OK &&
                  wp_save_minutes_spent(core) == WP_OK && own_len(&q) == own &&
                  timer6(&q, N1, RUN6) && !core->fields.minutes_spent.dirty && question6(&q),
              NULL, "6.5", "Save of 121 at 120 elapsed minutes");
    /* an empty field has no value: nothing */
    vec_check(wp_save_minutes_spent(core) == WP_OK && own_len(&q) == own && timer6(&q, N1, RUN6) &&
                  question6(&q),
              NULL, "6.5", "Save of an empty field");
    char seg[200];
    snprintf(seg, sizeof seg,
             "\"start\":%" PRId64 ",\"end\":%" PRId64 "}],[\"r" INSTALL "\",\"run\",null]", RUN6,
             RUN6 + 45 * MIN6);
    vec_check(wp_field_changed(core, MINUTES6, "45", NULL) == WP_OK &&
                  wp_save_minutes_spent(core) == WP_OK && tail_has(&q, own, seg) &&
                  timer6(&q, NULL, 0) && !core->fields.minutes_spent.dirty && !question6(&q),
              NULL, "6.5", "Save of 45 at 120 elapsed minutes");
    seq_end(&q);

    /* "Still working": the question comes back at elapsed + T; "Stop now" ends at now */
    api_start6(&q, "day," DAY4 ",-", 130);
    core = q.core;
    own = own_len(&q);
    vec_check(question6(&q) && wp_still_working(core) == WP_OK && !question6(&q) &&
                  own_len(&q) == own && timer6(&q, N1, RUN6),
              NULL, "6.5", "Still working at 130 elapsed minutes");
    q.dev.now_ms = RUN6 + 249 * MIN6 + 59999;
    vec_check(!question6(&q) && wp_stop_now(core) == WP_OK && timer6(&q, N1, RUN6) &&
                  wp_save_minutes_spent(core) == WP_OK && own_len(&q) == own,
              NULL, "6.5", "the controls of a snoozed question did something at 249 minutes");
    q.dev.now_ms = RUN6 + 250 * MIN6;
    snprintf(seg, sizeof seg,
             "\"start\":%" PRId64 ",\"end\":%" PRId64 "}],[\"r" INSTALL "\",\"run\",null]", RUN6,
             RUN6 + 250 * MIN6);
    vec_check(question6(&q) && wp_stop_now(core) == WP_OK && tail_has(&q, own, seg) &&
                  timer6(&q, NULL, 0) && !question6(&q),
              NULL, "6.5", "Stop now at 250 elapsed minutes, snoozed at 130");
    seq_end(&q);
}

/* A line of another install with the greatest stamp there is, so that every edit of this install
   is refused by step 3 of 1.12, 6.3's included: it gives this install a run on a string that is no
   task (2.4), which stays (6.3 rule 2 cannot write).  D-M5-8: no card has its control, a Start is
   an edit (refused here), and the question shows for it with len 0 (T = 120). */
static void test_m5_run_on_a_string(void)
{
    static seq q;
    static const char *const names[] = {"x", "t00000000000000zz"};
    for (size_t i = 0; i < COUNT(names); i++) {
        api_start5(&q, "day," DAY4 ",-");
        wp_core *core = q.core;
        char json[512], line[600];
        int n = snprintf(json, sizeof json,
                         "{\"l\":9007199254740991,\"c\":9007199254740991,"
                         "\"d\":\"00000000000000dd\",\"w\":[[\"r" INSTALL
                         "\",\"run\",{\"task\":\"%s\",\"start\":%" PRId64 "}]]}",
                         names[i], RUN6);
        int m = snprintf(line, sizeof line, "%08" PRIx32 " %s\n",
                         wp_crc32((const uint8_t *)json, (size_t)n), json);
        wp_fake_deliver(wp_fake_folder_find(&q.dev, ROOT), "00000000000000dd.log",
                        (const uint8_t *)line, (size_t)m);
        const size_t own = own_len(&q);
        vec_check(wp_folder_changed(core) == WP_OK && core->store.exit == WP_OK &&
                      !core->store.unavailable && own_len(&q) == own,
                  NULL, "6.3", "the pass that reads a run on \"%s\"", names[i]);
        bool running = false;
        wp_id id;
        int64_t at = 0;
        vec_check(wp_test_own_run(core, &running, &id, &at) == WP_OK && running && at == RUN6, NULL,
                  "1.12", "the run on \"%s\" was ended though no edit can be made", names[i]);
        q.dev.now_ms = RUN6 + 119 * MIN6;
        const wp_screen *s = wp_screen_now(core);
        vec_check(s != NULL && s->question == NULL, NULL, "6.5",
                  "the question of a run on \"%s\" at 119 minutes", names[i]);
        vec_check(wp_stop_timer(core, id_of(N1)) == WP_OK &&
                      wp_start_timer(core, id_of(N1)) == WP_OK && own_len(&q) == own &&
                      wp_test_own_run(core, &running, &id, &at) == WP_OK && running && at == RUN6,
                  NULL, "6.1", "Stop and Start on a card beside a run on \"%s\"", names[i]);
        q.dev.now_ms = RUN6 + 120 * MIN6;
        s = wp_screen_now(core);
        vec_check(s != NULL && s->question != NULL, NULL, "6.5",
                  "no question for a run on \"%s\" at 120 minutes", names[i]);
        vec_check(wp_stop_now(core) == WP_OK && own_len(&q) == own, NULL, "1.12",
                  "Stop now wrote a line that step 3 refuses");
        seq_end(&q);
    }
}

typedef struct case6 {
    const char *name;
    const char *ui;
    wp_status (*call)(wp_core *);
    bool typed;  /* "45" in the field of the question first */
    int64_t end; /* the elapsed minutes at which the clean call ends the timer, or -1 */
} case6;

CALL(t_changed, wp_field_changed(core, MINUTES6, "30", NULL))
CALL(t_enter, wp_field_enter(core, MINUTES6))
CALL(t_start, wp_start_timer(core, id_of(N2)))
CALL(t_stop, wp_stop_timer(core, id_of(N1)))
CALL(t_tick, wp_tick(core, id_of(N1)))
CALL(t_delete, wp_delete_task(core, id_of(N1)))
CALL(t_pass, wp_folder_changed(core))

static const case6 cases6[] = {
    {"input in the field of the question", "day," DAY4 ",-", t_changed, false, -1},
    {"input in the dirty field of the question", "day," DAY4 ",-", t_changed, true, -1},
    {"Enter in the field of the question", "day," DAY4 ",-", t_enter, true, -1},
    {"Start on another card", "todo," DAY4 ",-", t_start, false, 125},
    {"Start on another card, the field dirty", "todo," DAY4 ",-", t_start, true, 125},
    {"Stop", "day," DAY4 ",-", t_stop, false, 125},
    {"Stop, the field dirty", "day," DAY4 ",-", t_stop, true, 125},
    {"Still working", "day," DAY4 ",-", c_still, false, -1},
    {"Still working, the field dirty", "day," DAY4 ",-", c_still, true, -1},
    {"Stop now", "day," DAY4 ",-", c_stop_now, false, 125},
    {"Stop now, the field dirty", "day," DAY4 ",-", c_stop_now, true, 125},
    {"Save", "day," DAY4 ",-", c_save, true, 45},
    {"Save of an empty field", "day," DAY4 ",-", c_save, false, -1},
    {"tick of the running card", "day," DAY4 ",-", t_tick, true, 125},
    {"delete of the running card", "day," DAY4 "," N1, t_delete, true, 125},
    {"wp_time_passed", "day," DAY4 ",-", c_time, true, -1},
    {"a read pass", "day," DAY4 ",-", t_pass, true, -1},
};

/* The cases with a path of their own through the frame, for the sweeps that take long. */
static const size_t long6[] = {1, 2, 4, 5, 7, 9, 11, 16};

static void start6(seq *q, const case6 *c)
{
    api_start6(q, c->ui, 125);
    if (c->typed)
        vec_check(wp_field_changed(q->core, MINUTES6, "45", NULL) == WP_OK &&
                      q->core->fields.minutes_spent.dirty,
                  NULL, "0.7", "%s: setup: the field of the question", c->name);
    q->dev.now_ms = RUN6 + 125 * MIN6;
}

/* What the timer is after a case: as before, or ended where the clean call ends it (the segment is
   in the own log).  Never anything else. */
static void check6(seq *q, const case6 *c, size_t own, bool must_be_done, const char *how, long k)
{
    char seg[200];
    snprintf(seg, sizeof seg, "\"start\":%" PRId64 ",\"end\":%" PRId64 "}]", RUN6,
             RUN6 + c->end * MIN6);
    const bool grown = own_len(q) != own;
    bool running = false;
    wp_id id;
    int64_t at = 0;
    wp_status st = wp_test_own_run(q->core, &running, &id, &at);
    vec_check(st == WP_OK, NULL, "1.9", "%s, %s %ld: the run cannot be read: %d", c->name, how, k,
              (int)st);
    if (grown)
        vec_check(c->end >= 0 && tail_has(q, own, seg) &&
                      (!running || (c->call == t_start && strcmp(id.text, N2) == 0)),
                  NULL, "6.2", "%s, %s %ld: the own log grew without the end of the timer", c->name,
                  how, k);
    else
        vec_check(running && strcmp(id.text, N1) == 0 && at == RUN6 &&
                      !(must_be_done && c->end >= 0),
                  NULL, "6.2", "%s, %s %ld: no line, and the timer is %s", c->name, how, k,
                  running ? "on" : "off");
}

/* Every allocation of the core, then of SQLite, failing in turn under each control of the timer,
   with the question shown: WP_OK or WP_NO_MEMORY, the timer as it was or ended as the clean call
   ends it, and the core usable. */
static void test_m5_out_of_memory(void)
{
    static seq q;
    for (size_t i = 0; i < COUNT(cases6); i++) {
        const case6 *c = &cases6[i];
        start6(&q, c);
        size_t own = own_len(&q);
        wp_status st = c->call(q.core);
        vec_check(st == WP_OK, NULL, "0.1", "%s: the clean call gave status %d", c->name, (int)st);
        check6(&q, c, own, true, "clean", 0);
        seq_end(&q);
        bool is_long = false;
        for (size_t j = 0; j < COUNT(long6); j++)
            is_long = is_long || long6[j] == i;
        /* SQLite's allocations: on the cases of long6, every second one (a statement makes several) */
        for (int kind = 0; kind < (is_long ? 2 : 1); kind++) {
            long failed = 0, clean = 0;
            for (long k = 0; k < 4000 && clean < 3; k += 1 + kind) {
                start6(&q, c);
                own = own_len(&q);
                if (kind == 0)
                    wp_buf_fail_after(k);
                else
                    sq_fail_after(k);
                st = c->call(q.core);
                wp_buf_fail_after(-1);
                const bool fired = kind == 0 ? st == WP_NO_MEMORY : sq_countdown < 0;
                sq_fail_after(-1);
                vec_check(st == WP_OK || st == WP_NO_MEMORY, NULL, "0.1",
                          "%s: %s %ld failing: status %d", c->name,
                          kind ? "SQLite's allocation" : "allocation", k, (int)st);
                failed += st == WP_NO_MEMORY;
                clean = fired ? 0 : clean + 1;
                check6(&q, c, own, !fired, kind ? "SQLite's allocation" : "allocation", k);
                vec_check(wp_folder_changed(q.core) == WP_OK && wp_screen_now(q.core) != NULL, NULL,
                          "1.9", "%s: %s %ld failing: the core is not usable", c->name,
                          kind ? "SQLite's allocation" : "allocation", k);
                seq_end(&q);
            }
            vec_check(clean == 3, NULL, "0.1", "%s still fails with 4000 failures of kind %d",
                      c->name, kind);
            (void)failed;
        }
    }
}

/* 1.9 under each control of the timer: the cache cannot be read where this install's run is read.
   It is remade and the control goes on (or did nothing: the timer is as it was); when it cannot be
   deleted the app ends. */
static void test_m5_cache_read(void)
{
    static seq q;
    for (int ends = 0; ends < 2; ends++) {
        for (size_t i = 0; i < COUNT(cases6); i++) {
            const case6 *c = &cases6[i];
            start6(&q, c);
            const size_t own = own_len(&q);
            spoil_loaded(&q);
            q.dev.fail_delete_cache = ends == 1;
            wp_status st = c->call(q.core);
            if (ends == 1) {
                vec_check(st == WP_EXIT_NO_LOCAL_DATA &&
                              q.core->store.exit == WP_EXIT_NO_LOCAL_DATA &&
                              wp_screen_now(q.core) == NULL,
                          NULL, "1.9", "%s with the cache unreadable and undeletable: status %d",
                          c->name, (int)st);
            } else {
                vec_check(st == WP_OK && q.core->store.exit == WP_OK, NULL, "1.9",
                          "%s with the cache unreadable: status %d", c->name, (int)st);
                check6(&q, c, own, false, "the cache unreadable", 0);
                vec_check(wp_screen_now(q.core) != NULL, NULL, "1.9",
                          "%s with the cache unreadable: no screen", c->name);
            }
            seq_end(&q);
        }
    }
}

/* 1.10: in "Folder unavailable" mode the question is not shown and its controls do nothing; it is
   back with the folder. */
static void test_m5_question_unavailable(void)
{
    static seq q;
    api_start6(&q, "day," DAY4 ",-", 125);
    wp_core *core = q.core;
    wp_fake_folder *d = wp_fake_folder_find(&q.dev, ROOT);
    const size_t own = own_len(&q);
    vec_check(question6(&q) && wp_field_changed(core, MINUTES6, "45", NULL) == WP_OK &&
                  core->fields.minutes_spent.dirty,
              NULL, "6.5", "setup: the question and its field");
    d->available = false;
    vec_check(wp_folder_changed(core) == WP_OK && core->store.unavailable && !question6(&q) &&
                  !core->fields.minutes_spent.dirty,
              NULL, "1.10", "the question is shown in Folder unavailable mode");
    vec_check(wp_field_changed(core, MINUTES6, "45", NULL) == WP_OK &&
                  !core->fields.minutes_spent.dirty && wp_save_minutes_spent(core) == WP_OK &&
                  wp_still_working(core) == WP_OK && wp_stop_now(core) == WP_OK &&
                  wp_stop_timer(core, id_of(N1)) == WP_OK && own_len(&q) == own && !question6(&q),
              NULL, "1.10", "a control of the question did something in Folder unavailable mode");
    d->available = true;
    wp_status back = wp_thirty_seconds_passed(core); /* the attempt of 1.10 */
    vec_check(back == WP_OK && !core->store.unavailable && question6(&q) && timer6(&q, N1, RUN6) &&
                  own_len(&q) == own,
              NULL, "1.10",
              "the folder is back: status %d, unavailable %d, question %d, timer %d, "
              "own log %zu (was %zu)",
              (int)back, (int)core->store.unavailable, (int)question6(&q),
              (int)timer6(&q, N1, RUN6), own_len(&q), own);
    seq_end(&q);
}

/* 1.9 at every place a control of the timer reads the cache: the statement running there is
   interrupted (the virtual machine instructions of SQLite in turn).  The cache is remade and the
   control went on or did nothing (the timer as it was, or ended as the clean call ends it); when
   the cache cannot be deleted the app ends. */
static void test_m5_cache_interrupted(void)
{
    static seq q;
    for (int ends = 0; ends < 2; ends++) {
        for (size_t i = 0; i < COUNT(long6); i++) {
            const case6 *c = &cases6[long6[i]];
            long exits = 0;
            bool fired = true;
            /* every second instruction when the app ends, every fifth when it goes on: a statement
               that reads runs a dozen or more */
            for (long k = 0; fired; k += ends ? 2 : 5) {
                if (k > 20000)
                    vec_die("%s: more than 20000 instructions", c->name);
                start6(&q, c);
                load_items(&q);
                const size_t own = own_len(&q);
                sqlite3 *db = wp_cache_db(q.core->store.cache);
                const uint64_t serial = q.core->store.cache_serial;
                q.dev.fail_delete_cache = ends == 1;
                sqh_arm(db, SQH_INTERRUPT, k);
                wp_status st = c->call(q.core);
                fired = sqh_fired();
                if (q.core->store.cache != NULL && q.core->store.cache_serial == serial)
                    sqh_unarm(db);
                else
                    sqh_left = -1;
                q.dev.fail_delete_cache = false;
                vec_check(st == q.core->store.exit &&
                              (st == WP_OK || (ends == 1 && fired && st == WP_EXIT_NO_LOCAL_DATA)),
                          NULL, "1.9",
                          "%s, instruction %ld interrupted (ends %d): status %d, exit %d", c->name,
                          k, ends, (int)st, (int)q.core->store.exit);
                if (st == WP_OK) {
                    check6(&q, c, own, !fired, "instruction", k);
                    vec_check(wp_screen_now(q.core) != NULL, NULL, "1.9",
                              "%s, instruction %ld interrupted: no screen", c->name, k);
                } else {
                    exits++;
                    vec_check(wp_screen_now(q.core) == NULL, NULL, "1.9",
                              "%s, instruction %ld interrupted: a screen after the exit", c->name,
                              k);
                }
                seq_end(&q);
            }
            vec_check(ends == 0 || exits > 0, NULL, "1.9", "%s: no interrupted run ended the app",
                      c->name);
        }
    }
}

/* 1.9: a cache error in the read pass that rebuilds the cache, its last step (6.3) included, ends
   the app.  The rebuild runs on a new connection, interrupted at each of its first instructions
   and at every thirteenth after them. */
static void test_m5_rebuild_interrupted(void)
{
    static seq q;
    const case6 *c = &cases6[COUNT(cases6) - 1]; /* a read pass */
    long exits = 0, k = 0;
    for (bool fired = true; fired; k += k < 64 ? 1 : 13) {
        if (k > 100000)
            vec_die("the rebuild: more than 100000 instructions");
        start6(&q, c);
        load_items(&q);
        const size_t own = own_len(&q);
        lose_cache(q.core);
        sqh_arm_next(SQH_INTERRUPT, k);
        wp_status st = wp_folder_changed(q.core);
        fired = sqh_fired();
        sqh_disarm();
        vec_check(st == q.core->store.exit &&
                      (st == WP_OK || (fired && st == WP_EXIT_NO_LOCAL_DATA)),
                  NULL, "1.9", "the rebuild interrupted at instruction %ld: status %d, exit %d", k,
                  (int)st, (int)q.core->store.exit);
        if (st == WP_OK) {
            check6(&q, c, own, false, "instruction of the rebuild", k);
            vec_check(wp_screen_now(q.core) != NULL, NULL, "1.9",
                      "the rebuild interrupted at instruction %ld: no screen", k);
        } else {
            exits++;
        }
        seq_end(&q);
    }
    vec_check(exits > 100, NULL, "1.9",
              "only %ld interrupted rebuilds ended the app (%ld instructions)", exits, k);
}

/* 6.5, D-M5-5: the snooze is read from app-private storage when the app opens; when memory ran
   out there it is read at the first need, by the screen or by a control of the question, and until
   that read has been made neither answers (WP_NO_MEMORY, no screen).  The stored snooze then
   counts: the question of a timer of 125 minutes (T = 120), snoozed to 500, is not shown. */
static void test_m5_snooze_read_later(void)
{
    static seq q;
    for (int use = 0; use < 3; use++) {
        bool found = false;
        long refused = 0;
        for (long k = 0; k < 400 && !found; k++) {
            api_device5(&q);
            char w[256], stored[64];
            uint8_t line[512];
            snprintf(w, sizeof w,
                     "[\"r" INSTALL "\",\"run\",{\"task\":\"" N1 "\",\"start\":%" PRId64 "}]",
                     RUN6);
            size_t n = make_line(line, sizeof line, 500, w);
            wp_fake_deliver(wp_fake_folder_find(&q.dev, ROOT), "00000000000000dd.log", line, n);
            snprintf(stored, sizeof stored, "[%" PRId64 ", 500]", RUN6);
            wp_fake_put(&q.dev, WP_KEY_SNOOZE, (const uint8_t *)stored, strlen(stored));
            q.dev.now_ms = RUN6 + 125 * MIN6;
            wp_buf_fail_after(k);
            wp_status st = wp_open(wp_fake_host(&q.dev), &q.core);
            wp_buf_fail_after(-1);
            vec_check(st == WP_OK || st == WP_NO_MEMORY, NULL, "0.1",
                      "wp_open with allocation %ld failing: status %d", k, (int)st);
            q.open = st == WP_OK;
            if (st == WP_OK && !q.core->snooze.loaded) {
                found = true;
                wp_core *core = q.core;
                const size_t own = own_len(&q);
                for (long j = 0; j < 200; j++) {
                    wp_buf_fail_after(j);
                    const wp_screen *s = NULL;
                    wp_status call = WP_OK;
                    if (use == 0)
                        s = wp_screen_now(core);
                    else
                        call = use == 1 ? wp_stop_now(core) : wp_still_working(core);
                    wp_buf_fail_after(-1);
                    const bool failed = use == 0 ? s == NULL : call == WP_NO_MEMORY;
                    vec_check(use == 0 || call == WP_OK || call == WP_NO_MEMORY, NULL, "0.1",
                              "use %d, allocation %ld failing: status %d", use, j, (int)call);
                    if (!failed) {
                        vec_check(core->snooze.loaded && core->snooze.set &&
                                      core->snooze.start == RUN6 && core->snooze.minutes == 500,
                                  NULL, "6.5", "use %d: an answer without the stored snooze", use);
                        vec_check(use != 0 || s->question == NULL, NULL, "6.5",
                                  "the question of a snoozed timer is shown");
                        break;
                    }
                    refused += !core->snooze.loaded;
                }
                vec_check(own_len(&q) == own && timer6(&q, N1, RUN6) && !question6(&q), NULL, "6.5",
                          "use %d: the snoozed timer was ended, or its question is shown", use);
            }
            seq_end(&q);
        }
        vec_check(found && refused > 0, NULL, "6.5",
                  "use %d: no wp_open left the snooze unread (%d), or no later read failed (%ld)",
                  use, (int)found, refused);
    }
}

/* The cache cannot be read under the refresh (the offers of the open panel read this install's
   run), the rebuild's pass reads a line that ticks the task of the timer, and its last step ends
   the timer (6.3 rule 1): the snapshot the refresh read is then older than the cache, and the
   screen reads it again, which can run out of memory.  No screen then; after the next pass the
   timer is ended, once. */
static void test_m5_edit_in_the_rebuild(void)
{
    static seq q;
    long failed = 0, clean = 0;
    for (long k = 0; k < 600 && clean < 3; k++) {
        api_start5(&q, "day," DAY4 ",-");
        deliver_run(&q, N2);
        k_panel(&q);
        uint8_t line[512];
        char w[128];
        snprintf(w, sizeof w, "[\"" N2 "\",\"done\",%" PRId64 "]", RUN6 + 2 * MIN6);
        const size_t n = make_line(line, sizeof line, 600, w);
        wp_fake_deliver(wp_fake_folder_find(&q.dev, ROOT), "00000000000000ee.log", line, n);
        const size_t own = own_len(&q);
        spoil_loaded(&q);
        wp_buf_fail_after(k);
        const wp_screen *s = wp_screen_now(q.core);
        wp_buf_fail_after(-1);
        failed += s == NULL;
        clean = s == NULL ? 0 : clean + 1;
        /* whatever failed, the next pass leaves the timer ended at the done time, once */
        vec_check(wp_folder_changed(q.core) == WP_OK && wp_screen_now(q.core) != NULL &&
                      q.core->store.exit == WP_OK,
                  NULL, "1.9", "no screen after allocation %ld failed under the rebuild", k);
        char seg[200];
        snprintf(seg, sizeof seg,
                 "\"start\":%" PRId64 ",\"end\":%" PRId64 "}],[\"r" INSTALL "\",\"run\",null]",
                 RUN6, RUN6 + 2 * MIN6);
        const wp_fake_file *f = own_file(&q);
        int ends = 0;
        for (size_t i = own; f && f->exists && i + 10 <= f->len; i++)
            ends += memcmp(f->data + i, "\"run\",null", 10) == 0;
        vec_check(tail_has(&q, own, seg) && ends == 1 && timer6(&q, NULL, 0), NULL, "6.3",
                  "allocation %ld failing: the timer on a done task is not ended at the done "
                  "time, or %d times",
                  k, ends);
        seq_end(&q);
    }
    vec_check(failed > 0 && clean == 3, NULL, "1.9", "the rebuild with an edit: %ld failed",
              failed);
}

/* 3.10: "Change" when the cache is gone and cannot be made again: the app ends, nothing is copied. */
static void test_m5_change_folder_without_cache(void)
{
    static seq q;
    api_start5(&q, "settings," DAY4 ",-");
    wp_fake_mkdir(&q.dev, NEW);
    load_items(&q);
    lose_cache(q.core);
    q.dev.fail_delete_cache = true;
    wp_status st = wp_change_folder(q.core, NEW);
    const wp_fake_folder *d = wp_fake_folder_find(&q.dev, NEW);
    vec_check(st == WP_EXIT_NO_LOCAL_DATA && q.core->store.exit == WP_EXIT_NO_LOCAL_DATA &&
                  !private_is(&q.dev, WP_KEY_FOLDER, NEW) && d != NULL &&
                  wp_fake_file_find(d, OTHER_LOG) == NULL,
              NULL, "1.9", "wp_change_folder without a cache that can be made: status %d", (int)st);
    seq_end(&q);
}

/* 1.9, 10.2: the screen's second read of the snapshot.  With the panel open the refresh meets the
   spoiled cache in the offers' read of the run and remakes the cache; with no last step of a pass
   (whose read would load the snapshot of the new cache first) wp_screen_now then loads it whole,
   and that can run out of memory: no screen, nothing else changed, and the next call has one. */
static void test_e5_screen_second_load(void)
{
    static seq q;
    long failed = 0;
    for (long k = 0; k < 400; k++) {
        api_start5(&q, "day," DAY4 ",-");
        vec_check(wp_open_panel(q.core, first_day(q.core)) == WP_OK && q.core->ui.panel, NULL,
                  "5.3", "setup: the panel");
        load_items(&q);
        q.core->store.last_step = NULL;
        spoil_cache(q.core);
        wp_buf_fail_after(k);
        const wp_screen *s = wp_screen_now(q.core);
        wp_buf_fail_after(-1);
        vec_check(s != NULL || q.core->store.exit == WP_OK, NULL, "1.9",
                  "the screen's second load, allocation %ld failing: exit %d", k,
                  (int)q.core->store.exit);
        if (s == NULL) {
            failed++;
            vec_check(wp_folder_changed(q.core) == WP_OK && wp_screen_now(q.core) != NULL, NULL,
                      "1.9", "no screen after allocation %ld failed", k);
        }
        seq_end(&q);
        if (s != NULL && k > 0)
            break;
    }
    vec_check(failed > 0, NULL, "1.9", "no allocation failure reached the screen's second load");
}

/* 10.8, 1.9: a press of a glance control (tick, Open, Start) on a card that is not shown reads the
   own run (10.3), and the cache is interrupted at each instruction in turn; the press does nothing
   (the card is not on the glance).  The cache is remade (ends 0), cannot be remade (1: the status
   is the exit's, for one instruction at least) or the remaking runs out of memory (2: no memory,
   for one at least). */
static void test_e5_glance_cache(void)
{
    static seq q;
    static const char *const names[3] = {"tick", "Open", "Start"};
    for (int call = 0; call < 3; call++) {
        for (int ends = 0; ends < 3; ends++) {
            bool exited = false;
            bool no_memory = false;
            bool fired = true;
            for (long k = 0; k < 4000 && fired; k++) {
                api_start5(&q, "settings,2027-01-15,-");
                load_items(&q);
                q.dev.fail_delete_cache = ends == 1;
                dc_mode = 0;
                dc_calls = 0;
                dc_real = q.core->store.host.private_storage.delete_cache;
                if (ends == 2)
                    q.core->store.host.private_storage.delete_cache = dc_hook;
                size_t own = own_len(&q);
                sqlite3 *db = wp_cache_db(q.core->store.cache);
                sqh_arm(db, SQH_INTERRUPT, k);
                wp_status st = call == 0   ? wp_tick(q.core, id_of(N2))
                               : call == 1 ? wp_open_task(q.core, id_of(N2))
                                           : wp_start_timer(q.core, id_of(N2));
                wp_buf_fail_after(-1);
                fired = sqh_fired();
                if (q.core->store.cache != NULL && wp_cache_db(q.core->store.cache) == db)
                    sqh_unarm(db);
                sqh_left = -1;
                q.core->store.host.private_storage.delete_cache = dc_real;
                vec_check(st == WP_OK || st == WP_EXIT_NO_LOCAL_DATA || st == WP_NO_MEMORY, NULL,
                          "10.8", "%s of a card off the glance, interrupt %ld: status %d",
                          names[call], k, (int)st);
                vec_check(own_len(&q) == own, NULL, "10.8", "the press wrote to the own log");
                exited = exited || st == WP_EXIT_NO_LOCAL_DATA;
                no_memory = no_memory || st == WP_NO_MEMORY;
                seq_end(&q);
            }
            vec_check(!fired, NULL, "10.8", "%s, ends %d: still interrupted with 4000 instructions",
                      names[call], ends);
            vec_check(exited == (ends == 1) && no_memory == (ends == 2), NULL, "1.9",
                      "%s, ends %d: the app ended %d, no memory %d", names[call], ends, (int)exited,
                      (int)no_memory);
        }
    }
}

/* 10.3, 6.3: the run of a task that is done is ended after the read pass, by an edit of the own log;
   when that edit fails (the append), the app is in "Folder unavailable" mode (1.10) and the run
   stays in the cache, with 6.3 not evaluated.  Its task is done, so no card is the running card
   (10.3): Open on a card off the glance (a control that works in the mode, 10.8) reads the run, finds
   that it is not the running card of the task, and opens nothing. */
static void test_e5_run_not_ended(void)
{
    static seq q;
    api_start5(&q, "settings,2027-01-15,-");
    wp_fake_folder *d = wp_fake_folder_find(&q.dev, ROOT);
    char w[512];
    snprintf(w, sizeof w,
             "[\"r" INSTALL "\",\"run\",{\"task\":\"t00000000000000c1\",\"start\":1799999000000}]");
    uint8_t line[1024];
    size_t n = make_line(line, sizeof line, 500, w);
    wp_fake_deliver(d, "00000000000000dd.log", line, n);
    d->fail_append = 1;
    wp_status st = wp_folder_changed(q.core);
    d->fail_append = 0;
    bool running = false;
    const uint8_t *task = NULL;
    size_t task_len = 0;
    int64_t start = 0;
    vec_check(wp_ownrun_get(&q.core->store, q.core->store.arena, &running, &task, &task_len,
                            &start) == WP_ERR_OK &&
                  running && q.core->store.unavailable,
              NULL, "6.3",
              "setup: the run of the done task was ended, or the mode not entered (%d)", (int)st);
    size_t own = own_len(&q);
    vec_check(
        wp_open_task(q.core, id_of(N2)) == WP_OK && !q.core->ui.task_open && own_len(&q) == own,
        NULL, "10.8", "Open of a card off the glance, with the run of a done task, did something");
    seq_end(&q);
}

/* 10.2, 10.8, 10.10, 10.4: wp_screen_build on a screen with a glance, the next line and, with a run,
   the running card, the arena of the screen holding all but `room` bytes of its first block so that
   the allocation that does not fit needs a new block, which the failing hook refuses (as screen_test.c
   does); for each room, the first allocations of every kind failing as well.  An error, or the
   screen of the clean run. */
static void test_e5_screen_memory(void)
{
    static seq q;
    for (int run = 0; run < 5; run++) {
        api_start5(&q, run == 4 ? "todo," DAY4 ",-" : "day," DAY4 ",-");
        if (run == 4) {
            /* 8.4, 8.5: N2 ("Report", usually 30 min) of no length and first in the To-do view, so
               that its note is the first text the screen formats. */
            const wp_field len = {WP_FIELD_LENGTH, {{0}}, 0};
            vec_check(wp_set_priority(q.core, id_of(N2), 3) == WP_OK &&
                          wp_open_task(q.core, id_of(N2)) == WP_OK &&
                          wp_field_changed(q.core, len, "0", NULL) == WP_OK &&
                          wp_field_enter(q.core, len) == WP_OK &&
                          wp_close_task(q.core, id_of(N2)) == WP_OK,
                      NULL, "8.4", "setup: N2 of no length");
        }
        if (run == 3) {
            /* A next line longer than the screen's text buffer, which grows for it. */
            const wp_screen *first = wp_screen_now(q.core);
            vec_check(first != NULL && first->has_next, NULL, "10.10", "setup: no next task");
            if (first == NULL || !first->has_next) {
                seq_end(&q);
                continue;
            }
            const wp_id next = first->next;
            char title[201];
            memset(title, 'x', sizeof title - 1);
            title[sizeof title - 1] = '\0';
            const wp_field field = {WP_FIELD_TITLE, {{0}}, 0};
            vec_check(wp_open_task(q.core, next) == WP_OK &&
                          wp_field_changed(q.core, field, title, NULL) == WP_OK &&
                          wp_field_enter(q.core, field) == WP_OK &&
                          wp_close_task(q.core, next) == WP_OK,
                      NULL, "10.10", "setup: the long title");
        }
        if (run == 1)
            deliver_run(&q, N1);
        else if (run == 2)
            deliver_run(&q, C4);
        wp_core *core = q.core;
        const wp_screen *clean_screen = wp_screen_now(core);
        vec_check(clean_screen != NULL, NULL, "10.8", "run %d: the clean screen is NULL", run);
        if (clean_screen == NULL) {
            seq_end(&q);
            continue;
        }
        wp_buf clean;
        wp_buf_init(&clean);
        screen_json(&clean, clean_screen);
        const int64_t reading = core->store.host.clock.now_ms(core->store.host.clock.ctx);
        const wp_screen_in in = {.store = &core->store,
                                 .ui = &core->ui,
                                 .folds = &core->folds,
                                 .fields = &core->fields,
                                 .items = &core->items,
                                 .now = wp_hlc_now(reading),
                                 .clock_in_range = reading == wp_hlc_now(reading),
                                 .undo = &core->undo,
                                 .today = core->today,
                                 .today_start = core->today_start,
                                 .suggest = &core->suggest,
                                 .snooze = &core->snooze};
        for (long room = 0; room <= 40960; room += 16) {
            bool fits = false;
            for (long k = 0; k < 200 && !fits; k++) {
                wp_arena *arena = NULL;
                wp_screen out;
                memset(&out, 0, sizeof out);
                if (wp_arena_new(&arena) != WP_ERR_OK ||
                    wp_arena_alloc(arena, 65536 - (size_t)room) == NULL)
                    vec_die("out of memory");
                wp_buf_fail_after(k);
                wp_err e = wp_screen_build(&in, arena, &out);
                wp_buf_fail_after(-1);
                vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "10.8",
                          "run %d, room %ld, allocation %ld failing: error %d", run, room, k,
                          (int)e);
                if (e == WP_ERR_OK) {
                    wp_buf got;
                    wp_buf_init(&got);
                    screen_json(&got, &out);
                    vec_check(strcmp((const char *)got.data, (const char *)clean.data) == 0, NULL,
                              "10.8", "run %d: a screen came with failures, and it differs", run);
                    wp_buf_free(&got);
                }
                fits = e != WP_ERR_NO_MEMORY;
                wp_arena_free(arena);
            }
            vec_check(fits, NULL, "10.8", "run %d, room %ld: still fails with 200 allocations", run,
                      room);
        }
        wp_buf_free(&clean);
        seq_end(&q);
    }
}
#endif

static long replay(const char *path, long *events)
{
    vec_file v;
    vec_open(&v, path);
    long seqs = 0;
    while (vec_next(&v)) {
        const char *op = vec_str(&v, 0);
        if (strcmp(op, "seq") == 0) {
            run_seq(&v, events);
            seqs++;
        } else if (strncmp(op, "bad", 3) == 0 || strncmp(op, "good", 4) == 0) {
            take_arg(&v);
        } else {
            vec_die("%s:%ld: unknown row %s", v.path, v.number, op);
        }
    }
    return seqs;
}

/* A tap on "Change" with a dirty field while the own log is behind (1.12 step 2): the field's edit
   is not made and the tap does nothing more; the app goes on (3.10, 0.7). */
static void test_tapped_behind(void)
{
    static seq q;
    api_start(&q, "settings,2026-12-08,-");
    wp_field_changed(q.core, (wp_field){WP_FIELD_BUDGET, {{0}}, 3}, "120", NULL);
    own_log_behind(&q);
    size_t own = own_len(&q);
    wp_status st = wp_change_folder_tapped(q.core);
    vec_check(st == WP_OK && own_len(&q) == own, NULL, "1.12",
              "a tap on Change with the own log behind: status %d, own log %zu bytes, was %zu",
              (int)st, own_len(&q), own);
    const wp_screen *sc = wp_screen_now(q.core);
    vec_check(sc != NULL, NULL, "10.2", "no screen after the tap with the own log behind");
    seq_end(&q);
}

/* ---- 3.12, 10.9: the edges of the add sheet and the Month view -------------------------------- */

static const wp_add_sheet *sheet_now(wp_core *core)
{
    const wp_screen *s = wp_screen_now(core);
    return s != NULL ? s->add : NULL;
}

static void add_step_typed(wp_core *core, const char *title)
{
    const wp_field step = {WP_FIELD_ADD_STEP, {{0}}, 0};
    wp_field_changed(core, step, title, NULL);
    wp_field_enter(core, step);
}

static void test_add_sheet_edges(void)
{
    static seq q;
    const wp_day day = day_of("2026-12-08");
    const wp_field title = {WP_FIELD_ADD_TITLE, {{0}}, 0};
    const wp_field length = {WP_FIELD_ADD_LENGTH, {{0}}, 0};

    /* 3.12: a start time keeps its part; another part of the day drops it, its own keeps it. */
    api_start(&q, "day,2026-12-08,-");
    wp_core *core = q.core;
    vec_check(wp_open_add(core, &day, 0) == WP_OK && wp_add_set_start(core, 600) == WP_OK, NULL,
              "3.12", "setup: a start time");
    const wp_add_sheet *a = sheet_now(core);
    const int part = a != NULL ? a->part : -1;
    vec_check(a != NULL && a->start == 600 && part >= 0, NULL, "3.12", "the start time is not set");
    vec_check(wp_add_put_on_day(core, day, part) == WP_OK, NULL, "3.12", "put on its own part");
    a = sheet_now(core);
    vec_check(a != NULL && a->start == 600, NULL, "3.12",
              "putting the draft on the part of its start time dropped the start time");
    vec_check(wp_add_put_on_day(core, day, (part + 1) % 4) == WP_OK, NULL, "3.12", "another part");
    a = sheet_now(core);
    vec_check(a != NULL && a->start == -1 && a->part == (part + 1) % 4, NULL, "3.12",
              "another part kept the start time");
    /* A second "Add task" while the sheet is open does nothing (it is open). */
    vec_check(wp_open_add(core, NULL, 0) == WP_OK && (a = sheet_now(core)) != NULL && a->on_day,
              NULL, "3.12", "a second open_add reset the draft");

    /* 3.12: at most 100 draft steps; a title of only spaces adds none. */
    for (int i = 0; i < 101; i++) {
        char t[16];
        snprintf(t, sizeof t, "Step %d", i);
        add_step_typed(core, t);
    }
    add_step_typed(core, "   ");
    a = sheet_now(core);
    vec_check(a != NULL && a->step_count == 100 && a->steps[99].key == 100, NULL, "3.12",
              "101 steps typed: %zu draft steps", a != NULL ? a->step_count : 0);

    /* 3.12: a title of only spaces saves nothing; the sheet stays open. */
    wp_field_changed(core, title, "   ", NULL);
    size_t own = own_len(&q);
    vec_check(wp_add_save(core) == WP_OK && own_len(&q) == own && sheet_now(core) != NULL, NULL,
              "3.12", "Save with a blank title did something");
    /* A length typed and then cleared counts as no length (0.7: the input is empty). */
    wp_field_changed(core, length, "30", NULL);
    wp_field_changed(core, length, "", NULL);
    wp_field_changed(core, title, "Blank length", NULL);
    vec_check(wp_add_save(core) == WP_OK && own_len(&q) > own && sheet_now(core) == NULL, NULL,
              "3.12", "Save with a cleared length did not save");
    seq_end(&q);

    /* 0.1: Save is not shown while the folder cannot be used; the other controls are. */
    api_start(&q, "day,2026-12-08,-");
    core = q.core;
    vec_check(wp_open_add(core, NULL, 0) == WP_OK, NULL, "3.12", "setup: open");
    wp_field_changed(core, title, "Typed", NULL);
    core->store.unavailable = true;
    a = sheet_now(core);
    vec_check(a != NULL && !a->can_save, NULL, "3.12",
              "Save offered while the folder is unavailable");
    own = own_len(&q);
    vec_check(wp_add_set_priority(core, 3) == WP_OK && own_len(&q) == own, NULL, "3.12",
              "a control of the sheet with the folder unavailable");
    seq_end(&q);

    /* 1.12 step 2: Save with the own log behind is not made; the sheet and its title stay. */
    api_start(&q, "day,2026-12-08,-");
    core = q.core;
    vec_check(wp_open_add(core, NULL, 0) == WP_OK, NULL, "3.12", "setup: open");
    wp_field_changed(core, title, "Behind", NULL);
    own_log_behind(&q);
    own = own_len(&q);
    wp_status st = wp_add_save(core);
    vec_check(st == WP_OK && sheet_now(core) != NULL, NULL, "1.12",
              "Save with the own log behind: status %d", (int)st);
    seq_end(&q);

    /* 1.12 step 3: a stamp past the limit refuses the edit; the sheet stays open. */
    api_start(&q, "day,2026-12-08,-");
    core = q.core;
    vec_check(wp_open_add(core, NULL, 0) == WP_OK, NULL, "3.12", "setup: open");
    wp_field_changed(core, title, "Refused", NULL);
    {
        char json[512];
        int n = snprintf(json, sizeof json,
                         "{\"l\":%" PRId64 ",\"c\":%" PRId64
                         ",\"d\":\"00000000000000bb\",\"w\":[[\"" T3 "\",\"title\",\"Far\"]]}",
                         WP_INT_LIMIT - 1, WP_INT_LIMIT - 1);
        uint8_t line[600];
        int m = snprintf((char *)line, sizeof line, "%08" PRIx32 " %s\n",
                         wp_crc32((const uint8_t *)json, (size_t)n), json);
        bool valid = false;
        vec_check(wp_test_apply_line(core, line, (size_t)m, &valid) == WP_OK && valid, NULL, "1.12",
                  "setup: the line at the stamp limit");
    }
    own = own_len(&q);
    st = wp_add_save(core);
    vec_check(st == WP_OK && own_len(&q) == own && sheet_now(core) != NULL, NULL, "1.12",
              "Save past the stamp limit: status %d", (int)st);
    seq_end(&q);

    /* 10.9: in the Month view only a task with a chip or on the To-do list beside it opens; a
       To-do task done before today has left the list (4.1). */
    api_start(&q, "day,2026-12-08,-");
    core = q.core;
    {
        uint8_t line[512];
        size_t n = make_line(line, sizeof line, 1800000000500, "[\"" T3 "\",\"done\",5]");
        bool valid = false;
        vec_check(wp_test_apply_line(core, line, n, &valid) == WP_OK && valid, NULL, "4.1",
                  "setup: T3 done long ago");
    }
    vec_check(wp_show_view(core, WP_VIEW_MONTH) == WP_OK, NULL, "10.9", "setup: month");
    st = wp_open_task(core, id_of(T3));
    vec_check(!core->ui.task_open, NULL, "10.9",
              "a To-do task that left the list opened from the Month view (status %d)", (int)st);
    st = wp_open_task(core, id_of(T1));
    vec_check(st == WP_OK && core->ui.task_open, NULL, "10.9", "a chip's task did not open");
    seq_end(&q);
}

/* ---- 2.7, 3.13: the edges of repeating tasks (docs/PLAN.md D-R-14, D-R-18) --------------------- */

#define RS1 "s00000000000000e1"
#define RS2 "s00000000000000e2"
#define RS3 "s00000000000000e3"
#define RS4 "s00000000000000e4"

/* A line of the other writer, applied to the cache as a read pass does. */
static void rep_apply(seq *q, const char *writes)
{
    static int64_t l = 1800001000000; /* after the stamps of the own edits of a test */
    uint8_t line[2048];
    size_t n = make_line(line, sizeof line, l++, writes);
    bool valid = false;
    vec_check(wp_test_apply_line(q->core, line, n, &valid) == WP_OK && valid, NULL, "2.7",
              "setup: a line of the other writer: %s", writes);
}

/* An id that is none (0.1): a text of another length. */
static wp_id no_id(const char *text)
{
    wp_id id;
    memset(&id, 0, sizeof id);
    snprintf(id.text, sizeof id.text, "%s", text);
    return id;
}

static wp_id occ_of(const char *series, const char *day)
{
    wp_id s = id_of(series), out;
    wp_repeat_occ_id(&s, wp_day_today(atoi(day), atoi(day + 5), atoi(day + 8)), &out);
    return out;
}

/* N1 "Report" on today with three steps, Wake (ticked), Dress and Shoes; N2 on the To-do list with
   the step Draft; the view and task view given. */
static void rep_start(seq *q, const char *ui)
{
    api_device5(q);
    seq_start(q);
    rep_apply(q, "[\"" RS1 "\",\"task\",\"" N1 "\"],[\"" RS1 "\",\"title\",\"Wake\"],[\"" RS1
                 "\",\"pos\",1],[\"" RS1 "\",\"done\",true],[\"" RS2 "\",\"task\",\"" N1
                 "\"],[\"" RS2 "\",\"title\",\"Dress\"],[\"" RS2 "\",\"pos\",2]");
    rep_apply(q,
              "[\"" RS3 "\",\"task\",\"" N1 "\"],[\"" RS3 "\",\"title\",\"Shoes\"],[\"" RS3
              "\",\"pos\",3],[\"" RS4 "\",\"task\",\"" N2 "\"],[\"" RS4 "\",\"title\",\"Draft\"]");
    put_ui(q->core, ui);
    load_items(q);
}

/* rep_start, then N1 made to repeat every day from its task view (the view is then its first
   occurrence's). */
static void rep_series(seq *q, const char *ui)
{
    rep_start(q, "day," DAY4 "," N1);
    vec_check(wp_set_repeat(q->core, id_of(N1), WP_REPEAT_DAY) == WP_OK, NULL, "3.13",
              "setup: Every day");
    put_ui(q->core, ui);
    load_items(q);
}

typedef struct rep_case {
    const char *name;
    const char *ui;
    bool series;
    wp_status (*call)(wp_core *);
} rep_case;

#define FIRST4 occ_of(N1, DAY4)
CALL(r_repeat_plain, wp_set_repeat(core, id_of(N1), WP_REPEAT_WEEKDAY))
CALL(r_repeat_never, wp_set_repeat(core, FIRST4, WP_REPEAT_NEVER))
CALL(r_repeat_week, wp_set_repeat(core, FIRST4, WP_REPEAT_WEEK))
CALL(r_tick_of, wp_tick_step_of(core, FIRST4, id_of(RS2)))
CALL(r_untick_of, wp_untick_step_of(core, FIRST4, id_of(RS1)))
CALL(r_icon_of, wp_set_icon(core, FIRST4, "run"))
CALL(r_prio_of, wp_set_priority(core, FIRST4, 2))
CALL(r_start_of, wp_set_start(core, FIRST4, 500))
CALL(r_part_of, wp_put_on_day(core, FIRST4, day_of(DAY4), 3))
CALL(r_move_of, wp_put_on_day(core, FIRST4, day_of(TOMORROW4), 2))
CALL(r_done_of, wp_tick(core, FIRST4))
CALL(r_icon_plain, wp_set_icon(core, id_of(N1), "run"))
CALL(r_prio_plain, wp_set_priority(core, id_of(N1), 2))
CALL(r_tick_plain, wp_tick_step_of(core, id_of(N1), id_of(RS2)))

static const rep_case rep_cases[] = {
    {"Set the repeat of a task with a ticked step", "day," DAY4 "," N1, false, r_repeat_plain},
    {"Never on an occurrence", "-", true, r_repeat_never},
    {"Every week on an occurrence", "-", true, r_repeat_week},
    {"a step's tick on an occurrence", "-", true, r_tick_of},
    {"a step's un-tick on an occurrence", "-", true, r_untick_of},
    {"the icon from an occurrence", "-", true, r_icon_of},
    {"the priority from an occurrence", "-", true, r_prio_of},
    {"the start time from an occurrence", "-", true, r_start_of},
    {"the part from an occurrence", "-", true, r_part_of},
    {"a step's tick on an occurrence's card of the glance", "settings," DAY4 ",-", true, r_tick_of},
    {"an occurrence moved to tomorrow", "-", true, r_move_of},
    {"an occurrence ticked", "-", true, r_done_of},
    {"the icon of a task", "day," DAY4 "," N1, false, r_icon_plain},
    {"the priority of a task", "day," DAY4 "," N1, false, r_prio_plain},
    {"a step's tick of a task", "day," DAY4 "," N1, false, r_tick_plain},
};

static void rep_setup(seq *q, const rep_case *c)
{
    if (!c->series) {
        rep_start(q, c->ui);
        return;
    }
    char ui[64];
    wp_id first = FIRST4;
    snprintf(ui, sizeof ui, "day," DAY4 ",%s", first.text);
    rep_series(q, strcmp(c->ui, "-") == 0 ? ui : c->ui);
}

/* 0.1: every allocation failing in turn: the call gives WP_OK or WP_NO_MEMORY, and once it goes
   well it wrote what the clean run wrote. */
static void test_repeat_memory(void)
{
    static seq q;
    for (size_t i = 0; i < COUNT(rep_cases); i++) {
        const rep_case *c = &rep_cases[i];
        rep_setup(&q, c);
        const size_t own0 = own_len(&q);
        wp_status st = c->call(q.core);
        const size_t clean = own_len(&q);
        vec_check(st == WP_OK && clean > own0, NULL, "3.13", "%s: status %d, wrote %zu bytes",
                  c->name, (int)st, clean - own0);
        seq_end(&q);
        bool done = false;
        for (long k = 0; k < 4000 && !done; k++) {
            rep_setup(&q, c);
            wp_buf_fail_after(k);
            st = c->call(q.core);
            wp_buf_fail_after(-1);
            vec_check(st == WP_OK || st == WP_NO_MEMORY, NULL, "0.1",
                      "%s, allocation %ld failing: status %d", c->name, k, (int)st);
            if (st == WP_OK) {
                vec_check(own_len(&q) == clean, NULL, "0.1",
                          "%s, allocation %ld failing, then went well: own log %zu, want %zu",
                          c->name, k, own_len(&q), clean);
                done = true;
            }
            seq_end(&q);
        }
        vec_check(done, NULL, "0.1", "%s: still failing after 4000 allocations", c->name);
    }
}

/* 1.9: with the cache unreadable each control ends the action (the cache is rebuilt, nothing is
   written), whether the snapshot was read before or not. */
static void test_repeat_cache_read(void)
{
    static seq q;
    for (int loaded = 0; loaded < 3; loaded++) {
        for (size_t i = 0; i < COUNT(rep_cases); i++) {
            const rep_case *c = &rep_cases[i];
            rep_setup(&q, c);
            const size_t own0 = own_len(&q);
            if (loaded)
                spoil_loaded(&q);
            else
                spoil_cache(q.core);
            /* 2: and the cache cannot be deleted: the app ends (1.9). */
            q.dev.fail_delete_cache = loaded == 2;
            wp_status st = c->call(q.core);
            if (loaded == 2)
                vec_check(st == WP_EXIT_NO_LOCAL_DATA &&
                              q.core->store.exit == WP_EXIT_NO_LOCAL_DATA && own_len(&q) == own0,
                          NULL, "1.9", "%s with the cache unreadable and undeletable: status %d",
                          c->name, (int)st);
            else
                vec_check(
                    st == WP_OK && q.core->store.exit == WP_OK && own_len(&q) == own0, NULL, "1.9",
                    "%s with the cache unreadable (%s): status %d, own log %zu, was %zu", c->name,
                    loaded ? "loaded before" : "not loaded", (int)st, own_len(&q), own0);
            seq_end(&q);
        }
    }
}

/* 1.9 at the read of the running card: a step's tick of a task neither shown nor on the glance
   reads the own run (10.8), and the cache cannot be read. */
static void test_repeat_run_read(void)
{
    static seq q;
    rep_start(&q, "settings," DAY4 ",-");
    const size_t own0 = own_len(&q);
    spoil_loaded(&q);
    wp_status st = wp_tick_step_of(q.core, id_of(N2), id_of(RS4));
    vec_check(st == WP_OK && q.core->store.exit == WP_OK && own_len(&q) == own0, NULL, "1.9",
              "the tick of a step not shown with the cache unreadable: status %d", (int)st);
    seq_end(&q);
    /* And SQLite running out of memory there, each of its allocations in turn. */
    long clean = 0, failed = 0;
    for (long k = 0; k < 4000 && clean < 3; k++) {
        rep_start(&q, "settings," DAY4 ",-");
        sq_fail_after(k);
        st = wp_tick_step_of(q.core, id_of(N2), id_of(RS4));
        const bool fired = sq_countdown < 0;
        sq_fail_after(-1);
        vec_check(st == WP_OK || st == WP_NO_MEMORY, NULL, "0.1",
                  "the tick of a step not shown, SQLite's allocation %ld failing: status %d", k,
                  (int)st);
        failed += st == WP_NO_MEMORY;
        clean = fired ? 0 : clean + 1;
        seq_end(&q);
    }
    vec_check(clean == 3 && failed > 0, NULL, "0.1",
              "the tick of a step not shown under SQLite's failures: %ld failed", failed);
}

/* 0.1: the screen with a series in the window, every allocation failing in turn. */
static void test_repeat_screen_memory(void)
{
    static seq q;
    bool done = false;
    for (long k = 0; k < 4000 && !done; k++) {
        rep_series(&q, "todo," DAY4 ",-");
        wp_buf_fail_after(k);
        const wp_screen *sc = wp_screen_now(q.core);
        wp_buf_fail_after(-1);
        done = sc != NULL;
        seq_end(&q);
    }
    vec_check(done, NULL, "0.1", "the screen with a series still failing after 4000 allocations");
}

static void test_repeat_edges(void)
{
    static seq q;
    /* 0.1: arguments outside the API's values. */
    rep_start(&q, "day," DAY4 "," N1);
    wp_core *core = q.core;
    size_t own = own_len(&q);
    vec_check(wp_set_repeat(core, no_id("x"), WP_REPEAT_DAY) == WP_INVALID_ARGUMENT &&
                  wp_set_repeat(core, id_of(N1), (wp_repeat)9) == WP_INVALID_ARGUMENT &&
                  wp_tick_step_of(core, no_id("x"), id_of(RS2)) == WP_INVALID_ARGUMENT &&
                  wp_tick_step_of(core, id_of(N1), no_id("y")) == WP_INVALID_ARGUMENT &&
                  wp_untick_step_of(core, no_id("x"), id_of(RS1)) == WP_INVALID_ARGUMENT &&
                  wp_untick_step_of(core, id_of(N1), no_id("y")) == WP_INVALID_ARGUMENT &&
                  own_len(&q) == own,
              NULL, "0.1", "a repeat or step control with an argument that is none");
    /* 3.8: a step that is not there, and a step of another task, have no tick control on N1. */
    vec_check(wp_tick_step_of(core, id_of(N1), id_of("s00000000000000ee")) == WP_OK &&
                  wp_tick_step_of(core, id_of(N1), id_of("s0000000000000f0b")) == WP_OK &&
                  own_len(&q) == own,
              NULL, "3.8", "the tick of a step not shown on the task's view was made");
    /* 3.13: on a task of the To-do list there is no repeat control. */
    put_ui(core, "todo," DAY4 "," N2);
    vec_check(wp_set_repeat(core, id_of(N2), WP_REPEAT_DAY) == WP_OK && own_len(&q) == own, NULL,
              "3.13", "Set the repeat of a To-do task wrote");
    /* After the app has ended, nothing. */
    seq_end(&q);

    /* D-R-16: an occurrence whose own place is null (a line from elsewhere) is on the To-do list;
       its task view has the repeat control, which sets the series' rule. */
    rep_series(&q, "todo," DAY4 ",-");
    core = q.core;
    const wp_id second = occ_of(N1, TOMORROW4);
    {
        char w[256];
        snprintf(w, sizeof w,
                 "[\"%s\",\"occ\",{\"task\":\"" N1 "\",\"day\":\"" TOMORROW4
                 "\"}],[\"%s\",\"place\",null]",
                 second.text, second.text);
        rep_apply(&q, w);
    }
    vec_check(wp_open_task(core, second) == WP_OK && core->ui.task_open, NULL, "2.7",
              "the task view of an occurrence on the To-do list did not open");
    const wp_screen *sc = wp_screen_now(core);
    vec_check(sc != NULL && sc->task_has_repeat_control && sc->task_repeat == WP_REPEAT_DAY, NULL,
              "3.13", "the repeat control of an occurrence on the To-do list");
    own = own_len(&q);
    vec_check(wp_set_repeat(core, second, WP_REPEAT_WEEK) == WP_OK && own_len(&q) > own, NULL,
              "3.13", "the repeat control of an occurrence on the To-do list wrote nothing");
    /* 12.2: the export has the occurrences the cache has an entry for, not those of the days
       shown that have none. */
    /* 4.5: the next step of an occurrence is its first unticked one, Dress before Shoes. */
    sc = wp_screen_now(core);
    vec_check(sc != NULL, NULL, "4.5", "no screen with the suggestions");
    put_ui(core, "day,2027-01-22,-"); /* a rule day of Every week */
    load_items(&q);
    size_t len = 0;
    const char *text = wp_export_text(core, &len);
    const wp_id third = occ_of(N1, "2027-01-22");
    const wp_id first = FIRST4;
    bool has_first = false, has_third = false;
    for (size_t k = 0; text != NULL && k + 17 <= len; k++) {
        has_first = has_first || memcmp(text + k, first.text, 17) == 0;
        has_third = has_third || memcmp(text + k, third.text, 17) == 0;
    }
    vec_check(text != NULL && has_first && !has_third, NULL, "12.2",
              "the export and the occurrences with no entry");
    seq_end(&q);

    /* 3.6, 3.7: the part of an occurrence that follows its series is the series'; the start time
       set from it goes when the part changes to another. */
    {
        char ui[64];
        const wp_id series = FIRST4;
        snprintf(ui, sizeof ui, "day," DAY4 ",%s", series.text);
        rep_series(&q, ui);
    }
    core = q.core;
    vec_check(wp_put_on_day(core, FIRST4, day_of(DAY4), 1) == WP_OK &&
                  wp_set_start(core, FIRST4, 500) == WP_OK &&
                  wp_put_on_day(core, FIRST4, day_of(DAY4), 3) == WP_OK,
              NULL, "3.6", "setup: the same part, a start, then another part");
    load_items(&q);
    {
        const size_t s = wp_items_task(&core->items, (const uint8_t *)N1, 17);
        vec_check(s != SIZE_MAX && core->items.tasks[s].place.part == 3 &&
                      core->items.tasks[s].place.start == -1,
                  NULL, "3.6", "the series' part and start after a part of the occurrence");
    }
    /* 7.5: Undo of the length from an occurrence's card is the series' slot. */
    {
        const wp_field f = {WP_FIELD_LENGTH, {{0}}, 0};
        vec_check(wp_field_changed(core, f, "45", NULL) == WP_OK &&
                      wp_field_enter(core, f) == WP_OK,
                  NULL, "3.3", "setup: the length from an occurrence");
        own = own_len(&q);
        const wp_id series = id_of(N1);
        const wp_undo_slot *slot = wp_undo_find(&core->undo, &series, WP_UNDO_LENGTH);
        vec_check(slot != NULL && wp_undo(core, FIRST4, WP_UNDO_LENGTH, slot->stamp) == WP_OK &&
                      own_len(&q) > own,
                  NULL, "7.5", "Undo of the length from an occurrence's card");
    }
    seq_end(&q);
    rep_start(&q, "day," DAY4 "," N1);
    core = q.core;
    {
        const wp_field f = {WP_FIELD_LENGTH, {{0}}, 0};
        vec_check(wp_field_changed(core, f, "45", NULL) == WP_OK &&
                      wp_field_enter(core, f) == WP_OK,
                  NULL, "3.3", "setup: the length of a task");
        own = own_len(&q);
        vec_check(undo_slot(core, N1, WP_UNDO_LENGTH) == WP_OK && own_len(&q) > own, NULL, "7.5",
                  "Undo of the length of a task");
    }
    seq_end(&q);

    /* 2.7: the series stops being one (its place null, written elsewhere): its occurrence is no
       task of a view, and no control acts on it. */
    rep_series(&q, "day," DAY4 ",-");
    core = q.core;
    rep_apply(&q, "[\"" N1 "\",\"place\",null]");
    own = own_len(&q);
    vec_check(wp_tick_step_of(core, FIRST4, id_of(RS2)) == WP_OK &&
                  wp_set_repeat(core, FIRST4, WP_REPEAT_DAY) == WP_OK && own_len(&q) == own,
              NULL, "2.7", "a control acted on an occurrence of a task that is no series");
    seq_end(&q);
}

int main(int argc, char **argv)
{
    sq_install(); /* SQLite's allocator can fail (test_m5_out_of_memory), its small allocations too */
    sqlite3_config(SQLITE_CONFIG_LOOKASIDE, 0, 0);
    cache_dir = argc > 2 ? argv[2] : argv[1];
    long events = 0;
    long seqs = replay(vec_path(argc, argv, "api_ui.tsv"), &events);
    vec_check(seqs > 1200 && events > 7000 && args.icon_count > 0 && args.day_count > 0 &&
                  args.start_count > 0,
              NULL, "0.1", "%ld sequences, %ld events", seqs, events);
#ifdef WP_HAS_M4_CONTROLS
    m4_file = true;
    long events4 = 0;
    long seqs4 = replay(vec_path(argc, argv, "api_ui4.tsv"), &events4);
    m4_file = false;
    vec_check(seqs4 > 150 && events4 > 1500, NULL, "5.6", "%ld M4 sequences, %ld events", seqs4,
              events4);
    /* 4.5, 3.11: the suggested tasks, their controls and the page. */
    m4_file = sug_file = true;
    long events_sug = 0;
    long seqs_sug = replay(vec_path(argc, argv, "api_ui_sug.tsv"), &events_sug);
    m4_file = sug_file = false;
    vec_check(seqs_sug >= 160 && events_sug > 2500, NULL, "4.5",
              "%ld suggestion sequences, %ld events", seqs_sug, events_sug);
    /* 10.9, 3.12: the Month view and the add sheet, their controls and their inputs. */
    m4_file = ma_file = true;
    long events_ma = 0;
    long seqs_ma = replay(vec_path(argc, argv, "api_ui_ma.tsv"), &events_ma);
    m4_file = ma_file = false;
    vec_check(seqs_ma >= 220 && events_ma > 5000, NULL, "10.9",
              "%ld Month view and add sheet sequences, %ld events", seqs_ma, events_ma);
#endif
    test_invalid_arguments();
    test_after_exit();
    test_change_folder_view();
    test_screen_not_an_action();
    test_out_of_memory();
    test_time_of_day_held();
    test_typed_offers();
    test_typed_cache_interrupted();
#ifdef WP_HAS_M4_CONTROLS
    test_m4_out_of_memory();
#endif
    test_cache_read_fails_twice();
    test_non_json_value();
#ifdef WP_HAS_M4_CONTROLS
    test_e4_notes();
    test_e4_drops();
    test_e4_cache_read();
    test_e4_suggestions();
    test_e4_suggestions_memory();
    test_e4_screen_cache();
    test_device_name_api();
    test_e4_running_note();
    test_e4_refresh_cache();
    test_tapped_behind();
    test_e4_no_cache_in_the_frame();
    test_e4_commit_then_exit();
    test_m5_question();
    test_m5_run_on_a_string();
    test_m5_out_of_memory();
    test_m5_cache_read();
    test_m5_question_unavailable();
    test_m5_cache_interrupted();
    test_m5_rebuild_interrupted();
    test_m5_snooze_read_later();
    test_m5_edit_in_the_rebuild();
    test_m5_change_folder_without_cache();
    test_e5_glance_cache();
    test_e5_screen_second_load();
    test_e5_run_not_ended();
    test_e5_screen_memory();
#endif
    test_empty_id();
    test_screen_out_of_memory();
    test_add_sheet_edges();
    test_repeat_edges();
    test_repeat_run_read();
    test_repeat_screen_memory();
    test_repeat_cache_read();
    test_repeat_memory();
    test_session();
    return vec_done("api_ui");
}
