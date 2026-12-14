// covers: 0.1, 0.7, 10.1, 7.4, 9.1
/* Checks of WO-3.11 (core/src/ui.h, api_fields.c, core.h, api_store.c, test_entries.c) on the C
   fakes of H11, with harness/vectors ui.tsv from reference/fields.py and reference/storage.py App.
   The core is the real one (wp_open); the state of the screen is read from `struct wp_core`
   (core.h), the dirty contents through fields.h, the own log from the fake folder.  A row is
     seq N LINES OWN NOW0 UI              a device, its other writer's log (LINES, hex joined by ';'),
                                          the own log before the start (hex), the clock, and the view,
                                          day and task view the core is put in ("view,day,task")
     chg FIELD CONTENT BEFORE NOW FORCE   wp_field_changed (CONTENT, BEFORE hex as the shell passes
                                          them, "~" for NULL), the clock NOW, the 8 bytes of random
                                          FORCE; then DELTA DRAWS DIRTY FERR UNAV TASK
     ent FIELD NOW FORCE                  wp_field_enter; then the same six columns
     pass NOW | thirty NOW                wp_folder_changed | wp_thirty_seconds_passed; then the same
     deliver HEX                          another writer's log gets this line
     behind HEX                           the own log gets this line behind the app's back
     failappend | failflush               the next append | flush of the folder fails
     cachefail GOOD FAILING               wp_test_fail_cache
     unavail 0|1                          the folder is there (1) or not (0)
     ferr                                 "Cannot use this folder" is shown (3.10)
     end
     open NOW OFFSET TODAY                wp_open on a device with that clock and offset: the Day view
                                          on TODAY, nothing open (10.1)
   DELTA the bytes the own log gained in the event (hex), DRAWS the calls of random.bytes, DIRTY every
   dirty field "kind:item:index:contenthex" joined by ';' (sorted), FERR and UNAV store->folder_error
   and store->unavailable, TASK the open task view or "-".  Every event also returns WP_OK.
   Then the direct checks: WP_INVALID_ARGUMENT for every bad field and a NULL content with nothing
   done (not even the refresh), every allocation failing in turn on each entry point and on wp_open
   and wp_test_clone (an edit is made with its field clean, or not made with the field as it was;
   no leak), and the copy of wp_test_clone.  The same with SQLite's allocator failing in turn (sqfail.h):
   step 6 of 1.12 then runs out of memory with the line in the log, and the field is clean (D-M3-5).
   WO-4.05 (WP_HAS_UNDO_SLOTS, set by CMake once core.h shows the slots): a local date change between
   two calls empties the undo slots and moves "today", and the view's day stays (7.4, 9.1); the copy
   of wp_test_clone has the slots and today.
   WO-4.09 (WP_HAS_M4_CONTROLS, set by CMake once ui.c or api_ui.c has the panel): rows of ui4.tsv,
     panel LINES NOW0 VIEW DAY NOW BEFORE AFTER
   from the reference App (reference/views.py refresh): a core started at NOW0 on the other writer's
   log LINES, put in VIEW and DAY, the panel open (BEFORE 1) or not, the clock at NOW; after any
   entry point that refreshes (wp_time_passed here) the panel is open exactly when AFTER says (5.3:
   it closes when the view is not the Day view or no task is offered on its day, 9.1: a day now in
   the past has no offers), the view and day have not changed, and nothing was written.  Design
   views (docs/PLAN.md D-V-1, D-V-3): BEFORE "PANEL_DAY,3" is three days shown with the panel of
   PANEL_DAY open, which also closes when its day is not one of the days shown.
   ui_test VECTOR_DIR [CACHE_DIR] */
#include <inttypes.h>

#include "buf.h"
#include "sqfail.h"
#include "core.h"
#include "crc32.h"
#include "fakes.h"
#include "fields.h"
#include "vec.h"
#include "waypoint.h"
#include "waypoint_test.h"

#define ROOT "/private/logs"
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
    snprintf(path, sizeof path, "%s/ui_test-%ld.sqlite", cache_dir, cache_serial++);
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

static void seq_start(seq *q)
{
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
    if (force) {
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

/* 10.1: wp_open puts the Day view on today and nothing open. */
static void open_row(const vec_file *v)
{
    static seq q;
    seq_open(&q, "-", "-", vec_int(v, 1));
    q.dev.utc_offset_min = (int)vec_int(v, 2);
    seq_start(&q);
    char day[11];
    wp_day_format(q.core->ui.day, day);
    vec_check(strcmp(day, vec_str(v, 3)) == 0, v, "10.1", "wp_open shows the day %s, want %s", day,
              vec_str(v, 3));
    vec_check(q.core->ui.view == WP_VIEW_DAY && !q.core->ui.task_open && !q.core->ui.panel &&
                  !q.core->ui.note_open,
              v, "10.1", "wp_open does not open the Day view with nothing open");
    char *d = dump(&q.core->fields);
    vec_check(strcmp(d, "-") == 0, v, "0.7", "a fresh core has dirty fields: %s", d);
    free(d);
    vec_check(!q.core->store.folder_error && q.core->items.task_count == 0, v, "3.10",
              "a fresh core starts with a folder error or a snapshot");
    seq_end(&q);
}

/* ---- Direct checks: a small state ------------------------------------------------------------ */

#define T1 "t0000000000000001"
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

/* A device whose other writer's log holds the task T1 on 2026-12-08 with two steps; a core on it. */
static void direct_start(seq *q, const char *view_day_task)
{
    memset(q, 0, sizeof *q);
    char path[4096];
    snprintf(path, sizeof path, "%s/ui_test-d%ld.sqlite", cache_dir, cache_serial++);
    wp_fake_init(&q->dev, path, 1);
    q->dev.now_ms = 1800000000000;
    wp_fake_put(&q->dev, WP_KEY_INSTALL_ID, (const uint8_t *)INSTALL, 16);
    wp_fake_folder *d = wp_fake_mkdir(&q->dev, ROOT);
    uint8_t buf[4096];
    size_t len = 0;
    char w[1024];
    snprintf(w, sizeof w,
             "[\"%s\",\"title\",\"Task\"],[\"%s\",\"len\",30],"
             "[\"%s\",\"place\",{\"day\":\"2026-12-08\",\"part\":1,\"start\":null,\"at\":5}]",
             T1, T1, T1);
    len += make_line(buf + len, sizeof buf - len, 10, w);
    snprintf(w, sizeof w,
             "[\"%s\",\"task\",\"%s\"],[\"%s\",\"title\",\"a\"],[\"%s\",\"pos\",1],"
             "[\"%s\",\"task\",\"%s\"],[\"%s\",\"title\",\"b\"],[\"%s\",\"pos\",2]",
             S1, T1, S1, S1, S2, T1, S2, S2);
    len += make_line(buf + len, sizeof buf - len, 11, w);
    wp_fake_deliver(d, OTHER_LOG, buf, len);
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

/* A field; `item` is copied up to the 18 bytes of a wp_id (a longer text leaves no NUL). */
static wp_field mk(wp_field_kind kind, const char *item, int index)
{
    wp_field f;
    memset(&f, 0, sizeof f);
    f.kind = kind;
    f.index = index;
    for (size_t i = 0; item && item[i] && i < sizeof f.item.text; i++)
        f.item.text[i] = item[i];
    return f;
}

/* WP_INVALID_ARGUMENT: every bad field and a NULL content, nothing done: no call of the host, the
   own log, the dirty fields, folder_error and the view state as they were, and no refresh (the
   task view of a task that is gone from the cache stays open). */
static void test_invalid_arguments(void)
{
    static seq q;
    direct_start(&q, "day,2026-12-08," T1);
    wp_core *core = q.core;
    /* A dirty title, then the task disappears from the cache without a refresh. */
    vec_check(wp_field_changed(core, mk(WP_FIELD_TITLE, NULL, 0), "Changed", NULL) == WP_OK, NULL,
              "0.7", "setup: input in the title");
    uint8_t line[512];
    size_t n = make_line(line, sizeof line, 1800000000500, "[\"" T1 "\",\"deleted\",true]");
    bool valid = false;
    vec_check(wp_test_apply_line(core, line, n, &valid) == WP_OK && valid, NULL, "2.6",
              "setup: the task is deleted");
    core->store.folder_error = true;
    char *before_dirty = dump(&core->fields);
    size_t before_len = own_len(&q);
    unsigned long before_calls = all_calls(&q.dev);

    char big[18];
    memset(big, 'x', sizeof big); /* no NUL: not an id */
    wp_field bad[32];
    size_t nb = 0;
    bad[nb++] = mk((wp_field_kind)-1, NULL, 0);
    bad[nb++] = mk((wp_field_kind)12, NULL, 0); /* one past WP_FIELD_TYPED_MINUTES */
    bad[nb++] = mk((wp_field_kind)99, NULL, 0);
    bad[nb++] = mk(WP_FIELD_BUDGET, NULL, -1);
    bad[nb++] = mk(WP_FIELD_BUDGET, NULL, 7);
    bad[nb++] = mk(WP_FIELD_BUDGET, NULL, 1000000);
    bad[nb++] = mk(WP_FIELD_CREATE_TASK, NULL, -1);
    bad[nb++] = mk(WP_FIELD_CREATE_TASK, NULL, 56); /* WP_DAYS_MAX * WP_PART_COUNT (D-V-4) */
    bad[nb++] = mk(WP_FIELD_CREATE_TASK, NULL, 1000000);
    bad[nb++] = mk(WP_FIELD_STEP_TITLE, NULL, 0);                /* all zero is not a step id */
    bad[nb++] = mk(WP_FIELD_STEP_TITLE, T1, 0);                  /* a task id */
    bad[nb++] = mk(WP_FIELD_STEP_TITLE, "s000000000000001", 0);  /* 15 digits */
    bad[nb++] = mk(WP_FIELD_STEP_TITLE, "s00000000000000A1", 0); /* upper case */
    bad[nb++] = mk(WP_FIELD_STEP_TITLE, "s00000000000000g1", 0); /* not hex */
    bad[nb++] = mk(WP_FIELD_STEP_TITLE, "x0000000000000001", 0); /* not a kind letter */
    bad[nb++] = mk(WP_FIELD_TITLE, S1, 0);                       /* a step id for a task field */
    bad[nb++] = mk(WP_FIELD_TITLE, "t0000000000000A01", 0);
    bad[nb++] = mk(WP_FIELD_TITLE, "t000000000000001", 0);
    bad[nb++] = mk(WP_FIELD_LENGTH, S1, 0);
    bad[nb++] = mk(WP_FIELD_LENGTH, "T0000000000000001", 0);
    bad[nb++] = mk(WP_FIELD_CREATE_STEP, S1, 0);
    bad[nb++] = mk(WP_FIELD_CREATE_STEP, "t00000000000000001", 0); /* 17 digits: no NUL */
    bad[nb] = mk(WP_FIELD_TITLE, NULL, 0);                         /* no NUL in the id */
    memcpy(bad[nb].item.text, big, sizeof bad[nb].item.text);
    nb++;
    bad[nb] = mk(WP_FIELD_CREATE_STEP, NULL, 0);
    memcpy(bad[nb].item.text, "t0000000000000001", 17);
    bad[nb].item.text[17] = 'x';
    nb++;
    bad[nb] = mk(WP_FIELD_STEP_TITLE, NULL, 0);
    memcpy(bad[nb].item.text, "s0000000000000001", 17);
    bad[nb].item.text[17] = 'x';
    nb++;
    for (size_t i = 0; i < nb; i++) {
        wp_status a = wp_field_changed(core, bad[i], "x", NULL);
        wp_status b = wp_field_changed(core, bad[i], "x", "y");
        wp_status c = wp_field_enter(core, bad[i]);
        vec_check(a == WP_INVALID_ARGUMENT && b == WP_INVALID_ARGUMENT && c == WP_INVALID_ARGUMENT,
                  NULL, "0.7", "bad field %zu: statuses %d %d %d", i, (int)a, (int)b, (int)c);
    }
    /* A NULL content, with a good field of every kind. */
    for (int k = 0; k < 12; k++) {
        wp_field f = mk((wp_field_kind)k, k == WP_FIELD_STEP_TITLE ? S1 : NULL, k == 3 ? 2 : 1);
        vec_check(wp_field_changed(core, f, NULL, NULL) == WP_INVALID_ARGUMENT, NULL, "0.7",
                  "a NULL content in a %s field", kind_name[k]);
    }
    char *after_dirty = dump(&core->fields);
    vec_check(strcmp(before_dirty, after_dirty) == 0, NULL, "0.7",
              "an invalid call changed the dirty fields: %s, was %s", after_dirty, before_dirty);
    vec_check(own_len(&q) == before_len, NULL, "0.7", "an invalid call committed a field");
    vec_check(all_calls(&q.dev) == before_calls, NULL, "0.7",
              "an invalid call called the host (%lu calls, was %lu)", all_calls(&q.dev),
              before_calls);
    vec_check(core->store.folder_error, NULL, "3.10", "an invalid call ended the folder error");
    vec_check(core->ui.task_open, NULL, "10.7",
              "an invalid call refreshed: the task view of a deleted task closed");
    free(after_dirty);
    /* A good call does refresh: the task view closes and its dirty title goes; nothing is
       committed for a task that is gone (the commit comes after the refresh). */
    vec_check(wp_field_enter(core, mk(WP_FIELD_CREATE_TODO, NULL, 0)) == WP_OK, NULL, "10.7",
              "a good call after the invalid ones");
    vec_check(!core->ui.task_open, NULL, "10.7", "the task view of a deleted task is still open");
    after_dirty = dump(&core->fields);
    vec_check(strcmp(after_dirty, "-") == 0 && own_len(&q) == before_len, NULL, "0.7",
              "the dirty title of the closed task view: %s (own log %zu, was %zu)", after_dirty,
              own_len(&q), before_len);
    free(after_dirty);
    free(before_dirty);

    /* Kinds that look at no item or index take any: a field named with garbage is valid, and a
       field that is not shown (6.5 in M3) is not made dirty. */
    wp_field loose = mk(WP_FIELD_BUDGET, "garbage", 3);
    memset(loose.item.text, 'q', sizeof loose.item.text);
    vec_check(wp_field_changed(core, loose, "5", NULL) == WP_OK, NULL, "0.7",
              "a budget field with an item it does not use is not valid");
    wp_field minutes = mk(WP_FIELD_MINUTES_SPENT, NULL, 0);
    memset(minutes.item.text, 'z', sizeof minutes.item.text);
    minutes.index = -7;
    vec_check(wp_field_changed(core, minutes, "5", NULL) == WP_OK &&
                  wp_field_enter(core, minutes) == WP_OK,
              NULL, "0.7", "a minutes_spent field with item and index set is not valid");
    char *d = dump(&core->fields);
    vec_check(strcmp(d, "-") == 0, NULL, "6.5",
              "the field of 6.5 is dirty without its question: %s", d);
    free(d);
    seq_end(&q);
}

/* ---- Every allocation failing in turn --------------------------------------------------------- */

typedef struct sweep_case {
    const char *name;
    const char *ui;
    wp_field field;
    const char *typed; /* made dirty first (NULL: nothing is) */
    bool enter;        /* the action: Enter in `field` ... */
    wp_field field2;   /* ... or input `text2` in `field2` */
    const char *text2;
    bool edits;      /* the clean run makes an edit */
    bool cache_fail; /* the next cache transaction fails: step 6 of 1.12, then 1.9's rebuild */
} sweep_case;

static void force_id(seq *q, uint8_t tag)
{
    uint8_t id[8] = {0, 0, 0, 0, 0, 0, 0x77, tag};
    clear_forced(&q->dev);
    wp_fake_force(&q->dev, id, sizeof id);
}

static wp_status act(seq *q, const sweep_case *c)
{
    force_id(q, 0x42);
    if (c->cache_fail)
        wp_test_fail_cache(q->core, 0, 1);
    if (c->enter)
        return wp_field_enter(q->core, c->field);
    return wp_field_changed(q->core, c->field2, c->text2, NULL);
}

/* Every allocation failing in turn, the core's (wp_buf) or SQLite's. */
static void test_sweep_case(const sweep_case *c, bool in_sqlite)
{
    static seq q;
    /* The clean run: what the action does with memory. */
    direct_start(&q, c->ui);
    if (c->typed)
        vec_check(wp_field_changed(q.core, c->field, c->typed, NULL) == WP_OK, NULL, "0.7",
                  "%s: setup input", c->name);
    char *dirty_before = dump(&q.core->fields);
    size_t len0 = own_len(&q);
    wp_status st = act(&q, c);
    vec_check(st == WP_OK, NULL, "0.7", "%s: the clean run gave %d", c->name, (int)st);
    char *want_tail = own_tail_hex(&q, len0);
    char *dirty_after = dump(&q.core->fields);
    vec_check((strcmp(want_tail, "-") != 0) == c->edits, NULL, "0.7",
              "%s: the clean run %s an edit", c->name, c->edits ? "made no" : "made");
    seq_end(&q);

    bool done = false;
    for (long k = 0; k < 3000 && !done; k++) {
        direct_start(&q, c->ui);
        if (c->typed)
            wp_field_changed(q.core, c->field, c->typed, NULL);
        if (in_sqlite)
            sq_fail_after(k);
        else
            wp_buf_fail_after(k);
        st = act(&q, c);
        sq_fail_after(-1);
        wp_buf_fail_after(-1);
        bool grown = own_len(&q) > len0;
        char *tail = own_tail_hex(&q, len0);
        char *dirty = dump(&q.core->fields);
        vec_check(st == WP_OK || st == WP_NO_MEMORY, NULL, "0.7",
                  "%s: allocation %ld failing: status %d", c->name, k, (int)st);
        if (st == WP_OK) {
            vec_check(strcmp(tail, want_tail) == 0 && strcmp(dirty, dirty_after) == 0, NULL, "0.7",
                      "%s: allocation %ld failing but the call went well: own log %s dirty %s",
                      c->name, k, tail, dirty);
            done = true;
        } else if (grown) {
            /* 0.7, waypoint.h WP_NO_MEMORY: an edit made stays made, and its field is clean (an
               input after the commit may or may not have been applied). */
            vec_check(strcmp(tail, want_tail) == 0, NULL, "0.7",
                      "%s: allocation %ld failing: the own log gained %s, want %s", c->name, k,
                      tail, want_tail);
            vec_check(strcmp(dirty, dirty_after) == 0 || strcmp(dirty, "-") == 0, NULL, "0.7",
                      "%s: allocation %ld failing after the edit: dirty %s, want %s or none",
                      c->name, k, dirty, dirty_after);
            /* D-M3-5: the field that was committed is clean, whichever step ran out of memory
               (SQLite: step 6, the line is in the log and not yet applied). */
            vec_check(
                wp_fields_dirty(&q.core->fields, c->field) == NULL, NULL, "0.7",
                "%s: %s allocation %ld failing after the edit: the committed field is still dirty",
                c->name, in_sqlite ? "SQLite" : "core", k);
        } else {
            /* Not made: nothing changed (what was dirty is, with its content). */
            vec_check(strcmp(dirty, dirty_before) == 0, NULL, "0.7",
                      "%s: allocation %ld failing, no edit: dirty %s, was %s", c->name, k, dirty,
                      dirty_before);
        }
        /* The core stays usable, and the line an edit left unapplied is applied by a read pass. */
        if (st == WP_NO_MEMORY) {
            wp_test_fail_cache(q.core, 0, 0); /* a fault a failed rebuild left over */
            wp_status r = wp_folder_changed(q.core);
            vec_check(r == WP_OK, NULL, "1.12", "%s: the read pass after allocation %ld: %d",
                      c->name, k, (int)r);
        }
        free(tail);
        free(dirty);
        seq_end(&q);
    }
    vec_check(done, NULL, "0.7", "%s still fails with 3000 allocations allowed", c->name);
    free(dirty_before);
    free(dirty_after);
    free(want_tail);
}

static void test_out_of_memory(void)
{
    const char *day_task = "day,2026-12-08," T1;
    const char *day = "day,2026-12-08,-";
    const char *todo = "todo,2026-12-08,-";
    const char *settings = "settings,2026-12-08,-";
    /* name, ui, field, typed, enter, field2, text2, edits, cache_fail */
#define CASE(name, ui, field, typed, enter, field2, text2, edits, cache_fail)                      \
    {                                                                                              \
        name, ui, field, typed, enter, field2, text2, edits, cache_fail                            \
    }
    const wp_field none = {0};
    sweep_case cases[] = {
        CASE("enter in the title", day_task, mk(WP_FIELD_TITLE, NULL, 0), "New title", true, none,
             NULL, true, false),
        CASE("enter in the length", day_task, mk(WP_FIELD_LENGTH, NULL, 0), "45", true, none, NULL,
             true, false),
        CASE("enter in a step title", day_task, mk(WP_FIELD_STEP_TITLE, S1, 0), "Renamed", true,
             none, NULL, true, false),
        CASE("enter in a budget", settings, mk(WP_FIELD_BUDGET, NULL, 3), "120", true, none, NULL,
             true, false),
        CASE("enter in a create-task input", day, mk(WP_FIELD_CREATE_TASK, NULL, 2), "Fresh", true,
             none, NULL, true, false),
        CASE("enter in the To-do input", todo, mk(WP_FIELD_CREATE_TODO, NULL, 0), "Fresh", true,
             none, NULL, true, false),
        CASE("enter in the step input", day_task, mk(WP_FIELD_CREATE_STEP, NULL, 0), "Next", true,
             none, NULL, true, false),
        CASE("enter, not dirty", day_task, mk(WP_FIELD_TITLE, NULL, 0), NULL, true, none, NULL,
             false, false),
        CASE("input commits the title", day_task, mk(WP_FIELD_TITLE, NULL, 0), "New title", false,
             mk(WP_FIELD_CREATE_STEP, NULL, 0), "z", true, false),
        CASE("input commits a budget", settings, mk(WP_FIELD_BUDGET, NULL, 1), "90", false,
             mk(WP_FIELD_BUDGET, NULL, 4), "11", true, false),
        CASE("input in a clean field", todo, mk(WP_FIELD_CREATE_TODO, NULL, 0), NULL, false,
             mk(WP_FIELD_CREATE_TODO, NULL, 0), "abc", false, false),
        CASE("input in a dirty field", todo, mk(WP_FIELD_CREATE_TODO, NULL, 0), "abc", false,
             mk(WP_FIELD_CREATE_TODO, NULL, 0), "abcd", false, false),
        CASE("input in a number field", day_task, mk(WP_FIELD_LENGTH, NULL, 0), NULL, false,
             mk(WP_FIELD_LENGTH, NULL, 0), "4x5", false, false),
        /* 1.9: the cache fails at step 6; the rebuild runs after the edit (and may run out of
           memory): the edit stays made and its field is clean. */
        CASE("enter in the title, the cache fails", day_task, mk(WP_FIELD_TITLE, NULL, 0),
             "New title", true, none, NULL, true, true),
        CASE("enter in a create-task input, the cache fails", day,
             mk(WP_FIELD_CREATE_TASK, NULL, 0), "Fresh", true, none, NULL, true, true),
        CASE("input commits the length, the cache fails", day_task, mk(WP_FIELD_LENGTH, NULL, 0),
             "45", false, mk(WP_FIELD_CREATE_STEP, NULL, 0), "z", true, true),
    };
#undef CASE
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        test_sweep_case(&cases[i], false);
        test_sweep_case(&cases[i], true);
    }
}

/* wp_open with every allocation failing in turn: a core, or WP_NO_MEMORY and none (10.1). */
static void test_open_out_of_memory(void)
{
    bool done = false;
    for (long k = 0; k < 1500 && !done; k++) {
        static seq q;
        seq_open(&q, "-", "-", 1800000000000);
        wp_buf_fail_after(k);
        wp_status s = wp_open(wp_fake_host(&q.dev), &q.core);
        wp_buf_fail_after(-1);
        vec_check(s == WP_OK || s == WP_NO_MEMORY || s == WP_EXIT_NO_LOCAL_DATA, NULL, "10.1",
                  "wp_open with allocation %ld failing gave status %d", k, (int)s);
        if (s == WP_OK) {
            vec_check(q.core != NULL && q.core->ui.view == WP_VIEW_DAY && !q.core->ui.task_open &&
                          q.core->act != NULL && q.core->shown != NULL,
                      NULL, "10.1", "k=%ld: the core made by wp_open lacks its state", k);
            q.open = true;
            done = true;
        } else {
            vec_check(q.core == NULL, NULL, "10.1", "k=%ld: status %d and a core", k, (int)s);
        }
        q.dev.locked = false;
        seq_end(&q);
    }
    vec_check(done, NULL, "10.1", "wp_open still failed with 1500 allocations allowed");
}

/* ---- wp_test_clone copies the new state (WO-3.11 requirement 10) --------------------------------- */

static void copy_folder(wp_fake *from, wp_fake *to)
{
    wp_fake_folder *src = wp_fake_folder_find(from, ROOT);
    wp_fake_folder *dst = wp_fake_mkdir(to, ROOT);
    for (size_t i = 0; src && i < src->count; i++)
        if (src->files[i]->exists)
            wp_fake_deliver(dst, src->files[i]->name, src->files[i]->data, src->files[i]->len);
}

static void test_clone(void)
{
    static seq q;
    direct_start(&q, "day,2026-12-08," T1);
    wp_core *core = q.core;
    /* The create input first: input in it would commit a dirty title (0.7). */
    vec_check(wp_field_changed(core, mk(WP_FIELD_CREATE_TASK, NULL, 1), "Typed", NULL) == WP_OK &&
                  wp_field_changed(core, mk(WP_FIELD_TITLE, NULL, 0), "Dirty title", NULL) == WP_OK,
              NULL, "0.7", "setup: two dirty fields");
    char *want = dump(&core->fields);
    vec_check(strcmp(want, "-") != 0 && strstr(want, "create_task") != NULL, NULL, "0.7",
              "setup: the dirty fields are %s", want);

    for (long k = -1; k < 400; k++) {
        wp_fake dev2;
        char path[4096];
        snprintf(path, sizeof path, "%s/ui_test-c%ld.sqlite", cache_dir, cache_serial++);
        wp_fake_init(&dev2, path, 1);
        copy_folder(&q.dev, &dev2);
        wp_core *copy = NULL;
        if (k >= 0)
            wp_buf_fail_after(k);
        wp_status s = wp_test_clone(core, wp_fake_host(&dev2), &copy);
        wp_buf_fail_after(-1);
        if (s != WP_OK) {
            vec_check(s == WP_NO_MEMORY && copy == NULL, NULL, "0.7",
                      "wp_test_clone with allocation %ld failing: status %d", k, (int)s);
            wp_fake_cache_delete(&dev2);
            wp_fake_free(&dev2);
            continue;
        }
        char *got = dump(&copy->fields);
        vec_check(strcmp(got, want) == 0, NULL, "0.7", "the copy's dirty fields are %s, want %s",
                  got, want);
        free(got);
        vec_check(copy->ui.view == core->ui.view &&
                      wp_day_compare(copy->ui.day, core->ui.day) == 0 &&
                      copy->ui.task_open == core->ui.task_open &&
                      strcmp(copy->ui.task.text, core->ui.task.text) == 0,
                  NULL, "10.2", "the copy's view state is not the original's");
        vec_check(copy->items.task_count == 0 && !copy->items.loaded, NULL, "2.6",
                  "the copy has a snapshot (it loads its own)");
        vec_check(copy->act != NULL && copy->shown != NULL && copy->act != core->act &&
                      copy->shown != core->shown,
                  NULL, "0.7", "the copy has no arenas of its own");
        /* Independent: more input in the original does not reach the copy, and the copy's dirty
           content is its own buffer. */
        vec_check(wp_field_changed(core, mk(WP_FIELD_TITLE, NULL, 0), "Dirty title and more",
                                   NULL) == WP_OK,
                  NULL, "0.7", "input in the original");
        got = dump(&copy->fields);
        vec_check(strcmp(got, want) == 0, NULL, "0.7",
                  "input in the original changed the copy's fields: %s", got);
        free(got);
        vec_check(wp_field_changed(core, mk(WP_FIELD_TITLE, NULL, 0), "Dirty title", NULL) == WP_OK,
                  NULL, "0.7", "input in the original, back");
        wp_close(copy);
        wp_fake_cache_delete(&dev2);
        wp_fake_free(&dev2);
        if (k >= 0 && s == WP_OK)
            break;
    }
    free(want);
    seq_end(&q);
}

#ifdef WP_HAS_UNDO_SLOTS
/* ---- WO-4.05: the undo slots and today in the core (7.1, 7.4, 9.1) ------------------------------ */

static const wp_undo_slot *len_slot(wp_core *core)
{
    wp_id task = id_of(T1);
    return wp_undo_find(&core->undo, &task, WP_UNDO_LENGTH);
}

/* The slot of (T1, len) holds `before` and `after` as JSON text, written by this install. */
static bool len_slot_is(wp_core *core, const char *before, const char *after)
{
    const wp_undo_slot *s = len_slot(core);
    return s != NULL && s->before_len == strlen(before) &&
           s->value.len == strlen(before) + strlen(after) &&
           memcmp(s->value.data, before, strlen(before)) == 0 &&
           memcmp(s->value.data + s->before_len, after, strlen(after)) == 0 &&
           memcmp(s->stamp.d, INSTALL, 16) == 0;
}

/* The length of T1 typed and committed with Enter in the task view: 7.1 fills the slot of `len`
   (an edit of section 3). */
static void set_len(wp_core *core, const char *minutes)
{
    wp_field f = mk(WP_FIELD_LENGTH, NULL, 0);
    vec_check(wp_field_changed(core, f, minutes, NULL) == WP_OK && wp_field_enter(core, f) == WP_OK,
              NULL, "7.1", "setup: the length %s", minutes);
}

static void check_today(wp_core *core, int y, int m, int d, const char *what)
{
    wp_date want = {y, m, d};
    vec_check(wp_day_compare(core->today, want) == 0, NULL, "9.1", "%s: today is not %d-%02d-%02d",
              what, y, m, d);
}

/* The local date as the fake clock reports it (UTC plus the offset):
   1800000000000 ms is 2027-01-15 08:00, one day more 2027-01-16 08:00 (checked with Python's
   datetime, as the reference's FakeClock.local_day does). */
static void test_date_change(void)
{
    static seq q;
    direct_start(&q, "day,2026-12-08," T1); /* the view's day is far from today */
    wp_core *core = q.core;
    check_today(core, 2027, 1, 15, "after wp_open");
    vec_check(core->undo.count == 0, NULL, "7.4", "a fresh core has undo slots");
    set_len(core, "45");
    vec_check(core->undo.count == 1 && len_slot_is(core, "30", "45"), NULL, "7.1",
              "the edit of the length left %zu slots, the len slot is not {30, 45}",
              core->undo.count);

    /* The same local date, less than 10 seconds on: the slots stay (7.4). */
    q.dev.now_ms += WP_UNDO_MS - 1;
    vec_check(wp_thirty_seconds_passed(core) == WP_OK && wp_time_passed(core) == WP_OK &&
                  wp_folder_changed(core) == WP_OK,
              NULL, "7.4", "calls on the same day");
    check_today(core, 2027, 1, 15, "the same day");
    vec_check(core->undo.count == 1 && len_slot_is(core, "30", "45"), NULL, "7.4",
              "the slots were emptied with no change of the date");
    const wp_screen *sc = wp_screen_now(core);
    vec_check(sc != NULL && sc->next_change == 1800000000000 + WP_UNDO_MS, NULL, "7.4",
              "next_change is not when the slot goes");

    /* 10 seconds after the edit: the slot goes (7.4). */
    q.dev.now_ms += 1;
    vec_check(wp_time_passed(core) == WP_OK, NULL, "7.4", "wp_time_passed 10 seconds on");
    vec_check(core->undo.count == 0, NULL, "7.4", "the slot outlived its 10 seconds");
    sc = wp_screen_now(core);
    vec_check(sc != NULL && sc->next_change == INT64_MAX, NULL, "7.4",
              "next_change with no slot left");

    /* The date changes between two calls: one call later the slots are empty, today has moved and
       the view has not (9.1: no edit is made either).  The edit is 5 seconds before midnight
       (1800057600000 is 2027-01-16 00:00). */
    q.dev.now_ms = 1800057595000;
    set_len(core, "47");
    vec_check(core->undo.count == 1 && len_slot_is(core, "45", "47"), NULL, "7.1",
              "setup: the slot before midnight is not {45, 47}");
    size_t own = own_len(&q);
    q.dev.now_ms = 1800057600000;
    vec_check(wp_thirty_seconds_passed(core) == WP_OK, NULL, "9.1", "the call after midnight");
    check_today(core, 2027, 1, 16, "the day after");
    vec_check(core->undo.count == 0 && len_slot(core) == NULL, NULL, "7.4",
              "the slots are not emptied by the change of the date (%zu left)", core->undo.count);
    vec_check(core->ui.view == WP_VIEW_DAY &&
                  wp_day_compare(core->ui.day, (wp_date){2026, 12, 8}) == 0 && core->ui.task_open,
              NULL, "9.1", "the date change moved the view");
    vec_check(own_len(&q) == own, NULL, "9.1", "the date change made an edit");

    /* Again, by the offset of the local time (the clock stays), seen by wp_time_passed alone. */
    q.dev.now_ms = 1800086400000; /* 2027-01-16 08:00 */
    vec_check(wp_time_passed(core) == WP_OK, NULL, "9.1", "the same day, 8 hours on");
    set_len(core, "50");
    vec_check(core->undo.count == 1 && len_slot_is(core, "47", "50"), NULL, "7.1",
              "the slot after midnight is not {47, 50}");
    q.dev.utc_offset_min = 960;
    vec_check(wp_time_passed(core) == WP_OK, NULL, "9.1",
              "wp_time_passed after the offset changed");
    check_today(core, 2027, 1, 17, "the offset moved the date");
    vec_check(core->undo.count == 0, NULL, "7.4",
              "wp_time_passed left %zu slots after a date change", core->undo.count);

    /* The date goes back (the clock was set back): it changed, so the slots go too. */
    set_len(core, "55");
    vec_check(core->undo.count == 1, NULL, "7.1", "setup: a slot on the 17th");
    q.dev.utc_offset_min = 0;
    q.dev.now_ms = 1799827200000;
    vec_check(wp_folder_changed(core) == WP_OK, NULL, "9.1", "the call after the clock went back");
    check_today(core, 2027, 1, 13, "the date went back");
    vec_check(core->undo.count == 0, NULL, "7.4", "a date that went back left %zu slots",
              core->undo.count);
    seq_end(&q);
}

/* wp_test_clone copies the slots and today; the copy's slots are its own (D-M4: wp_undo_copy). */
static void test_clone_slots(void)
{
    static seq q;
    direct_start(&q, "day,2026-12-08," T1);
    wp_core *core = q.core;
    set_len(core, "45");
    vec_check(len_slot_is(core, "30", "45"), NULL, "7.1", "setup: the slot");
    bool cloned = false;
    for (long k = 0; k < 400 && !cloned; k++) {
        wp_fake dev2;
        char path[4096];
        snprintf(path, sizeof path, "%s/ui_test-s%ld.sqlite", cache_dir, cache_serial++);
        wp_fake_init(&dev2, path, 1);
        copy_folder(&q.dev, &dev2);
        wp_core *copy = NULL;
        wp_buf_fail_after(k);
        wp_status s = wp_test_clone(core, wp_fake_host(&dev2), &copy);
        wp_buf_fail_after(-1);
        if (s != WP_OK) {
            vec_check(s == WP_NO_MEMORY && copy == NULL, NULL, "7.4",
                      "wp_test_clone with allocation %ld failing: status %d", k, (int)s);
            wp_fake_cache_delete(&dev2);
            wp_fake_free(&dev2);
            continue;
        }
        vec_check(copy->undo.count == 1 && len_slot_is(copy, "30", "45") &&
                      wp_day_compare(copy->undo.day, core->undo.day) == 0 &&
                      wp_day_compare(copy->today, core->today) == 0,
                  NULL, "7.4", "the copy does not have the slots and today of the original");
        vec_check(len_slot(copy) != NULL && len_slot(copy) != len_slot(core) &&
                      len_slot(copy)->value.data != len_slot(core)->value.data,
                  NULL, "7.4", "the copy shares the slot's memory with the original");
        /* The original's date changes: its slots go, the copy's stay. */
        q.dev.now_ms += 86400000;
        vec_check(wp_time_passed(core) == WP_OK && core->undo.count == 0, NULL, "7.4",
                  "setup: the original's slots go with the date");
        vec_check(copy->undo.count == 1 && len_slot_is(copy, "30", "45"), NULL, "7.4",
                  "the copy's slots went with the original's");
        wp_close(copy);
        wp_fake_cache_delete(&dev2);
        wp_fake_free(&dev2);
        cloned = true;
    }
    vec_check(cloned, NULL, "7.4", "wp_test_clone still fails with 400 allocations allowed");
    seq_end(&q);
}
#endif

/* wp_test_clone copies the open add sheet's draft (3.12): its steps are the copy's own. */
static void test_clone_add(void)
{
    static seq q;
    direct_start(&q, "day,2026-12-08,-");
    wp_core *core = q.core;
    const wp_field step = {WP_FIELD_ADD_STEP, {{0}}, 0};
    vec_check(wp_open_add(core, NULL, 0) == WP_OK, NULL, "3.12", "setup: open");
    for (int i = 0; i < 3; i++) {
        wp_field_changed(core, step, i == 0 ? "One" : i == 1 ? "Two" : "Three", NULL);
        wp_field_enter(core, step);
    }
    vec_check(core->add.step_count == 3, NULL, "3.12", "setup: three draft steps");
    bool cloned = false, failed = false;
    for (long k = 0; k < 400 && !cloned; k++) {
        wp_fake dev2;
        char path[4096];
        snprintf(path, sizeof path, "%s/ui_test-a%ld.sqlite", cache_dir, cache_serial++);
        wp_fake_init(&dev2, path, 1);
        copy_folder(&q.dev, &dev2);
        wp_core *copy = NULL;
        wp_buf_fail_after(k);
        wp_status s = wp_test_clone(core, wp_fake_host(&dev2), &copy);
        wp_buf_fail_after(-1);
        if (s != WP_OK) {
            vec_check(s == WP_NO_MEMORY && copy == NULL, NULL, "3.12",
                      "wp_test_clone with allocation %ld failing: status %d", k, (int)s);
            failed = true;
            wp_fake_cache_delete(&dev2);
            wp_fake_free(&dev2);
            continue;
        }
        vec_check(copy->ui.add_open && copy->add.step_count == 3 && copy->add.steps[2].key == 3 &&
                      copy->add.steps[1].title.len == 3 &&
                      memcmp(copy->add.steps[1].title.data, "Two", 3) == 0 &&
                      copy->add.steps[1].title.data != core->add.steps[1].title.data,
                  NULL, "3.12", "the copy's draft is not the original's, or shares its memory");
        wp_close(copy);
        wp_fake_cache_delete(&dev2);
        wp_fake_free(&dev2);
        cloned = true;
    }
    vec_check(cloned && failed, NULL, "3.12", "wp_test_clone of the draft: cloned %d, failed %d",
              (int)cloned, (int)failed);
    seq_end(&q);
}

#ifdef WP_HAS_M4_CONTROLS
/* One row of ui4.tsv. */
static void panel_row(const vec_file *v)
{
    static seq q;
    seq_open(&q, "-", vec_str(v, 1), vec_int(v, 2));
    seq_start(&q);
    char ui[64];
    snprintf(ui, sizeof ui, "%s,%s,-", vec_str(v, 3), vec_str(v, 4));
    put_ui(q.core, ui);
    const char *before = vec_str(v, 6);
    if (strcmp(before, "1") == 0) {
        wp_views_open_panel(&q.core->ui, q.core->ui.day);
    } else if (strchr(before, ',') != NULL) { /* "PANEL_DAY,COUNT" (D-V-1, D-V-3) */
        wp_date panel_day = {0, 0, 0};
        if (!wp_day_parse((const uint8_t *)before, 10, &panel_day))
            vec_die("bad panel day %s", before);
        q.core->ui.day_count = atoi(strchr(before, ',') + 1);
        wp_views_open_panel(&q.core->ui, panel_day);
    }
    q.dev.now_ms = vec_int(v, 5);
    size_t own = own_len(&q);
    wp_status st = wp_time_passed(q.core);
    vec_check(st == WP_OK, v, "9.1", "wp_time_passed gave status %d", (int)st);
    vec_check(q.core->ui.panel == (strcmp(vec_str(v, 7), "1") == 0), v, "5.3",
              "the panel is %s after the refresh (%s, %s, clock %s), want %s",
              q.core->ui.panel ? "open" : "closed", vec_str(v, 3), vec_str(v, 4), vec_str(v, 5),
              vec_str(v, 7));
    char day[11];
    wp_day_format(q.core->ui.day, day);
    vec_check(strcmp(day, vec_str(v, 4)) == 0, v, "9.1", "the refresh moved the view to %s", day);
    vec_check(own_len(&q) == own, v, "9.1", "the refresh made an edit");
    seq_end(&q);
}
#endif

/* wp_close frees what is dirty (ASan finds a leak), also after wp_field_changed made many fields
   dirty. */
static void test_close_with_dirty_fields(void)
{
    static seq q;
    direct_start(&q, "day,2026-12-08," T1);
    wp_core *core = q.core;
    wp_field f[] = {mk(WP_FIELD_TITLE, NULL, 0), mk(WP_FIELD_CREATE_TASK, NULL, 0),
                    mk(WP_FIELD_CREATE_TASK, NULL, 3), mk(WP_FIELD_CREATE_STEP, NULL, 0)};
    for (size_t i = 0; i < sizeof f / sizeof f[0]; i++) {
        wp_status s = wp_field_changed(core, f[i], "some text that is dirty", NULL);
        vec_check(s == WP_OK, NULL, "0.7", "input %zu: %d", i, (int)s);
    }
    char *d = dump(&core->fields);
    vec_check(strcmp(d, "-") != 0, NULL, "0.7", "no dirty field before wp_close");
    free(d);
    seq_end(&q);
}

int main(int argc, char **argv)
{
    sq_install();
    cache_dir = argc > 2 ? argv[2] : argv[1];
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "ui.tsv"));
    long events = 0, seqs = 0, opens = 0;
    while (vec_next(&v)) {
        const char *op = vec_str(&v, 0);
        if (strcmp(op, "seq") == 0) {
            run_seq(&v, &events);
            seqs++;
        } else if (strcmp(op, "open") == 0) {
            open_row(&v);
            opens++;
        } else {
            vec_die("%s:%ld: unknown row kind %s", v.path, v.number, op);
        }
    }
    vec_check(seqs > 200 && events > 2000 && opens > 10, NULL, "0.7", "%ld sequences, %ld events",
              seqs, events);
#ifdef WP_HAS_M4_CONTROLS
    {
        vec_file p;
        vec_open(&p, vec_path(argc, argv, "ui4.tsv"));
        long panels = 0, closed = 0, kept = 0;
        while (vec_next(&p)) {
            if (strcmp(vec_str(&p, 0), "panel") != 0)
                vec_die("%s:%ld: unknown row kind %s", p.path, p.number, vec_str(&p, 0));
            panel_row(&p);
            panels++;
            if (strcmp(vec_str(&p, 6), "1") == 0) {
                if (strcmp(vec_str(&p, 7), "1") == 0)
                    kept++;
                else
                    closed++;
            }
        }
        vec_check(panels > 300 && closed > 30 && kept > 30, NULL, "5.3",
                  "%ld panel rows, %ld that close the panel, %ld that keep it", panels, closed,
                  kept);
    }
#endif
    test_invalid_arguments();
    test_out_of_memory();
    test_open_out_of_memory();
    test_clone();
#ifdef WP_HAS_UNDO_SLOTS
    test_date_change();
    test_clone_slots();
#endif
    test_clone_add();
    test_close_with_dirty_fields();
    return vec_done("ui");
}
