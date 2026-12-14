// covers: 1.3, 1.5, 1.6, 1.9, 1.10, 1.11, 1.12, 1.14, 2.4, 3.10, 6.1, 6.2, 6.3, 6.4, 6.5, S1, S2, S3, S4, S5
/* Checks of WO-2.14 (core/src/test_entries.c, core/include/waypoint_test.h):
   the test entry points of the store, on the C fakes of H11.

   Every scenario of harness/vectors storage.tsv (the areas readpass/, edits/,
   store/ and folderchange/, so every scenario of WO-2.09 to WO-2.12) is
   replayed again with the scenario runner of H11 (scenario.h), this time
   through the public API (wp_open, wp_close, wp_folder_changed,
   wp_thirty_seconds_passed, wp_change_folder) and the test entry points
   (wp_test_edit for an edit, wp_test_store_shown for the mode, N and the
   exit, wp_test_each_entry and wp_test_read_cache_file for the cache,
   wp_test_newest_lc, wp_test_fail_cache).  Nothing of core/src is used.

   One thing the public API cannot do: inject a cache fault into the first
   transactions of a start (wp_test_fail_cache needs a core, and wp_open makes
   the cache before it returns).  The scenarios that do that are skipped, and
   counted: the check below requires that exactly those are.  The count of
   cache transactions is not visible through the API either.

   Direct checks follow: the arguments of wp_test_edit, the form of the values
   it writes, the stamps, what wp_test_store_shown shows (1.9, 1.10, 1.14,
   3.10), wp_test_apply_line, wp_test_value, wp_test_fail_cache, and
   wp_test_clone (copies; no read of the logs, no lock).

   WO-4.08 (WP_HAS_M4_ENTRIES, set by CMake once waypoint_test.h gives wp_test_user_action its
   `result_json`): wp_test_day, wp_test_offers, wp_test_undo_offered and wp_test_user_action, on
   the rows of entries4.tsv (the reference App through the methods of harness/sim/adapter.py:
   every user action with its arguments as a JSON array, forced random bytes, the clock; the day
   line, the offers and Undo on offer asked in between) and direct checks: every invalid argument
   of the four (nothing done, no host call), the four after each exit status, every allocation
   failing in turn, create_task returning the id the forced random bytes give.

   test_entries_test VECTOR_DIR [CACHE_DIR]
   The cache files of the scenarios go to CACHE_DIR (default: VECTOR_DIR). */
#include "scenario.h"

#include <sqlite3.h>

#include "buf.h"
#include "core.h"
#include "waypoint.h"
#include "waypoint_test.h"
#include "cache.h"
#include "sqfail.h"
#include "sqhook.h"

#define ROOT "/private/logs"
#define ME "00000000000000aa"
#define OTHER "00000000000000bb"
#define T ((int64_t)1800000000000)

static const char *g_dir = "/tmp";

/* ---- The driver: the public API and the test entry points ------------------- */

typedef struct app {
    wp_fake *device;
    wp_core *core;
    wp_status exit; /* the first status of an exit or restart the core gave */
} app;

static void note(app *a, wp_status s)
{
    if (s == WP_NO_MEMORY || s == WP_INVALID_ARGUMENT)
        vec_die("the core answered status %d where the scenario has no such case", (int)s);
    if (s != WP_OK && a->exit == WP_OK)
        a->exit = s;
}

static bool live(const app *a)
{
    return a->core && a->exit == WP_OK;
}

static bool drv_start(void *ctx, wp_fake *device, size_t good, size_t failing)
{
    app *a = ctx;
    if (good != 0 || failing != 0)
        return false; /* no way to fail the first transactions of a start */
    a->device = device;
    a->core = NULL;
    a->exit = WP_OK;
    wp_status s = wp_open(wp_fake_host(device), &a->core);
    note(a, s);
    vec_check((s == WP_OK) == (a->core != NULL), NULL, "1.8", "wp_open gave status %d and core %p",
              (int)s, (void *)a->core);
    return true;
}

static void drv_stop(void *ctx)
{
    app *a = ctx;
    wp_close(a->core); /* NULL after an exit at the start: accepted */
    a->core = NULL;
}

static void drv_read_pass(void *ctx)
{
    app *a = ctx;
    if (a->core)
        note(a, wp_folder_changed(a->core));
}

static void drv_thirty(void *ctx)
{
    app *a = ctx;
    if (a->core)
        note(a, wp_thirty_seconds_passed(a->core));
}

static void drv_fail_cache(void *ctx, size_t good, size_t failing)
{
    app *a = ctx;
    if (a->core)
        wp_test_fail_cache(a->core, good, failing);
}

/* `text` as the bytes of a JSON string; false when it holds a NUL. */
static void json_string(char **out, size_t *len, size_t *cap, const uint8_t *text, size_t n)
{
    size_t need = *len + n * 6 + 3;
    if (need > *cap) {
        *cap = need * 2;
        *out = realloc(*out, *cap);
        if (!*out)
            vec_die("out of memory");
    }
    char *p = *out;
    p[(*len)++] = '"';
    for (size_t i = 0; i < n; i++) {
        uint8_t b = text[i];
        if (b == 0)
            vec_die("a scenario item or field with a NUL cannot go through wp_test_edit");
        if (b == '"' || b == '\\') {
            p[(*len)++] = '\\';
            p[(*len)++] = (char)b;
        } else if (b < 0x20) {
            *len += (size_t)snprintf(p + *len, 7, "\\u%04x", b);
        } else {
            p[(*len)++] = (char)b;
        }
    }
    p[(*len)++] = '"';
}

static void append(char **out, size_t *len, size_t *cap, const void *data, size_t n)
{
    if (*len + n + 1 > *cap) {
        *cap = (*len + n + 1) * 2;
        *out = realloc(*out, *cap);
        if (!*out)
            vec_die("out of memory");
    }
    memcpy(*out + *len, data, n);
    *len += n;
}

/* [[item, field, value], ...]: the values are JSON text already. */
static char *writes_json(const scn_write *w, size_t count)
{
    char *out = NULL;
    size_t len = 0, cap = 0;
    append(&out, &len, &cap, "[", 1);
    for (size_t i = 0; i < count; i++) {
        if (i)
            append(&out, &len, &cap, ",", 1);
        append(&out, &len, &cap, "[", 1);
        json_string(&out, &len, &cap, w[i].item, w[i].item_len);
        append(&out, &len, &cap, ",", 1);
        json_string(&out, &len, &cap, w[i].field, w[i].field_len);
        append(&out, &len, &cap, ",", 1);
        append(&out, &len, &cap, w[i].value, w[i].value_len);
        append(&out, &len, &cap, "]", 1);
    }
    append(&out, &len, &cap, "]\0", 2);
    return out;
}

static void drv_edit(void *ctx, int64_t now, const scn_write *writes, size_t count,
                     const char **outcome, int64_t *l, int64_t *c)
{
    app *a = ctx;
    if (!a->core)
        return;
    char *json = writes_json(writes, count);
    int64_t before = a->device->now_ms;
    a->device->now_ms = now; /* the edit's "now" is the clock's, read now */
    const char *o = NULL;
    wp_status s = wp_test_edit(a->core, json, &o);
    a->device->now_ms = before;
    free(json);
    note(a, s);
    *outcome = o;
    if (o && strcmp(o, "written") == 0) {
        wp_status n = wp_test_newest_lc(a->core, l, c);
        vec_check(n == WP_OK && *l > 0, NULL, "1.11", "wp_test_newest_lc after an edit: %d",
                  (int)n);
    }
}

static void drv_change(void *ctx, const char *path, const char **result)
{
    app *a = ctx;
    if (!a->core)
        return;
#ifdef WP_HAS_API_UI
    /* WO-3.12: the control of "Change" is in Settings (0.1, 10.2). */
    note(a, wp_show_view(a->core, WP_VIEW_SETTINGS));
#endif
    wp_status s = wp_change_folder(a->core, path);
    note(a, s);
    if (s == WP_RESTART) {
        *result = "restart";
        return;
    }
    bool unavailable = false;
    const char *damaged = NULL, *clock = NULL, *folder = NULL;
    wp_status t = wp_test_store_shown(a->core, &unavailable, &damaged, &clock, &folder);
    vec_check(t == WP_OK || t == s, NULL, "3.10", "wp_test_store_shown gave status %d", (int)t);
    *result = folder ? "cannot_use" : "none";
}

static bool drv_exit(void *ctx, const char **word)
{
    app *a = ctx;
    *word = a->exit == WP_OK                     ? "none"
            : a->exit == WP_RESTART              ? "restart"
            : a->exit == WP_EXIT_ALREADY_RUNNING ? "already_running"
                                                 : "no_local_data";
    return true;
}

static bool drv_mode(void *ctx, bool *unavailable)
{
    app *a = ctx;
    const char *d, *c, *f;
    return live(a) && wp_test_store_shown(a->core, unavailable, &d, &c, &f) == WP_OK;
}

static bool drv_damaged(void *ctx, int64_t *n)
{
    app *a = ctx;
    bool unavailable;
    const char *d = NULL, *c, *f;
    if (!live(a) || wp_test_store_shown(a->core, &unavailable, &d, &c, &f) != WP_OK)
        return false;
    *n = 0;
    if (d) {
        long long k;
        char tail[64];
        vec_check(sscanf(d, "%lld %63[a-z ]", &k, tail) == 2 &&
                      strcmp(tail, k == 1 ? "damaged line skipped" : "damaged lines skipped") == 0,
                  NULL, "1.9", "the damaged-lines text is \"%s\"", d);
        *n = k;
    }
    vec_check((d == NULL) == (*n == 0) && *n >= 0, NULL, "1.9",
              "the damaged-lines text is shown for N = %lld", (long long)*n);
    return true;
}

static void collect_entry(void *arg, const char *item, const char *field, int64_t l, int64_t c,
                          const char d[17], const uint8_t *value, size_t value_len)
{
    scn_entry e = {(const uint8_t *)item,
                   strlen(item),
                   (const uint8_t *)field,
                   strlen(field),
                   l,
                   c,
                   d,
                   value,
                   value_len};
    scn_each_entry(arg, &e);
}

static bool drv_entries(void *ctx, void (*each)(void *arg, const scn_entry *e), void *arg)
{
    (void)each; /* the runner's own list collector is what collect_entry feeds */
    app *a = ctx;
    return live(a) && wp_test_each_entry(a->core, collect_entry, arg) == WP_OK;
}

static bool drv_logs(void *ctx,
                     void (*each)(void *arg, const char *name, uint64_t pos, uint32_t head),
                     void *arg)
{
    app *a = ctx;
    const char *path = a->device->cache_path;
    bool exists = false;
    uint64_t generation = 0;
    if (!live(a) || strcmp(path, ":memory:") == 0)
        return false;
    return wp_test_read_cache_file(path, &exists, &generation, each, arg) == WP_OK && exists;
}

/* Scenarios that set cache faults before the process starts. */
static long scenarios_with_early_faults(const char *path)
{
    vec_file v;
    vec_open(&v, path);
    long n = 0;
    bool started = false, counted = false;
    while (vec_next(&v)) {
        const char *op = vec_str(&v, 0);
        if (strcmp(op, "scenario") == 0)
            started = counted = false;
        else if (strcmp(op, "start") == 0)
            started = true;
        else if (strcmp(op, "stop") == 0 ||
                 (strcmp(op, "x") == 0 && strcmp(vec_str(&v, 1), "died") == 0))
            started = false;
        else if (strcmp(op, "fail_cache") == 0 && !started && !counted &&
                 (vec_int(&v, 1) != 0 || vec_int(&v, 2) != 0)) {
            n++;
            counted = true;
        }
    }
    return n;
}

/* ---- Helpers of the direct checks -------------------------------------------- */

static uint32_t crc32_of(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xffffffffu;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

/* A valid line (1.3) of one write. */
static size_t make_line(uint8_t *out, size_t cap, int64_t l, int64_t c, const char *d,
                        const char *item, const char *field, const char *value)
{
    char json[1024];
    int n =
        snprintf(json, sizeof json,
                 "{\"l\":%" PRId64 ",\"c\":%" PRId64 ",\"d\":\"%s\",\"w\":[[\"%s\",\"%s\",%s]]}", l,
                 c, d, item, field, value);
    if (n < 0 || (size_t)n >= sizeof json)
        vec_die("line too long");
    int m = snprintf((char *)out, cap, "%08" PRIx32 " %s\n",
                     crc32_of((const uint8_t *)json, (size_t)n), json);
    if (m < 0 || (size_t)m >= cap)
        vec_die("line too long");
    return (size_t)m;
}

static void new_device(wp_fake *dev, const char *name)
{
    static const uint8_t id[8] = {0, 0, 0, 0, 0, 0, 0, 0xaa};
    static char path[4096];
    static int n;
    snprintf(path, sizeof path, "%s/test_entries-%s-%d.sqlite", g_dir, name, n++);
    wp_fake_init(dev, path, 7);
    wp_fake_force(dev, id, sizeof id);
    wp_fake_mkdir(dev, ROOT);
}

static void end_device(wp_fake *dev)
{
    wp_fake_cache_delete(dev);
    wp_fake_free(dev);
}

static void deliver_line(wp_fake *dev, const char *log, int64_t l, int64_t c, const char *d,
                         const char *item, const char *field, const char *value)
{
    uint8_t line[1200];
    size_t n = make_line(line, sizeof line, l, c, d, item, field, value);
    wp_fake_folder *f = wp_fake_folder_find(dev, ROOT);
    wp_fake_file *old = wp_fake_file_find(f, log);
    size_t have = old && old->exists ? old->len : 0;
    uint8_t *all = malloc(have + n);
    if (!all)
        vec_die("out of memory");
    if (have)
        memcpy(all, old->data, have);
    memcpy(all + have, line, n);
    wp_fake_deliver(f, log, all, have + n);
    free(all);
}

static wp_core *start(wp_fake *dev)
{
    wp_core *core = NULL;
    wp_status s = wp_open(wp_fake_host(dev), &core);
    if (s != WP_OK || !core)
        vec_die("wp_open gave status %d", (int)s);
#ifdef WP_HAS_API_UI
    /* WO-3.12: the control of "Change" is in Settings (0.1, 10.2). */
    if (wp_show_view(core, WP_VIEW_SETTINGS) != WP_OK)
        vec_die("wp_show_view(Settings) failed on a fresh device");
#endif
    return core;
}

typedef struct shown {
    wp_status status;
    bool unavailable;
    const char *damaged, *clock, *folder;
} shown;

static shown show(wp_core *core)
{
    shown s = {0};
    s.status = wp_test_store_shown(core, &s.unavailable, &s.damaged, &s.clock, &s.folder);
    return s;
}

/* The entry of (item, field) is (l, c, d) with this value text; false when
   absent or different. */
static bool entry_is(wp_core *core, const char *item, const char *field, int64_t l, int64_t c,
                     const char *d, const char *value)
{
    bool found = false;
    int64_t el = -1, ec = -1;
    char ed[17] = "";
    const uint8_t *v = NULL;
    size_t vl = 0;
    if (wp_test_entry(core, item, field, &found, &el, &ec, ed, &v, &vl) != WP_OK || !found)
        return false;
    return el == l && ec == c && strcmp(ed, d) == 0 && vl == strlen(value) &&
           memcmp(v, value, vl) == 0;
}

static bool has_entry(wp_core *core, const char *item, const char *field)
{
    bool found = false;
    int64_t l, c;
    char d[17];
    const uint8_t *v;
    size_t vl;
    return wp_test_entry(core, item, field, &found, &l, &c, d, &v, &vl) == WP_OK && found;
}

static bool value_is(wp_core *core, const char *item, const char *field, const char *json)
{
    const char *got = NULL;
    return wp_test_value(core, item, field, &got) == WP_OK && got && strcmp(got, json) == 0;
}

static size_t count_entries_cb;
static void count_cb(void *arg, const char *item, const char *field, int64_t l, int64_t c,
                     const char d[17], const uint8_t *value, size_t value_len)
{
    (void)arg, (void)item, (void)field, (void)l, (void)c, (void)d, (void)value, (void)value_len;
    count_entries_cb++;
}

static size_t entry_count(wp_core *core)
{
    count_entries_cb = 0;
    if (wp_test_each_entry(core, count_cb, NULL) != WP_OK)
        return (size_t)-1;
    return count_entries_cb;
}

static const char *file_text(wp_fake *dev, const char *name, size_t *len)
{
    wp_fake_file *f = wp_fake_file_find(wp_fake_folder_find(dev, ROOT), name);
    *len = f && f->exists ? f->len : 0;
    return f && f->exists ? (const char *)f->data : "";
}

static bool file_has(wp_fake *dev, const char *name, const char *needle)
{
    size_t len;
    const char *t = file_text(dev, name, &len);
    size_t n = strlen(needle);
    for (size_t i = 0; i + n <= len; i++)
        if (memcmp(t + i, needle, n) == 0)
            return true;
    return false;
}

static size_t file_len(wp_fake *dev, const char *name)
{
    size_t len;
    (void)file_text(dev, name, &len);
    return len;
}

/* ---- wp_test_edit ---------------------------------------------------------------- */

static void test_edit_arguments(void)
{
    static const char *const bad[] = {
        "",                          /* not JSON */
        "null",                      /* not an array */
        "{}",                        /* an object */
        "\"t\"",                     /* a string */
        "[1]",                       /* an element that is not an array */
        "[[]]",                      /* no members */
        "[[\"t\",\"f\"]]",           /* two members */
        "[[\"t\",\"f\",1,2]]",       /* four members */
        "[[1,\"f\",1]]",             /* an item that is not a string */
        "[[\"t\",null,1]]",          /* a field that is not a string */
        "[[\"t\",\"f\",1],[\"t\"]]", /* the second element is wrong */
        "[[\"t\",\"f\",1]] x",       /* text after the array */
        "[[\"t\",\"f\",1],]",        /* a trailing comma */
    };
    wp_fake dev;
    new_device(&dev, "edit-args");
    wp_core *core = start(&dev);
    size_t own_before = file_len(&dev, ME ".log");
    size_t entries = entry_count(core);
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        const char *o = "stale";
        wp_status s = wp_test_edit(core, bad[i], &o);
        vec_check(s == WP_INVALID_ARGUMENT, NULL, "1.12", "wp_test_edit(\"%s\") gave status %d",
                  bad[i], (int)s);
    }
    vec_check(file_len(&dev, ME ".log") == own_before && entry_count(core) == entries, NULL, "1.12",
              "a refused argument wrote a line or an entry");
    /* An empty array makes no edit (a line needs a write): no line either. */
    const char *o = NULL;
    wp_status s = wp_test_edit(core, "[]", &o);
    vec_check((s == WP_OK || s == WP_INVALID_ARGUMENT) && file_len(&dev, ME ".log") == own_before,
              NULL, "1.12", "wp_test_edit(\"[]\") gave status %d and wrote a line", (int)s);
    /* The core still works. */
    s = wp_test_edit(core, "[[\"t0000000000000001\",\"len\",30]]", &o);
    vec_check(s == WP_OK && o && strcmp(o, "written") == 0, NULL, "1.12",
              "an edit after refused arguments: status %d, outcome %s", (int)s, o ? o : "(null)");
    wp_close(core);
    end_device(&dev);
}

static void test_edit_values_are_written_in_form(void)
{
    /* 1.12 step 4: the value is written in the form of the line, not copied. */
    wp_fake dev;
    new_device(&dev, "edit-form");
    wp_core *core = start(&dev);
    const char *o = NULL;
    wp_status s = wp_test_edit(core,
                               "[ [ \"t0000000000000001\" , \"x\" , { \"a\" :  [ 1 , 2.50 , "
                               "\"\\u00e9\" ] , \"b\" : null } ] ,"
                               " [\"t0000000000000001\",\"title\",\"Caf\\u00e9\\\"q\\\"\"] ]",
                               &o);
    vec_check(s == WP_OK && o && strcmp(o, "written") == 0, NULL, "1.12", "status %d, outcome %s",
              (int)s, o ? o : "(null)");
    size_t len;
    const char *log = file_text(&dev, ME ".log", &len);
    vec_check(len > 0 && log[len - 1] == '\n', NULL, "1.12", "the line does not end in a newline");
    vec_check(file_has(&dev, ME ".log",
                       "[[\"t0000000000000001\",\"x\",{\"a\":[1,2.50,\"\xc3\xa9\"],"
                       "\"b\":null}],[\"t0000000000000001\",\"title\","),
              NULL, "1.12", "the writes are not in the form of 1.12 step 4: %.*s", (int)len, log);
    size_t spaces = 0;
    for (size_t i = 0; i < len; i++)
        spaces += log[i] == ' ';
    vec_check(spaces == 1, NULL, "1.12",
              "%zu spaces in the line, expected the one after the checksum", spaces);
    /* The same text is what a read pass reads back (the line is valid). */
    wp_close(core);
    dev.locked = false;
    wp_fake_cache_delete(&dev);
    core = start(&dev);
    vec_check(has_entry(core, "t0000000000000001", "x") &&
                  has_entry(core, "t0000000000000001", "title") && !show(core).damaged,
              NULL, "1.12", "the line the edit wrote is not read back as valid");
    wp_close(core);
    end_device(&dev);
}

static void test_edit_stamps(void)
{
    wp_fake dev;
    new_device(&dev, "edit-stamps");
    deliver_line(&dev, OTHER ".log", T + 100000, 4, OTHER, "t0000000000000009", "len", "5");
    wp_core *core = start(&dev);

    /* 1.12 step 3: a clock behind L gives (L, C + 1); then ahead gives (now, 0). */
    bool refused = true;
    int64_t l = 0, c = 0;
    vec_check(wp_test_next_stamp(core, &refused, &l, &c) == WP_OK && !refused && l == T + 100000 &&
                  c == 5,
              NULL, "1.12", "next stamp behind L: %" PRId64 " %" PRId64, l, c);
    const char *o = NULL;
    vec_check(wp_test_edit(core, "[[\"t0000000000000001\",\"len\",20]]", &o) == WP_OK && o &&
                  strcmp(o, "written") == 0 &&
                  entry_is(core, "t0000000000000001", "len", T + 100000, 5, ME, "20"),
              NULL, "1.12", "an edit with the clock behind L has the stamp (L, C + 1)");
    dev.now_ms = T + 200000;
    vec_check(wp_test_next_stamp(core, &refused, &l, &c) == WP_OK && !refused && l == T + 200000 &&
                  c == 0,
              NULL, "1.12", "next stamp ahead of L: %" PRId64 " %" PRId64, l, c);
    vec_check(wp_test_edit(core, "[[\"t0000000000000001\",\"len\",25]]", &o) == WP_OK &&
                  entry_is(core, "t0000000000000001", "len", T + 200000, 0, ME, "25"),
              NULL, "1.12", "an edit with the clock ahead of L has the stamp (now, 0)");
    vec_check(wp_test_newest_lc(core, &l, &c) == WP_OK && l == T + 200000 && c == 0, NULL, "1.11",
              "(L, C) after the edit: %" PRId64 " %" PRId64, l, c);
    /* An edit that changes nothing is dropped (1.12 step 1): no stamp used. */
    vec_check(wp_test_edit(core, "[[\"t0000000000000001\",\"len\",25]]", &o) == WP_OK && o &&
                  strcmp(o, "dropped") == 0,
              NULL, "1.12", "the same value again: outcome %s", o ? o : "(null)");
    /* A clock reading below 0 is 0 (0.1). */
    dev.now_ms = -5;
    vec_check(wp_test_next_stamp(core, &refused, &l, &c) == WP_OK && !refused && l == T + 200000 &&
                  c == 1,
              NULL, "0.1", "next stamp with a clock below 0: %" PRId64 " %" PRId64, l, c);
    wp_close(core);
    end_device(&dev);

    /* The limit: nothing is written and the action has no effect. */
    new_device(&dev, "edit-limit");
    deliver_line(&dev, OTHER ".log", 9007199254740991LL, 9007199254740991LL, OTHER,
                 "t0000000000000009", "len", "5");
    core = start(&dev);
    size_t before = file_len(&dev, ME ".log");
    vec_check(wp_test_next_stamp(core, &refused, &l, &c) == WP_OK && refused, NULL, "1.12",
              "next stamp at the limit was not refused");
    o = NULL;
    wp_status s = wp_test_edit(core, "[[\"t0000000000000001\",\"len\",20]]", &o);
    vec_check(s == WP_OK && o && strcmp(o, "refused") == 0 && file_len(&dev, ME ".log") == before &&
                  !has_entry(core, "t0000000000000001", "len"),
              NULL, "1.12", "an edit at the limit: status %d, outcome %s", (int)s,
              o ? o : "(null)");
    wp_close(core);
    end_device(&dev);
}

/* ---- wp_test_store_shown ----------------------------------------------------------- */

static void test_store_shown(void)
{
    wp_fake dev;
    new_device(&dev, "shown");
    deliver_line(&dev, OTHER ".log", T - 5, 0, OTHER, "t0000000000000009", "len", "5");
    wp_core *core = start(&dev);
    shown s = show(core);
    vec_check(s.status == WP_OK && !s.unavailable && !s.damaged && !s.clock && !s.folder, NULL,
              "1.9", "a healthy start shows something: %d %d %s %s %s", (int)s.status,
              (int)s.unavailable, s.damaged ? s.damaged : "-", s.clock ? s.clock : "-",
              s.folder ? s.folder : "-");

    /* 1.9: "1 damaged line skipped", "N damaged lines skipped"; N of the pass that started from
       empty: later damaged lines do not change it. */
    wp_close(core);
    dev.locked = false;
    wp_fake_cache_delete(&dev);
    wp_fake_deliver(wp_fake_folder_find(&dev, ROOT), "00000000000000cc.log",
                    (const uint8_t *)"junk\n", 5);
    core = start(&dev);
    s = show(core);
    vec_check(s.damaged && strcmp(s.damaged, "1 damaged line skipped") == 0, NULL, "1.9",
              "one damaged line: \"%s\"", s.damaged ? s.damaged : "(null)");
    wp_fake_deliver(wp_fake_folder_find(&dev, ROOT), "00000000000000cc.log",
                    (const uint8_t *)"junk\nmore junk\nand more\n", 24);
    vec_check(wp_folder_changed(core) == WP_OK, NULL, "1.9", "read pass");
    s = show(core);
    vec_check(s.damaged && strcmp(s.damaged, "1 damaged line skipped") == 0, NULL, "1.9",
              "N changed in a pass that did not start from an empty cache: \"%s\"",
              s.damaged ? s.damaged : "(null)");
    wp_close(core);
    dev.locked = false;
    wp_fake_cache_delete(&dev);
    core = start(&dev);
    s = show(core);
    vec_check(s.damaged && strcmp(s.damaged, "3 damaged lines skipped") == 0, NULL, "1.9",
              "three damaged lines: \"%s\"", s.damaged ? s.damaged : "(null)");

    /* 1.14: more than 600000 ahead, at no other time. */
    dev.now_ms = T - 5 - 600000;
    s = show(core);
    vec_check(!s.clock, NULL, "1.14", "L exactly 600000 ahead shows the line");
    dev.now_ms = T - 5 - 600001;
    s = show(core);
    vec_check(s.clock && strcmp(s.clock, "A device clock looks wrong") == 0, NULL, "1.14",
              "L 600001 ahead: \"%s\"", s.clock ? s.clock : "(null)");
    dev.now_ms = -1; /* below 0 is 0 (0.1) */
    vec_check(show(core).clock != NULL, NULL, "1.14", "a clock below 0 does not count as 0");
    dev.now_ms = T;
    vec_check(show(core).clock == NULL, NULL, "1.14", "the line stays when the clock is right");

    /* 3.10: the line of a folder that cannot be used, until the next action. */
    wp_status st = wp_change_folder(core, "/no/such/folder");
    s = show(core);
    vec_check(st == WP_OK && s.folder && strcmp(s.folder, "Cannot use this folder") == 0, NULL,
              "3.10", "a folder that cannot be used: status %d, \"%s\"", (int)st,
              s.folder ? s.folder : "(null)");
    s = show(core);
    vec_check(s.folder != NULL, NULL, "3.10", "looking at the line made it go");
    vec_check(wp_change_folder_tapped(core) == WP_OK && show(core).folder == NULL, NULL, "3.10",
              "the next action did not clear the line");
    wp_close(core);
    end_device(&dev);

    /* 1.10: the banner while the folder cannot be used; gone when a pass completes. */
    new_device(&dev, "shown-mode");
    core = start(&dev);
    wp_fake_folder_find(&dev, ROOT)->available = false;
    vec_check(wp_thirty_seconds_passed(core) == WP_OK && show(core).unavailable, NULL, "1.10",
              "no banner while the folder is unavailable");
    wp_fake_folder_find(&dev, ROOT)->available = true;
    vec_check(wp_thirty_seconds_passed(core) == WP_OK && !show(core).unavailable, NULL, "1.10",
              "the banner stays after the folder came back");
    wp_close(core);
    end_device(&dev);
}

/* ---- wp_test_apply_line, wp_test_value, wp_test_fail_cache --------------------------- */

static void test_apply_line_and_values(void)
{
    wp_fake dev;
    new_device(&dev, "apply");
    wp_core *core = start(&dev);
    uint8_t line[1200];
    bool valid = false;
    size_t n = make_line(line, sizeof line, T, 3, OTHER, "t0000000000000001", "len", "\"long\"");
    vec_check(wp_test_apply_line(core, line, n, &valid) == WP_OK && valid, NULL, "1.5",
              "a valid line was not applied");
    /* 1.6: a value that is not allowed stays in the cache as it is; the effective value is the
       default. */
    vec_check(entry_is(core, "t0000000000000001", "len", T, 3, OTHER, "\"long\""), NULL, "1.6",
              "a value that is not allowed was not kept as it is");
    vec_check(value_is(core, "t0000000000000001", "len", "0"), NULL, "1.6",
              "the effective value of a field with a disallowed value is not its default");
    /* Equal stamps: the greater bytes of the value's JSON text win (1.5): 45 over "long", not 1 over 45. */
    n = make_line(line, sizeof line, T, 3, OTHER, "t0000000000000001", "len", "45");
    vec_check(wp_test_apply_line(core, line, n, &valid) == WP_OK && valid, NULL, "1.5",
              "the second line was not valid");
    vec_check(entry_is(core, "t0000000000000001", "len", T, 3, OTHER, "45") &&
                  value_is(core, "t0000000000000001", "len", "45"),
              NULL, "1.5", "an equal stamp with greater value bytes did not replace the entry");
    n = make_line(line, sizeof line, T, 3, OTHER, "t0000000000000001", "len", "1");
    vec_check(wp_test_apply_line(core, line, n, &valid) == WP_OK && valid &&
                  entry_is(core, "t0000000000000001", "len", T, 3, OTHER, "45"),
              NULL, "1.5", "an equal stamp with smaller value bytes replaced the entry");
    n = make_line(line, sizeof line, T, 3, "00000000000000cc", "t0000000000000001", "len", "40");
    vec_check(wp_test_apply_line(core, line, n, &valid) == WP_OK && valid &&
                  entry_is(core, "t0000000000000001", "len", T, 3, "00000000000000cc", "40") &&
                  value_is(core, "t0000000000000001", "len", "40"),
              NULL, "1.5", "the larger install id did not win");
    /* The defaults of section 2, as JSON text. */
    vec_check(value_is(core, "t0000000000000001", "title", "\"\"") &&
                  value_is(core, "t0000000000000001", "done", "null") &&
                  value_is(core, "t0000000000000001", "deleted", "false") &&
                  value_is(core, "settings", "budget", "[480,480,480,480,480,480,480]"),
              NULL, "1.6", "a default value");
    /* Unknown fields are kept like any other. */
    n = make_line(line, sizeof line, T + 1, 0, OTHER, "t0000000000000002", "future",
                  "{\"a\": [1]}");
    vec_check(wp_test_apply_line(core, line, n, &valid) == WP_OK && valid &&
                  entry_is(core, "t0000000000000002", "future", T + 1, 0, OTHER, "{\"a\": [1]}"),
              NULL, "1.6", "an unknown field was not stored");
    /* Invalid lines: no entry, *valid false, status OK (1.3). */
    uint8_t bad[1200];
    memcpy(bad, line, n);
    bad[2] ^= 1;
    valid = true;
    vec_check(wp_test_apply_line(core, bad, n, &valid) == WP_OK && !valid, NULL, "1.3",
              "a line with a wrong checksum was valid");
    valid = true;
    vec_check(wp_test_apply_line(core, line, n - 1, &valid) == WP_OK && !valid, NULL, "1.3",
              "a line without its newline was valid");
    valid = true;
    vec_check(wp_test_apply_line(core, (const uint8_t *)"\n", 1, &valid) == WP_OK && !valid, NULL,
              "1.3", "an empty line was valid");
    size_t count = entry_count(core);
    vec_check(count == 2, NULL, "1.5", "%zu entries, expected 2", count);
    int64_t l, c;
    vec_check(wp_test_newest_lc(core, &l, &c) == WP_OK && l == T + 1 && c == 0, NULL, "1.11",
              "(L, C): %" PRId64 " %" PRId64, l, c);
    wp_close(core);
    end_device(&dev);

    /* An empty cache gives (0, 0) (1.11). */
    new_device(&dev, "apply-empty");
    core = start(&dev);
    vec_check(wp_test_newest_lc(core, &l, &c) == WP_OK && l == 0 && c == 0 &&
                  entry_count(core) == 0,
              NULL, "1.11", "an empty cache: (%" PRId64 ", %" PRId64 ")", l, c);
    vec_check(!has_entry(core, "t0000000000000001", "len"), NULL, "1.5", "an entry of nothing");
    wp_close(core);
    end_device(&dev);
}

static void test_cache_error_in_apply_line(void)
{
    /* 1.9: a cache transaction that fails deletes the cache and a read pass rebuilds it from the
       logs; the line that met the error is not applied. */
    wp_fake dev;
    new_device(&dev, "apply-fail");
    deliver_line(&dev, OTHER ".log", T - 9, 0, OTHER, "t0000000000000007", "len", "15");
    wp_core *core = start(&dev);
    vec_check(entry_is(core, "t0000000000000007", "len", T - 9, 0, OTHER, "15"), NULL, "1.9",
              "setup: the log was not read");
    wp_test_fail_cache(core, 0, 1);
    uint8_t line[1200];
    size_t n = make_line(line, sizeof line, T, 0, OTHER, "t0000000000000008", "len", "20");
    bool valid = false;
    wp_status s = wp_test_apply_line(core, line, n, &valid);
    vec_check(s == WP_OK, NULL, "1.9", "a cache error in apply_line: status %d", (int)s);
    vec_check(entry_is(core, "t0000000000000007", "len", T - 9, 0, OTHER, "15"), NULL, "1.9",
              "the cache was not rebuilt from the logs after a cache error");
    vec_check(!has_entry(core, "t0000000000000008", "len"), NULL, "1.9",
              "the line that met the cache error was applied");
    vec_check(show(core).damaged == NULL && show(core).status == WP_OK, NULL, "1.9",
              "the rebuilt cache shows damaged lines");
    /* (0, 0) ends the faults: the next line is applied. */
    n = make_line(line, sizeof line, T, 0, OTHER, "t0000000000000008", "len", "20");
    vec_check(wp_test_apply_line(core, line, n, &valid) == WP_OK && valid &&
                  has_entry(core, "t0000000000000008", "len"),
              NULL, "1.5", "a line after the fault ran out");

    /* good, failing: after `good` transactions the next `failing` fail; (0, 0) ends it. */
    wp_test_fail_cache(core, 1, 1);
    n = make_line(line, sizeof line, T + 5, 0, OTHER, "t0000000000000008", "len", "21");
    vec_check(wp_test_apply_line(core, line, n, &valid) == WP_OK && valid &&
                  entry_is(core, "t0000000000000008", "len", T + 5, 0, OTHER, "21"),
              NULL, "1.9", "the transaction before the failing one did not succeed");
    n = make_line(line, sizeof line, T + 6, 0, OTHER, "t0000000000000008", "len", "22");
    vec_check(wp_test_apply_line(core, line, n, &valid) == WP_OK &&
                  entry_is(core, "t0000000000000008", "len", T + 5, 0, OTHER, "21") == false,
              NULL, "1.9", "the failing transaction changed the cache instead of rebuilding it");
    wp_test_fail_cache(core, 0, 5);
    wp_test_fail_cache(core, 0, 0);
    n = make_line(line, sizeof line, T + 7, 0, OTHER, "t0000000000000008", "len", "23");
    vec_check(wp_test_apply_line(core, line, n, &valid) == WP_OK && valid &&
                  entry_is(core, "t0000000000000008", "len", T + 7, 0, OTHER, "23"),
              NULL, "1.9", "(0, 0) did not end the faults");
    wp_close(core);
    end_device(&dev);
}

/* ---- wp_test_clone --------------------------------------------------------------------- */

static void copy_folder(wp_fake *from, wp_fake *to)
{
    wp_fake_folder *src = wp_fake_folder_find(from, ROOT);
    wp_fake_folder *dst = wp_fake_mkdir(to, ROOT);
    for (size_t i = 0; i < src->count; i++)
        if (src->files[i]->exists)
            wp_fake_deliver(dst, src->files[i]->name, src->files[i]->data, src->files[i]->len);
}

static void test_clone(void)
{
    wp_fake dev, dev2;
    new_device(&dev, "clone");
    deliver_line(&dev, OTHER ".log", T - 9, 0, OTHER, "t0000000000000007", "len", "15");
    wp_core *core = start(&dev);
    const char *o = NULL;
    vec_check(wp_test_edit(core, "[[\"t0000000000000001\",\"title\",\"Mine\"]]", &o) == WP_OK &&
                  o && strcmp(o, "written") == 0,
              NULL, "1.12", "setup: the edit");

    /* The copy has the host of `dev2`, a copy of the folder, no lock taken and no log read. */
    new_device(&dev2, "clone2");
    copy_folder(&dev, &dev2);
    wp_core *copy = NULL;
    wp_status s = wp_test_clone(core, wp_fake_host(&dev2), &copy);
    vec_check(s == WP_OK && copy != NULL, NULL, "1.9", "wp_test_clone: status %d", (int)s);
    vec_check(dev2.calls[WP_FAKE_CALL_TAKE_LOCK] == 0 && !dev2.locked, NULL, "1.13",
              "the copy took the lock");
    vec_check(dev2.calls[WP_FAKE_CALL_LIST] == 0 && dev2.calls[WP_FAKE_CALL_READ] == 0 &&
                  dev2.calls[WP_FAKE_CALL_APPEND] == 0 && dev2.calls[WP_FAKE_CALL_GET] == 0,
              NULL, "1.9", "the copy read the folder or private storage (%lu list, %lu read)",
              dev2.calls[WP_FAKE_CALL_LIST], dev2.calls[WP_FAKE_CALL_READ]);
    vec_check(wp_fake_cache_exists(&dev2) && entry_count(copy) == entry_count(core) &&
                  entry_is(copy, "t0000000000000001", "title", T, 0, ME, "\"Mine\"") &&
                  entry_is(copy, "t0000000000000007", "len", T - 9, 0, OTHER, "15"),
              NULL, "1.5", "the copy's cache is not a copy of the cache");

    /* Independent: an edit of the copy appends to the copy's folder, not the original's. */
    size_t own = file_len(&dev, ME ".log");
    vec_check(wp_test_edit(copy, "[[\"t0000000000000001\",\"len\",50]]", &o) == WP_OK && o &&
                  strcmp(o, "written") == 0,
              NULL, "1.12", "an edit on the copy");
    vec_check(file_len(&dev, ME ".log") == own && file_len(&dev2, ME ".log") > own &&
                  has_entry(copy, "t0000000000000001", "len") &&
                  !has_entry(core, "t0000000000000001", "len"),
              NULL, "1.12", "the copy and the original are not independent");
    vec_check(wp_test_edit(core, "[[\"t0000000000000001\",\"prio\",2]]", &o) == WP_OK &&
                  has_entry(core, "t0000000000000001", "prio") &&
                  !has_entry(copy, "t0000000000000001", "prio"),
              NULL, "1.12", "an edit on the original reached the copy");
    /* The copy's edit has the stamp after what it had: the install id and the counters are copied. */
    int64_t l, c;
    vec_check(wp_test_newest_lc(copy, &l, &c) == WP_OK && l == T && c == 1, NULL, "1.12",
              "the copy's stamps: %" PRId64 " %" PRId64, l, c);
    wp_close(core);
    wp_close(copy);
    end_device(&dev);
    end_device(&dev2);

    /* Many copies from one core, as the replays make them (the clones config): no leak. */
    new_device(&dev, "clones");
    core = start(&dev);
    for (int i = 0; i < 40; i++) {
        new_device(&dev2, "clones-n");
        copy_folder(&dev, &dev2);
        copy = NULL;
        s = wp_test_clone(core, wp_fake_host(&dev2), &copy);
        vec_check(s == WP_OK && copy, NULL, "1.9", "clone %d: status %d", i, (int)s);
        if (copy) {
            char json[64];
            snprintf(json, sizeof json, "[[\"t0000000000000001\",\"len\",%d]]", i + 1);
            vec_check(wp_test_edit(copy, json, &o) == WP_OK, NULL, "1.12", "an edit on copy %d", i);
            wp_close(copy);
        }
        end_device(&dev2);
    }
    vec_check(entry_count(core) == 0, NULL, "1.9", "a copy's edit reached the original");
    wp_close(core);
    end_device(&dev);
}

/* ---- A rebuild that runs out of memory (1.9), the host's text, wp_test_entry ----------- */

/* 1.9: out of memory while the cache is remade leaves no cache and the rebuild due: the next
   call remakes it, it does not use a NULL cache. */
static void test_rebuild_out_of_memory(void)
{
    bool hit = false;
    for (long k = 0; k < 200; k++) {
        wp_fake dev;
        new_device(&dev, "rebuild-nomem");
        deliver_line(&dev, OTHER ".log", T - 9, 0, OTHER, "t0000000000000007", "len", "15");
        wp_core *core = start(&dev);
        wp_test_fail_cache(core, 0, 1);
        uint8_t line[1200];
        size_t n = make_line(line, sizeof line, T, 0, OTHER, "t0000000000000008", "len", "20");
        bool valid = false;
        wp_buf_fail_after(k);
        wp_status s = wp_test_apply_line(core, line, n, &valid);
        wp_buf_fail_after(-1);
        if (s == WP_NO_MEMORY)
            wp_test_fail_cache(core, 0, 0); /* a fault the failed rebuild left over */
        if (s == WP_NO_MEMORY && !hit) {
            hit = true;
            /* Each kind of next call: a read pass, an entry, an edit. */
            wp_status r = wp_folder_changed(core);
            vec_check(r == WP_OK, NULL, "1.9", "k=%ld: the read pass after the failed rebuild: %d",
                      k, (int)r);
            vec_check(entry_is(core, "t0000000000000007", "len", T - 9, 0, OTHER, "15"), NULL,
                      "1.9", "k=%ld: the rebuild was not made by the next call", k);
        } else if (s == WP_NO_MEMORY) {
            /* An entry call right away (the cache may be only partly rebuilt: no crash), then
               a read pass, then the entry is there. */
            bool found = true;
            int64_t l, c;
            char d[17];
            const uint8_t *v;
            size_t vl;
            vec_check(wp_test_entry(core, "t0000000000000007", "len", &found, &l, &c, d, &v, &vl) ==
                          WP_OK,
                      NULL, "1.9", "k=%ld: wp_test_entry after the failed rebuild", k);
            vec_check(wp_folder_changed(core) == WP_OK &&
                          entry_is(core, "t0000000000000007", "len", T - 9, 0, OTHER, "15"),
                      NULL, "1.9", "k=%ld: the entry is not there after a read pass", k);
            const char *o = NULL;
            wp_status es = wp_test_edit(core, "[[\"t0000000000000001\",\"len\",1]]", &o);
            vec_check(es == WP_OK && o && (strcmp(o, "written") == 0 || strcmp(o, "rebuilt") == 0),
                      NULL, "1.12",
                      "k=%ld: an edit after the failed rebuild: status %d, outcome %s", k, (int)es,
                      o ? o : "(none)");
        }
        wp_close(core);
        end_device(&dev);
    }
    vec_check(hit, NULL, "1.9", "no allocation failure hit the rebuild of the cache");
}

/* 1.9, 1.10: in "Folder unavailable" mode a rebuild is not run at once. */
static void test_rebuild_in_unavailable_mode(void)
{
    wp_fake dev;
    new_device(&dev, "rebuild-mode");
    deliver_line(&dev, OTHER ".log", T - 9, 0, OTHER, "t0000000000000007", "len", "15");
    wp_core *core = start(&dev);
    wp_fake_folder *f = wp_fake_folder_find(&dev, ROOT);
    f->available = false;
    wp_thirty_seconds_passed(core);
    vec_check(show(core).unavailable, NULL, "1.10", "setup: not in the mode");
    f->available = true; /* back, but no attempt has run yet */
    unsigned long lists = dev.calls[WP_FAKE_CALL_LIST];
    wp_test_fail_cache(core, 0, 1);
    uint8_t line[1200];
    size_t n = make_line(line, sizeof line, T, 0, OTHER, "t0000000000000008", "len", "20");
    bool valid = false;
    vec_check(wp_test_apply_line(core, line, n, &valid) == WP_OK, NULL, "1.9", "apply_line");
    vec_check(dev.calls[WP_FAKE_CALL_LIST] == lists && show(core).unavailable, NULL, "1.9",
              "the rebuild ran in the mode (%lu list calls)", dev.calls[WP_FAKE_CALL_LIST] - lists);
    vec_check(!has_entry(core, "t0000000000000007", "len"), NULL, "1.9",
              "the cache was rebuilt before the next attempt");
    wp_thirty_seconds_passed(core); /* the attempt: its pass is the rebuild */
    vec_check(!show(core).unavailable &&
                  entry_is(core, "t0000000000000007", "len", T - 9, 0, OTHER, "15"),
              NULL, "1.10", "the attempt did not rebuild the cache");
    wp_close(core);
    end_device(&dev);
}

static char *heap_copy(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (!p)
        vec_die("out of memory");
    return memcpy(p, s, n);
}

/* waypoint.h: "The host is copied": strings the host frees after wp_open or wp_test_clone are
   not used again (ASan sees it when they are). */
static void test_host_text_is_copied(void)
{
    wp_fake dev;
    new_device(&dev, "host-copy");
    deliver_line(&dev, OTHER ".log", T - 9, 0, OTHER, "t0000000000000007", "len", "15");
    wp_host h = *wp_fake_host(&dev);
    char *cache = heap_copy(h.private_storage.cache_path);
    char *folder = heap_copy(h.private_storage.default_folder);
    if (!cache || !folder)
        vec_die("out of memory");
    h.private_storage.cache_path = cache;
    h.private_storage.default_folder = folder;
    wp_core *core = NULL;
    wp_status s = wp_open(&h, &core);
    vec_check(s == WP_OK && core, NULL, "1.8", "wp_open: %d", (int)s);
    char *cache2 = heap_copy(cache);
    char *folder2 = heap_copy(folder);
    if (!cache2 || !folder2)
        vec_die("out of memory");
    wp_host h2 = h;
    h2.private_storage.cache_path = cache2;
    h2.private_storage.default_folder = folder2;
    wp_core *copy = NULL;
    vec_check(wp_test_clone(core, &h2, &copy) == WP_OK && copy, NULL, "1.9", "wp_test_clone");
    memset(cache2, 'x', strlen(cache2));
    memset(folder2, 'x', strlen(folder2));
    free(cache2);
    free(folder2);
    wp_close(copy);
    memset(cache, 'x', strlen(cache));
    memset(folder, 'x', strlen(folder));
    free(cache);
    free(folder);
    /* Uses cache_path (the rebuild) and default_folder (the attempt of the mode). */
    wp_test_fail_cache(core, 0, 1);
    uint8_t line[1200];
    size_t n = make_line(line, sizeof line, T, 0, OTHER, "t0000000000000008", "len", "20");
    bool valid = false;
    vec_check(wp_test_apply_line(core, line, n, &valid) == WP_OK &&
                  entry_is(core, "t0000000000000007", "len", T - 9, 0, OTHER, "15"),
              NULL, "1.9", "the rebuild with the copied cache_path");
    wp_fake_folder *f = wp_fake_folder_find(&dev, ROOT);
    f->available = false;
    wp_thirty_seconds_passed(core);
    f->available = true;
    wp_thirty_seconds_passed(core);
    vec_check(!show(core).unavailable, NULL, "1.10", "the attempt with the copied default_folder");
    wp_close(core);
    end_device(&dev);
}

/* A cache error met by wp_test_entry is not an answer: *found is false (never WP_OK with *found
   unset) and the cache is remade.  The error comes from the cache file being spoiled under the open core. */
static void test_entry_cache_error(void)
{
    wp_fake dev;
    new_device(&dev, "entry-fail");
    deliver_line(&dev, OTHER ".log", T - 9, 0, OTHER, "t0000000000000007", "len", "15");
    wp_core *core = start(&dev);
    sqlite3 *db = NULL;
    vec_check(sqlite3_open_v2(dev.cache_path, &db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK &&
                  sqlite3_exec(db, "DROP TABLE entries", NULL, NULL, NULL) == SQLITE_OK,
              NULL, "H11", "setup: the table of the cache cannot be dropped");
    sqlite3_close(db);
    bool found = true;
    int64_t l = -1, c = -1;
    char d[17] = "";
    const uint8_t *v = NULL;
    size_t vl = 0;
    wp_status s = wp_test_entry(core, "t0000000000000007", "len", &found, &l, &c, d, &v, &vl);
    vec_check(s == WP_OK, NULL, "1.9", "wp_test_entry on a spoiled cache: %d", (int)s);
    vec_check(!found, NULL, "1.9", "wp_test_entry on a spoiled cache: found %d", (int)found);
    vec_check(entry_is(core, "t0000000000000007", "len", T - 9, 0, OTHER, "15"), NULL, "1.9",
              "the spoiled cache was not rebuilt");
    wp_close(core);
    end_device(&dev);
}

/* ---- main ---------------------------------------------------------------------------- */

#ifdef WP_HAS_M4_ENTRIES
/* ---- WO-4.08: wp_test_day, wp_test_offers, wp_test_undo_offered, wp_test_user_action ------------ */

#define PATH4 "/private/logs"
#define A4 "t00000000000000a1"
#define B4 "t00000000000000a2"
#define C4 "t00000000000000a3"
#define D4 "t00000000000000b1"
#define DAY4 "2027-01-15" /* the day of the fake clock: a Friday */
#define TOMORROW4 "2027-01-16"
#define NOW4 ((int64_t)1800000000000)

typedef struct e4 {
    wp_fake dev;
    wp_core *core;
    bool open;
    uint8_t *other; /* the other writer's log as delivered */
    size_t other_len;
} e4;

static uint8_t *e4_unhex(const char *s, size_t *len)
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

/* The lines of `hex` (joined by ';') appended to *data. */
static void e4_lines(uint8_t **data, size_t *len, const char *hex)
{
    if (strcmp(hex, "-") == 0)
        return;
    char *copy = malloc(strlen(hex) + 1);
    if (!copy)
        vec_die("out of memory");
    strcpy(copy, hex);
    for (char *p = copy; p;) {
        char *next = strchr(p, ';');
        if (next)
            *next++ = '\0';
        size_t n;
        uint8_t *line = e4_unhex(p, &n);
        *data = realloc(*data, *len + n + 1);
        if (!*data)
            vec_die("out of memory");
        memcpy(*data + *len, line, n);
        *len += n;
        free(line);
        p = next;
    }
    free(copy);
}

static void e4_clear_forced(wp_fake *dev)
{
    for (size_t i = 0; i < dev->forced_count; i++)
        free(dev->forced[i].data);
    dev->forced_count = 0;
}

static wp_fake_file *e4_own(e4 *q)
{
    wp_fake_folder *d = wp_fake_folder_find(&q->dev, PATH4);
    return d ? wp_fake_file_find(d, "00000000000000aa.log") : NULL;
}

static size_t e4_own_len(e4 *q)
{
    wp_fake_file *f = e4_own(q);
    return f && f->exists ? f->len : 0;
}

/* What the own log gained since `from`, as hex ("-" for nothing). */
static char *e4_tail(e4 *q, size_t from)
{
    wp_fake_file *f = e4_own(q);
    size_t n = f && f->exists ? f->len - from : 0;
    char *out = malloc(2 * n + 2);
    if (!out)
        vec_die("out of memory");
    if (n == 0) {
        strcpy(out, "-");
        return out;
    }
    for (size_t i = 0; i < n; i++)
        snprintf(out + 2 * i, 3, "%02x", f->data[from + i]);
    return out;
}

static unsigned long e4_calls(const wp_fake *dev)
{
    unsigned long n = 0;
    for (int i = 0; i < WP_FAKE_CALL_COUNT; i++)
        n += dev->calls[i];
    return n;
}

static void e4_open(e4 *q, const char *own_hex, const char *lines_hex, int64_t now)
{
    static long serial;
    memset(q, 0, sizeof *q);
    char path[4096];
    snprintf(path, sizeof path, "%s/test_entries4-%ld.sqlite", g_dir, serial++);
    wp_fake_init(&q->dev, path, 1);
    q->dev.now_ms = now;
    wp_fake_put(&q->dev, WP_KEY_INSTALL_ID, (const uint8_t *)"00000000000000aa", 16);
    wp_fake_folder *d = wp_fake_mkdir(&q->dev, PATH4);
    e4_lines(&q->other, &q->other_len, lines_hex);
    if (q->other_len)
        wp_fake_deliver(d, "00000000000000bb.log", q->other, q->other_len);
    if (strcmp(own_hex, "-") != 0) {
        uint8_t *own = NULL;
        size_t n = 0;
        e4_lines(&own, &n, own_hex);
        wp_fake_deliver(d, "00000000000000aa.log", own, n);
        free(own);
    }
    if (wp_open(wp_fake_host(&q->dev), &q->core) != WP_OK || !q->core)
        vec_die("wp_open failed on a fresh device");
    q->open = true;
}

static void e4_close(e4 *q)
{
    if (q->open)
        wp_close(q->core);
    q->open = false;
    e4_clear_forced(&q->dev);
    free(q->other);
    q->other = NULL;
    wp_fake_cache_delete(&q->dev);
    wp_fake_free(&q->dev);
}

static wp_day e4_day(const char *text)
{
    wp_day d;
    memset(&d, 0, sizeof d);
    if (strlen(text) > sizeof d.text) /* sizeof d.text bytes: no NUL, an invalid day */
        vec_die("bad day %s", text);
    memcpy(d.text, text, strlen(text));
    return d;
}

static wp_id e4_id(const char *text)
{
    wp_id id;
    memset(&id, 0, sizeof id);
    if (strlen(text) != 17)
        vec_die("bad id %s", text);
    memcpy(id.text, text, 17);
    return id;
}

static wp_undo_field e4_field(const char *name)
{
    return strcmp(name, "place") == 0 ? WP_UNDO_PLACE
           : strcmp(name, "len") == 0 ? WP_UNDO_LENGTH
           : strcmp(name, "seg") == 0 ? WP_UNDO_SEGMENT
                                      : WP_UNDO_DELETED;
}

typedef struct offers_out {
    char text[2048];
} offers_out;

static void e4_offer_cb(void *arg, wp_id task, bool blue)
{
    offers_out *o = arg;
    size_t n = strlen(o->text);
    snprintf(o->text + n, sizeof o->text - n, "%s%s:%d", n ? ";" : "", task.text, (int)blue);
}

/* The rows of entries4.tsv (the reference App through the methods of harness/sim/adapter.py, with
   the same clock, logs and forced random bytes):
     seq N LINES OWN NOW0 UI                a device, the other writer's log, the own log, the clock
     act NAME ARGS NOW FORCE DELTA DRAWS RESULT
                                            wp_test_user_action NAME with the JSON array ARGS (hex),
                                            the clock NOW, the 8 bytes FORCE; the bytes the own log
                                            gained, the calls of random.bytes, *result_json (hex)
     day DAY NOW FREE LINE AMBER            wp_test_day
     offers DAY NOW LIST                    wp_test_offers: "task:blue" joined by ';', or "-"
     undo_offered TASK FIELD NOW 0|1        wp_test_undo_offered
     end */
static void e4_replay(vec_file *v, long *rows)
{
    static e4 q;
    e4_open(&q, vec_str(v, 3), vec_str(v, 2), vec_int(v, 4));
    wp_core *core = q.core;
    while (vec_next(v)) {
        const char *op = vec_str(v, 0);
        if (strcmp(op, "end") == 0)
            break;
        (*rows)++;
        if (strcmp(op, "act") == 0) {
            size_t an, fn, rn;
            uint8_t *args = e4_unhex(vec_str(v, 2), &an);
            uint8_t *force = e4_unhex(vec_str(v, 4), &fn);
            uint8_t *want = e4_unhex(vec_str(v, 7), &rn);
            char *args_z = malloc(an + 1);
            if (!args_z)
                vec_die("out of memory");
            memcpy(args_z, args, an);
            args_z[an] = '\0';
            q.dev.now_ms = vec_int(v, 3);
            e4_clear_forced(&q.dev);
            wp_fake_force(&q.dev, force, fn);
            size_t before = e4_own_len(&q);
            unsigned long draws = q.dev.calls[WP_FAKE_CALL_BYTES];
            const char *result = NULL;
            wp_status st = wp_test_user_action(core, vec_str(v, 1), args_z, &result);
            vec_check(st == WP_OK, v, "3.1", "wp_test_user_action(%s, %s) gave status %d",
                      vec_str(v, 1), args_z, (int)st);
            char *tail = e4_tail(&q, before);
            vec_check(strcmp(tail, vec_str(v, 5)) == 0, v, "1.12",
                      "%s %s: the own log gained %s, want %s", vec_str(v, 1), args_z, tail,
                      vec_str(v, 5));
            free(tail);
            vec_check(q.dev.calls[WP_FAKE_CALL_BYTES] - draws == (unsigned long)vec_int(v, 6), v,
                      "3.2", "%s %s drew %lu times, want %s", vec_str(v, 1), args_z,
                      q.dev.calls[WP_FAKE_CALL_BYTES] - draws, vec_str(v, 6));
            vec_check(result != NULL && strlen(result) == rn && memcmp(result, want, rn) == 0, v,
                      "3.2", "%s %s: *result_json is %s, want %.*s", vec_str(v, 1), args_z,
                      result ? result : "(NULL)", (int)rn, (const char *)want);
            free(args);
            free(args_z);
            free(force);
            free(want);
        } else if (strcmp(op, "day") == 0) {
            q.dev.now_ms = vec_int(v, 2);
            int64_t free_min = 12345;
            const char *line = NULL;
            bool amber = false;
            wp_status st = wp_test_day(core, e4_day(vec_str(v, 1)), &free_min, &line, &amber);
            size_t ln;
            uint8_t *want = e4_unhex(vec_str(v, 4), &ln);
            vec_check(st == WP_OK, v, "5.2", "wp_test_day(%s) gave status %d", vec_str(v, 1),
                      (int)st);
            vec_check(st != WP_OK || free_min == vec_int(v, 3), v, "5.1",
                      "wp_test_day(%s): free is %lld, want %s", vec_str(v, 1), (long long)free_min,
                      vec_str(v, 3));
            vec_check(st != WP_OK || (line && strlen(line) == ln && memcmp(line, want, ln) == 0), v,
                      "5.2", "wp_test_day(%s): the line is %s, want %.*s", vec_str(v, 1),
                      line ? line : "(NULL)", (int)ln, (const char *)want);
            vec_check(st != WP_OK || amber == (strcmp(vec_str(v, 5), "1") == 0), v, "5.2",
                      "wp_test_day(%s): amber is %d, want %s", vec_str(v, 1), (int)amber,
                      vec_str(v, 5));
            free(want);
        } else if (strcmp(op, "offers") == 0) {
            q.dev.now_ms = vec_int(v, 2);
            offers_out out = {{0}};
            wp_status st = wp_test_offers(core, e4_day(vec_str(v, 1)), e4_offer_cb, &out);
            vec_check(st == WP_OK, v, "5.3", "wp_test_offers(%s) gave status %d", vec_str(v, 1),
                      (int)st);
            vec_check(strcmp(out.text[0] ? out.text : "-", vec_str(v, 3)) == 0, v, "5.5",
                      "wp_test_offers(%s) gave %s, want %s", vec_str(v, 1),
                      out.text[0] ? out.text : "-", vec_str(v, 3));
        } else if (strcmp(op, "undo_offered") == 0) {
            q.dev.now_ms = vec_int(v, 3);
            bool offered = !(strcmp(vec_str(v, 4), "1") == 0);
            wp_status st =
                wp_test_undo_offered(core, e4_id(vec_str(v, 1)), e4_field(vec_str(v, 2)), &offered);
            vec_check(st == WP_OK && offered == (strcmp(vec_str(v, 4), "1") == 0), v, "7.2",
                      "wp_test_undo_offered(%s, %s): status %d, offered %d, want %s", vec_str(v, 1),
                      vec_str(v, 2), (int)st, (int)offered, vec_str(v, 4));
        } else {
            vec_die("%s:%ld: unknown row %s", v->path, v->number, op);
        }
    }
    e4_close(&q);
}

/* A device with the state of the direct checks: A (60), B (60), C (30 minutes) on today, a Friday
   whose budget is 100 (over: all three are offered), D (30) on Saturday; the other writer's log. */
static void e4_fixture(e4 *q)
{
    uint8_t buf[4096];
    char json[2048];
    int n = snprintf(
        json, sizeof json,
        "{\"l\":10,\"c\":1,\"d\":\"00000000000000bb\",\"w\":["
        "[\"settings\",\"budget\",[480,480,480,480,100,480,480]],"
        "[\"" A4 "\",\"title\",\"Alpha\"],[\"" A4 "\",\"len\",60],"
        "[\"" A4 "\",\"place\",{\"day\":\"" DAY4 "\",\"part\":0,\"start\":null,\"at\":5}],"
        "[\"" B4 "\",\"title\",\"Beta\"],[\"" B4 "\",\"len\",60],"
        "[\"" B4 "\",\"place\",{\"day\":\"" DAY4 "\",\"part\":1,\"start\":null,\"at\":5}],"
        "[\"" C4 "\",\"title\",\"Gamma\"],[\"" C4 "\",\"len\",30],"
        "[\"" C4 "\",\"place\",{\"day\":\"" DAY4 "\",\"part\":2,\"start\":null,\"at\":5}],"
        "[\"" D4 "\",\"title\",\"Delta\"],[\"" D4 "\",\"len\",30],"
        "[\"" D4 "\",\"place\",{\"day\":\"" TOMORROW4 "\",\"part\":0,\"start\":null,\"at\":5}]]}");
    if (n < 0 || (size_t)n >= sizeof json)
        vec_die("line too long");
    int m = snprintf((char *)buf, sizeof buf, "%08x %s\n",
                     crc32_of((const uint8_t *)json, (size_t)n), json);
    char hex[2 * 4096 + 2];
    for (int i = 0; i < m; i++)
        snprintf(hex + 2 * i, 3, "%02x", buf[i]);
    e4_open(q, "-", hex, NOW4);
}

static wp_status e4_act(e4 *q, const char *name, const char *args, const char **result)
{
    return wp_test_user_action(q->core, name, args, result);
}

static void e4_setup(e4 *q)
{
    const char *r = NULL;
    vec_check(e4_act(q, "set_length", "[\"" A4 "\",45]", &r) == WP_OK && r &&
                  strcmp(r, "null") == 0,
              NULL, "7.1", "setup: set_length");
    vec_check(e4_act(q, "put_on_day", "[\"" C4 "\",\"" TOMORROW4 "\",1]", &r) == WP_OK, NULL, "7.1",
              "setup: put_on_day");
}

/* ---- invalid arguments, after an exit status -------------------------------------------------- */

typedef struct bad4 {
    e4 *q;
    unsigned long calls;
    size_t own;
    long n;
} bad4;

static void bad4_check(bad4 *b, const char *what, wp_status st)
{
    vec_check(st == WP_INVALID_ARGUMENT, NULL, "0.1", "%s gave status %d", what, (int)st);
    vec_check(e4_calls(&b->q->dev) == b->calls && e4_own_len(b->q) == b->own, NULL, "0.1",
              "%s did something (host calls %lu was %lu)", what, e4_calls(&b->q->dev), b->calls);
}
#define BAD4(expr) bad4_check(&b, #expr, (expr))

static void test_m4_invalid(void)
{
    static e4 q;
    e4_fixture(&q);
    e4_setup(&q);
    wp_core *core = q.core;
    bad4 b = {&q, e4_calls(&q.dev), e4_own_len(&q), 0};
    const char *r = "stale";
    static const char *const bad_days[] = {"2026-13-01", "2026-00-10", "2026-02-30", "2026-02-29",
                                           "1969-12-31", "0000-01-01", "2026-1-01",  "2026-12-8",
                                           "2026/12/08", "2026-12-0a", "",           "2026-12-08x"};
    for (size_t i = 0; i < sizeof bad_days / sizeof bad_days[0]; i++) {
        int64_t f = 0;
        const char *line;
        bool amber;
        wp_day d = e4_day(bad_days[i]);
        BAD4(wp_test_day(core, d, &f, &line, &amber));
        BAD4(wp_test_offers(core, d, e4_offer_cb, &(offers_out){{0}}));
    }
    /* An 11-byte day with no NUL. */
    wp_day full;
    memset(&full, '1', sizeof full);
    int64_t f = 0;
    const char *line;
    bool amber, offered;
    BAD4(wp_test_day(core, full, &f, &line, &amber));
    BAD4(wp_test_offers(core, full, e4_offer_cb, &(offers_out){{0}}));
    static const char *const bad_ids[] = {"",
                                          "s0000000000000001",
                                          "T0000000000000001",
                                          "t000000000000001",
                                          "t00000000000000001",
                                          "t0000000000000A01",
                                          "t00000000000000g1",
                                          "xxxxxxxxxxxxxxxxx"};
    for (size_t i = 0; i < sizeof bad_ids / sizeof bad_ids[0]; i++) {
        wp_id id;
        memset(&id, 0, sizeof id);
        memcpy(id.text, bad_ids[i], strlen(bad_ids[i]) < 18 ? strlen(bad_ids[i]) : 18);
        BAD4(wp_test_undo_offered(core, id, WP_UNDO_LENGTH, &offered));
    }
    static const int bad_fields[] = {-1, 3, 4, 99, 2000000000, -2000000000};
    for (size_t i = 0; i < sizeof bad_fields / sizeof bad_fields[0]; i++)
        BAD4(wp_test_undo_offered(core, e4_id(A4), (wp_undo_field)bad_fields[i], &offered));

    /* wp_test_user_action: the name, the text and the arguments. */
    BAD4(wp_test_user_action(core, NULL, "[]", &r));
    BAD4(wp_test_user_action(core, "tick", NULL, &r));
    static const char *const bad_names[] = {"",
                                            "nope",
                                            "Tick",
                                            "tick ",
                                            "edit",
                                            "undo_",
                                            "start",
                                            "stop",
                                            "Still_working",
                                            "stop_now ",
                                            "save_minutes_spent"};
    for (size_t i = 0; i < sizeof bad_names / sizeof bad_names[0]; i++)
        BAD4(wp_test_user_action(core, bad_names[i], "[]", &r));
    static const char *const not_array[] = {
        "",      "[",           "]", "null",          "{}",  "\"t\"",        "1", "[1,]", "[] x",
        "[1 2]", "[\"" A4 "\"", "x", "[\"" A4 "\"]]", "[,]", "[\"\\ud800\"]"};
    for (size_t i = 0; i < sizeof not_array / sizeof not_array[0]; i++)
        BAD4(wp_test_user_action(core, "tick", not_array[i], &r));
    struct {
        const char *name, *args;
    } bad[] = {
        {"tick", "[]"},
        {"start_timer", "[]"},
        {"start_timer", "[null]"},
        {"start_timer", "[\"s0000000000000001\"]"},
        {"stop_timer", "[1]"},
        {"still_working", "[null]"},
        {"stop_now", "[\"" A4 "\"]"},
        {"save_minutes", "[]"},
        {"save_minutes", "[\"5\"]"},
        {"save_minutes", "[1.5]"},
        {"save_minutes", "[1,2]"},
        {"tick", "[\"" A4 "\",\"" B4 "\"]"},
        {"tick", "[1]"},
        {"tick", "[null]"},
        {"tick", "[\"s0000000000000001\"]"}, /* a step id for a task */
        {"tick", "[\"t00000000000000A1\"]"},
        {"untick", "[]"},
        {"delete", "[1.5]"},
        {"put_on_todo", "[\"\"]"},
        {"set_length", "[\"" A4 "\"]"},
        {"set_length", "[\"" A4 "\",\"30\"]"},
        {"set_length", "[\"" A4 "\",1.5]"},
        {"set_length", "[\"" A4 "\",null]"},
        {"set_length", "[\"" A4 "\",true]"},
        {"set_length", "[\"" A4 "\",9007199254740992]"},
        {"set_length", "[\"" A4 "\",-9007199254740992]"},
        {"set_length", "[\"" A4 "\",99999999999999999999]"},
        {"set_length", "[30,\"" A4 "\"]"},
        {"set_title", "[\"" A4 "\"]"},
        {"set_title", "[\"" A4 "\",1]"},
        {"set_title", "[\"" A4 "\",null]"},
        {"set_icon", "[\"" A4 "\",1]"},
        {"set_priority", "[\"" A4 "\",\"2\"]"},
        {"set_priority", "[\"" A4 "\",4]"},
        {"set_priority", "[\"" A4 "\",-1]"},
        {"put_on_day", "[\"" A4 "\",\"2026-13-01\",1]"},
        {"put_on_day", "[\"" A4 "\",\"" DAY4 "\"]"},
        {"put_on_day", "[\"" A4 "\",\"" DAY4 "\",\"1\"]"},
        {"put_on_day", "[\"" A4 "\",\"" DAY4 "\",4]"},
        {"put_on_day", "[\"" A4 "\",\"" DAY4 "\",-1]"},
        {"put_on_day", "[\"" A4 "\",\"\",1]"},
        {"put_on_day", "[\"" A4 "\",\"1969-12-31\",1]"},
        {"set_start", "[\"" A4 "\"]"},
        {"set_start", "[\"" A4 "\",\"600\"]"},
        {"set_start", "[\"" A4 "\",1440]"},
        {"set_start", "[\"" A4 "\",-1]"},
        {"change_budget", "[1]"},
        {"change_budget", "[\"1\",30]"},
        {"change_budget", "[7,30]"},
        {"change_budget", "[100,30]"},
        {"change_budget", "[1,\"30\"]"},
        {"create_task", "[]"},
        {"create_task", "[\"x\"]"},
        {"create_task", "[\"x\",null]"},
        {"create_task", "[1,null,null]"},
        {"create_task", "[null,null,null]"},
        {"create_task", "[\"x\",\"2026-13-01\",1]"},
        {"create_task", "[\"x\",\"" DAY4 "\",4]"},
        {"create_task", "[\"x\",\"" DAY4 "\",\"1\"]"},
        {"create_task", "[\"x\",1,1]"},
        {"create_step", "[\"" A4 "\"]"},
        {"create_step", "[\"s0000000000000001\",\"x\"]"},
        {"create_step", "[\"" A4 "\",1]"},
        {"rename_step", "[\"" A4 "\",\"x\"]"}, /* a task id for a step */
        {"rename_step", "[\"s0000000000000001\"]"},
        {"tick_step", "[\"" A4 "\"]"},
        {"untick_step", "[]"},
        {"delete_step", "[\"s000000000000001\"]"},
        {"move_step", "[\"s0000000000000001\"]"},
        {"move_step", "[\"s0000000000000001\",\"" A4 "\"]"}, /* `before` is a step id too */
        {"move_step", "[\"s0000000000000001\",1]"},
        {"move_step", "[\"" A4 "\",null]"},
        {"move", "[\"" A4 "\"]"},
        {"move", "[\"" A4 "\",\"2026-13-01\"]"},
        {"move", "[\"" A4 "\",null]"},
        {"move", "[\"s0000000000000001\",\"" DAY4 "\"]"},
        {"undo", "[\"" A4 "\"]"},
        {"undo", "[\"" A4 "\",\"other\"]"},
        {"undo", "[\"" A4 "\",\"Len\"]"},
        {"undo", "[\"" A4 "\",1]"},
        {"undo", "[\"" A4 "\",\"len\",1]"},
        {"undo", "[\"s0000000000000001\",\"len\"]"},
        {"use_usual", "[\"" A4 "\"]"},
        {"use_usual", "[\"" A4 "\",1441]"},
        {"use_usual", "[\"" A4 "\",-1]"},
        {"use_usual", "[\"" A4 "\",\"30\"]"},
        {"keep_length", "[\"s0000000000000001\",30]"},
        {"keep_length", "[\"" A4 "\"]"},
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char what[160];
        snprintf(what, sizeof what, "wp_test_user_action(%s, %s)", bad[i].name, bad[i].args);
        bad4_check(&b, what, wp_test_user_action(core, bad[i].name, bad[i].args, &r));
    }
    vec_check(strcmp(r, "stale") == 0, NULL, "0.1", "an invalid call set *result_json");
    /* The core still works, and the state is as it was. */
    bool ok = false;
    vec_check(wp_test_undo_offered(core, e4_id(A4), WP_UNDO_LENGTH, &ok) == WP_OK && ok, NULL,
              "7.2", "after the invalid calls the slot is gone");
    e4_close(&q);
}

static void test_m4_after_exit(void)
{
    static const wp_status exits[] = {WP_EXIT_ALREADY_RUNNING, WP_EXIT_NO_LOCAL_DATA, WP_RESTART};
    static e4 q;
    for (size_t e = 0; e < sizeof exits / sizeof exits[0]; e++) {
        e4_fixture(&q);
        wp_core *core = q.core;
        core->store.exit = exits[e];
        unsigned long calls = e4_calls(&q.dev);
        size_t own = e4_own_len(&q);
        int64_t f = 5;
        const char *line = NULL, *r = NULL;
        bool amber = true, offered = true;
        vec_check(wp_test_day(core, e4_day(DAY4), &f, &line, &amber) == exits[e] && f == 5 &&
                      line == NULL && amber,
                  NULL, "1.9", "wp_test_day after exit %d", (int)exits[e]);
        vec_check(wp_test_offers(core, e4_day(DAY4), e4_offer_cb, &(offers_out){{0}}) == exits[e],
                  NULL, "1.9", "wp_test_offers after exit %d", (int)exits[e]);
        vec_check(wp_test_undo_offered(core, e4_id(A4), WP_UNDO_LENGTH, &offered) == exits[e] &&
                      offered,
                  NULL, "1.9", "wp_test_undo_offered after exit %d", (int)exits[e]);
        vec_check(wp_test_user_action(core, "set_length", "[\"" A4 "\",45]", &r) == exits[e] &&
                      r == NULL,
                  NULL, "1.9", "wp_test_user_action after exit %d", (int)exits[e]);
        /* Invalid arguments after an exit: the exit comes first (the order of requirement 1). */
        vec_check(wp_test_user_action(core, "nope", "[]", &r) == exits[e], NULL, "1.9",
                  "wp_test_user_action with a bad name after exit %d", (int)exits[e]);
        vec_check(e4_calls(&q.dev) == calls && e4_own_len(&q) == own, NULL, "1.9",
                  "an entry point did something after exit %d", (int)exits[e]);
        e4_close(&q);
    }
}

/* ---- every allocation failing in turn --------------------------------------------------------- */

typedef struct call4 {
    const char *name;
    const char *action, *args; /* a user action, or NULL: one of the three queries (`query`) */
    int query;                 /* 1 day, 2 offers, 3 undo_offered len, 4 undo_offered place */
    bool force;                /* force the id of create_task */
    bool fresh;                /* on the fixture as opened: the snapshot's first load */
} call4;

/* The call, and what it gave as text. */
static wp_status e4_call(e4 *q, const call4 *c, char *out, size_t cap)
{
    out[0] = '\0';
    if (c->action) {
        const char *r = NULL;
        wp_status st = wp_test_user_action(q->core, c->action, c->args, &r);
        if (st == WP_OK)
            snprintf(out, cap, "%s", r ? r : "(NULL)");
        return st;
    }
    switch (c->query) {
    case 1: {
        int64_t f = 0;
        const char *line = NULL;
        bool amber = false;
        wp_status st = wp_test_day(q->core, e4_day(DAY4), &f, &line, &amber);
        if (st == WP_OK)
            snprintf(out, cap, "%lld|%s|%d", (long long)f, line ? line : "(NULL)", (int)amber);
        return st;
    }
    case 2: {
        offers_out o = {{0}};
        wp_status st = wp_test_offers(q->core, e4_day(DAY4), e4_offer_cb, &o);
        if (st == WP_OK)
            snprintf(out, cap, "%s", o.text);
        return st;
    }
    default: {
        bool offered = false;
        wp_status st = wp_test_undo_offered(
            q->core, e4_id(A4), c->query == 3 ? WP_UNDO_LENGTH : WP_UNDO_PLACE, &offered);
        if (st == WP_OK)
            snprintf(out, cap, "%d", (int)offered);
        return st;
    }
    }
}

static void sweep4(const call4 *c)
{
    static e4 q;
    char clean[512], tail_clean[8192];
    e4_fixture(&q);
    if (!c->fresh)
        e4_setup(&q);
    size_t own = e4_own_len(&q);
    e4_clear_forced(&q.dev);
    if (c->force)
        wp_fake_force(&q.dev, (const uint8_t[]){1, 2, 3, 4, 5, 6, 7, 8}, 8);
    wp_status st = e4_call(&q, c, clean, sizeof clean);
    vec_check(st == WP_OK, NULL, "3.1", "%s: the clean run gave status %d", c->name, (int)st);
    char *t = e4_tail(&q, own);
    snprintf(tail_clean, sizeof tail_clean, "%s", t);
    free(t);
    e4_close(&q);
    bool done = false;
    for (long k = 0; k < 3000 && !done; k++) {
        char out[512];
        e4_fixture(&q);
        if (!c->fresh)
            e4_setup(&q);
        own = e4_own_len(&q);
        e4_clear_forced(&q.dev);
        if (c->force)
            wp_fake_force(&q.dev, (const uint8_t[]){1, 2, 3, 4, 5, 6, 7, 8}, 8);
        wp_buf_fail_after(k);
        st = e4_call(&q, c, out, sizeof out);
        wp_buf_fail_after(-1);
        vec_check(st == WP_OK || st == WP_NO_MEMORY, NULL, "0.1",
                  "%s: allocation %ld failing: status %d", c->name, k, (int)st);
        t = e4_tail(&q, own);
        if (st == WP_OK) {
            vec_check(strcmp(out, clean) == 0 && strcmp(t, tail_clean) == 0, NULL, "3.1",
                      "%s: allocation %ld failing but the call went well: gave %s, log %s", c->name,
                      k, out, t);
            done = true;
        } else {
            /* waypoint.h WP_NO_MEMORY: an edit that was made stays made. */
            vec_check(strcmp(t, "-") == 0 || strcmp(t, tail_clean) == 0, NULL, "0.1",
                      "%s: allocation %ld failing: the own log gained %s", c->name, k, t);
            /* The core stays usable: a read pass, and the same call again, give the answers. */
            vec_check(wp_folder_changed(q.core) == WP_OK, NULL, "1.12",
                      "%s: the read pass after allocation %ld failed", c->name, k);
            bool offered = false;
            vec_check(wp_test_undo_offered(q.core, e4_id(A4), WP_UNDO_LENGTH, &offered) == WP_OK,
                      NULL, "7.2", "%s: no answer after allocation %ld failed", c->name, k);
        }
        free(t);
        e4_close(&q);
    }
    vec_check(done, NULL, "0.1", "%s still fails with 3000 allocations allowed", c->name);
}

static void test_m4_out_of_memory(void)
{
    static const call4 calls[] = {
        {"wp_test_day", NULL, NULL, 1, false, false},
        {"wp_test_offers", NULL, NULL, 2, false, false},
        {"wp_test_undo_offered len", NULL, NULL, 3, false, false},
        {"wp_test_undo_offered place", NULL, NULL, 4, false, false},
        /* Right after the open: the call loads the items snapshot (items.c keeps it up to date
           by change after that, so the calls above may allocate nothing more). */
        {"wp_test_day first", NULL, NULL, 1, false, true},
        {"wp_test_offers first", NULL, NULL, 2, false, true},
        {"wp_test_undo_offered first", NULL, NULL, 3, false, true},
        {"set_length", "set_length", "[\"" B4 "\",15]", 0, false, false},
        {"create_task", "create_task", "[\"New\",\"" DAY4 "\",2]", 0, true, false},
        {"create_task on the To-do list", "create_task", "[\"New\",null,null]", 0, true, false},
        {"move", "move", "[\"" A4 "\",\"" DAY4 "\"]", 0, false, false},
        {"move of a task not offered", "move", "[\"" D4 "\",\"" DAY4 "\"]", 0, false, false},
        {"undo", "undo", "[\"" A4 "\",\"len\"]", 0, false, false},
        {"undo of the move", "undo", "[\"" C4 "\",\"place\"]", 0, false, false},
        {"undo without a slot", "undo", "[\"" B4 "\",\"len\"]", 0, false, false},
        {"put_on_day", "put_on_day", "[\"" B4 "\",\"" TOMORROW4 "\",3]", 0, false, false},
        {"delete", "delete", "[\"" B4 "\"]", 0, false, false},
        {"set_title with a NUL", "set_title", "[\"" B4 "\",\"a\\u0000b\"]", 0, false, false},
        {"change_budget", "change_budget", "[4,500]", 0, false, false},
        {"create_step", "create_step", "[\"" B4 "\",\"first\"]", 0, true, false},
    };
    for (size_t i = 0; i < sizeof calls / sizeof calls[0]; i++)
        sweep4(&calls[i]);
}

/* 3.2: create_task returns the id the forced random bytes give; 7.2: undo on offer after a
   change; the NUL of a title read by length, not strlen, and made a space (0.3). */
static void test_m4_direct(void)
{
    static e4 q;
    e4_fixture(&q);
    wp_core *core = q.core;
    const char *r = NULL;
    e4_clear_forced(&q.dev);
    wp_fake_force(&q.dev, (const uint8_t[]){0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11}, 8);
    vec_check(e4_act(&q, "create_task", "[\"Walk\",\"" DAY4 "\",1]", &r) == WP_OK && r &&
                  strcmp(r, "\"t0a0b0c0d0e0f1011\"") == 0,
              NULL, "3.2", "create_task returned %s", r ? r : "(NULL)");
    vec_check(e4_act(&q, "create_task", "[\"   \",null,null]", &r) == WP_OK && r &&
                  strcmp(r, "null") == 0,
              NULL, "3.2", "create_task with an empty text returned %s", r ? r : "(NULL)");
    bool offered = true;
    vec_check(wp_test_undo_offered(core, e4_id("t0a0b0c0d0e0f1011"), WP_UNDO_PLACE, &offered) ==
                      WP_OK &&
                  !offered,
              NULL, "7.1", "a created task has no place slot to undo");
    vec_check(e4_act(&q, "set_title", "[\"t0a0b0c0d0e0f1011\",\"a\\u0000b\"]", &r) == WP_OK, NULL,
              "3.3", "set_title with a NUL");
    const char *json = NULL;
    vec_check(wp_test_value(core, "t0a0b0c0d0e0f1011", "title", &json) == WP_OK && json &&
                  strcmp(json, "\"a b\"") == 0,
              NULL, "0.3", "the title with a NUL is %s", json ? json : "(NULL)");
    /* The move and its undo, through the entry points only. */
    offers_out o = {{0}};
    vec_check(wp_test_offers(core, e4_day(DAY4), e4_offer_cb, &o) == WP_OK && o.text[0], NULL,
              "5.3", "no offers on an over day");
    vec_check(e4_act(&q, "move", "[\"" A4 "\",\"" DAY4 "\"]", &r) == WP_OK, NULL, "5.6", "move");
    vec_check(wp_test_undo_offered(core, e4_id(A4), WP_UNDO_PLACE, &offered) == WP_OK && offered,
              NULL, "7.1", "the move left no slot");
    vec_check(e4_act(&q, "undo", "[\"" A4 "\",\"place\"]", &r) == WP_OK, NULL, "7.3", "undo");
    vec_check(wp_test_undo_offered(core, e4_id(A4), WP_UNDO_PLACE, &offered) == WP_OK && !offered,
              NULL, "7.3", "the slot stays after Undo");
    /* 9.1, D-M4-6: the test entry points refresh: a date change empties the slots at the next. */
    vec_check(e4_act(&q, "set_length", "[\"" A4 "\",15]", &r) == WP_OK &&
                  wp_test_undo_offered(core, e4_id(A4), WP_UNDO_LENGTH, &offered) == WP_OK &&
                  offered,
              NULL, "7.1", "setup: len slot");
    q.dev.now_ms += 86400000;
    vec_check(wp_test_undo_offered(core, e4_id(A4), WP_UNDO_LENGTH, &offered) == WP_OK && !offered,
              NULL, "7.4", "the slot outlived the date change");
    /* 5.3: offers use the local date of the refresh: tomorrow's day is today now, yesterday's none. */
    o.text[0] = '\0';
    vec_check(wp_test_offers(core, e4_day(DAY4), e4_offer_cb, &o) == WP_OK && o.text[0] == '\0',
              NULL, "5.3", "a day in the past has offers: %s", o.text);
    e4_close(&q);
}

static void run_m4_entries(const char *path)
{
    vec_file v;
    vec_open(&v, path);
    long seqs = 0, rows = 0;
    while (vec_next(&v)) {
        if (strcmp(vec_str(&v, 0), "seq") != 0)
            vec_die("%s:%ld: unknown row %s", v.path, v.number, vec_str(&v, 0));
        e4_replay(&v, &rows);
        seqs++;
    }
    vec_check(seqs > 100 && rows > 2500, NULL, "5.1", "%ld sequences, %ld rows", seqs, rows);
    test_m4_invalid();
    test_m4_after_exit();
    test_m4_direct();
    test_m4_out_of_memory();
}
#endif

/* ---- WO-E4: exits, arguments, and requests that fail ------------------------------------- */

/* A request for memory no machine has must fail, not abort, under ASan. */
const char *__asan_default_options(void);
const char *__asan_default_options(void)
{
    return "allocator_may_return_null=1";
}

static void count_each(void *arg, const char *item, const char *field, int64_t l, int64_t c,
                       const char d[17], const uint8_t *value, size_t value_len)
{
    (void)item, (void)field, (void)l, (void)c, (void)d, (void)value, (void)value_len;
    ++*(size_t *)arg;
}

/* waypoint_test.h: after an exit status every entry point returns that status, and does
   nothing (1.9, 1.12). */
static void test_every_entry_after_exit(void)
{
    static const wp_status exits[] = {WP_EXIT_ALREADY_RUNNING, WP_EXIT_NO_LOCAL_DATA, WP_RESTART};
    for (size_t x = 0; x < sizeof exits / sizeof exits[0]; x++) {
        wp_fake dev;
        new_device(&dev, "every-exit");
        deliver_line(&dev, OTHER ".log", T - 9, 0, OTHER, "t0000000000000007", "len", "15");
        wp_core *core = start(&dev);
        core->store.exit = exits[x];
        const size_t own = file_len(&dev, ME ".log");
        uint8_t line[1200];
        const size_t n =
            make_line(line, sizeof line, T, 0, OTHER, "t0000000000000008", "len", "20");
        bool valid = true, found = true, refused = true;
        bool unavailable = true;
        int64_t l = -5, c = -5;
        char d[17] = "x";
        const uint8_t *v = NULL;
        size_t vl = 0, calls = 0;
        const char *json = "stale", *o = "stale", *damaged = "stale", *clock = "stale",
                   *folder = "stale";
        const wp_status want = exits[x];
        vec_check(wp_test_apply_line(core, line, n, &valid) == want && valid, NULL, "1.9",
                  "wp_test_apply_line after exit %d", (int)want);
        vec_check(wp_test_entry(core, "t0000000000000007", "len", &found, &l, &c, d, &v, &vl) ==
                          want &&
                      found && l == -5,
                  NULL, "1.9", "wp_test_entry after exit %d", (int)want);
        vec_check(wp_test_next_stamp(core, &refused, &l, &c) == want && refused && l == -5, NULL,
                  "1.9", "wp_test_next_stamp after exit %d", (int)want);
        vec_check(wp_test_each_entry(core, count_each, &calls) == want && calls == 0, NULL, "1.9",
                  "wp_test_each_entry after exit %d", (int)want);
        vec_check(wp_test_newest_lc(core, &l, &c) == want && l == -5, NULL, "1.9",
                  "wp_test_newest_lc after exit %d", (int)want);
        vec_check(wp_test_value(core, "t0000000000000007", "len", &json) == want &&
                      strcmp(json, "stale") == 0,
                  NULL, "1.9", "wp_test_value after exit %d", (int)want);
        vec_check(wp_test_edit(core, "[[\"t0000000000000001\",\"len\",30]]", &o) == want &&
                      strcmp(o, "stale") == 0,
                  NULL, "1.9", "wp_test_edit after exit %d", (int)want);
        vec_check(wp_test_store_shown(core, &unavailable, &damaged, &clock, &folder) == want &&
                      unavailable && strcmp(damaged, "stale") == 0,
                  NULL, "1.9", "wp_test_store_shown after exit %d", (int)want);
        vec_check(file_len(&dev, ME ".log") == own, NULL, "1.9",
                  "an entry point wrote after exit %d", (int)want);
        wp_close(core);
        end_device(&dev);
    }
}

/* A NULL item or field is an invalid argument, and an empty line is no line (1.3). */
static void test_entry_arguments(void)
{
    wp_fake dev;
    new_device(&dev, "entry-args");
    deliver_line(&dev, OTHER ".log", T - 9, 0, OTHER, "t0000000000000007", "len", "15");
    wp_core *core = start(&dev);
    bool found = true;
    int64_t l = -5, c = -5;
    char d[17] = "x";
    const uint8_t *v = NULL;
    size_t vl = 0;
    const char *json = "stale";
    vec_check(wp_test_entry(core, NULL, "len", &found, &l, &c, d, &v, &vl) == WP_INVALID_ARGUMENT,
              NULL, "0.1", "wp_test_entry without an item");
    vec_check(wp_test_entry(core, "t0000000000000007", NULL, &found, &l, &c, d, &v, &vl) ==
                  WP_INVALID_ARGUMENT,
              NULL, "0.1", "wp_test_entry without a field");
    vec_check(wp_test_value(core, NULL, "len", &json) == WP_INVALID_ARGUMENT, NULL, "0.1",
              "wp_test_value without an item");
    vec_check(wp_test_value(core, "t0000000000000007", NULL, &json) == WP_INVALID_ARGUMENT, NULL,
              "0.1", "wp_test_value without a field");
    vec_check(found && l == -5 && strcmp(json, "stale") == 0, NULL, "0.1",
              "an invalid argument set an output");
    /* 1.6: a field this version does not know has no value. */
    json = "stale";
    vec_check(wp_test_value(core, "t0000000000000007", "nothing", &json) == WP_OK && json == NULL,
              NULL, "1.6", "the value of an unknown field");
    /* 1.3: no bytes are no line; the cache is as it was. */
    const size_t entries = entry_count(core);
    bool valid = true;
    vec_check(wp_test_apply_line(core, (const uint8_t *)"\n", 0, &valid) == WP_OK && !valid, NULL,
              "1.3", "an empty line is valid");
    vec_check(entry_count(core) == entries, NULL, "1.3", "an empty line changed the cache");
    wp_close(core);
    end_device(&dev);
}

/* A copy whose suggestions cannot be copied, whose cache cannot be made, or that runs out of memory
   anywhere: no copy, a status, nothing leaked. */
static void test_clone_fails(void)
{
    wp_fake dev, dev2;
    new_device(&dev, "clone-fails");
    deliver_line(&dev, OTHER ".log", T - 9, 0, OTHER, "t0000000000000007", "len", "15");
    wp_core *core = start(&dev);
    /* 4.5: an added task whose key cannot be copied. */
    const wp_id task = {"t0000000000000001"};
    vec_check(wp_suggest_state_reserve(&core->suggest, (const uint8_t *)"k", 1) == WP_ERR_OK, NULL,
              "3.11", "setup: reserve");
    wp_suggest_state_commit(&core->suggest, &task, true);
    core->suggest.added[0].key_len = (size_t)1 << 50;
    new_device(&dev2, "clone-fails-2");
    copy_folder(&dev, &dev2);
    wp_core *copy = (wp_core *)&dev; /* must be set to NULL */
    vec_check(wp_test_clone(core, wp_fake_host(&dev2), &copy) == WP_NO_MEMORY && copy == NULL, NULL,
              "1.9", "wp_test_clone with a suggestion key that cannot be copied");
    core->suggest.added[0].key_len = 1;
    end_device(&dev2);
    /* 1.9: the copy's cache cannot be made: "Cannot open local data". */
    new_device(&dev2, "clone-fails-3");
    copy_folder(&dev, &dev2);
    wp_host h = *wp_fake_host(&dev2);
    h.private_storage.cache_path = "/no/such/folder/cache.sqlite";
    copy = (wp_core *)&dev;
    vec_check(wp_test_clone(core, &h, &copy) == WP_EXIT_NO_LOCAL_DATA && copy == NULL, NULL, "1.9",
              "wp_test_clone into a cache that cannot be made");
    end_device(&dev2);
    /* Every allocation failing in turn; the folder is 64 bytes long, as long as the first block of
       the buffer that holds the copy, so that the NUL after it needs a second one. */
    uint8_t saved[64];
    const size_t saved_len = core->store.folder.len;
    vec_check(saved_len <= sizeof saved, NULL, "H11", "setup: the folder is long");
    memcpy(saved, core->store.folder.data, saved_len);
    wp_buf_clear(&core->store.folder);
    for (int i = 0; i < 64; i++)
        vec_check(wp_buf_append_byte(&core->store.folder, '/') == WP_ERR_OK, NULL, "H11",
                  "setup: the folder");
    bool done = false;
    long failed = 0;
    for (long k = 0; k < 200 && !done; k++) {
        new_device(&dev2, "clone-fails-n");
        copy_folder(&dev, &dev2);
        copy = NULL;
        wp_buf_fail_after(k);
        wp_status s = wp_test_clone(core, wp_fake_host(&dev2), &copy);
        wp_buf_fail_after(-1);
        vec_check(s == WP_OK || s == WP_NO_MEMORY, NULL, "0.1",
                  "wp_test_clone with allocation %ld failing: status %d", k, (int)s);
        if (s == WP_OK) {
            vec_check(copy != NULL &&
                          entry_is(copy, "t0000000000000007", "len", T - 9, 0, OTHER, "15"),
                      NULL, "1.9", "allocation %ld failing but the copy is not a copy", k);
            done = true;
        } else {
            failed++;
            vec_check(copy == NULL, NULL, "1.9", "allocation %ld failed, but a copy was made", k);
        }
        if (copy)
            wp_close(copy);
        end_device(&dev2);
    }
    vec_check(done && failed > 5, NULL, "0.1", "%ld allocations failed the clone", failed);
    wp_buf_clear(&core->store.folder);
    vec_check(wp_buf_append(&core->store.folder, saved, saved_len) == WP_ERR_OK &&
                  wp_buf_terminate(&core->store.folder) == WP_ERR_OK,
              NULL, "H11", "restoring the folder");
    wp_close(core);
    end_device(&dev);
}

/* 1.9: a cache that is spoiled under the open core is met by the next read of any entry point:
   the cache is deleted and remade by a read pass at once, and what was asked is not answered. */
typedef enum spoiled_call {
    SP_NEWEST,
    SP_NEXT_STAMP,
    SP_VALUE,
    SP_EACH,
    SP_SHOWN,
    SP_COUNT
} spoiled_call;

static void test_spoiled_cache(void)
{
    static const char *const names[] = {"wp_test_newest_lc", "wp_test_next_stamp", "wp_test_value",
                                        "wp_test_each_entry", "wp_test_store_shown"};
    for (int which = 0; which < SP_COUNT; which++) {
        wp_fake dev;
        new_device(&dev, "spoiled");
        deliver_line(&dev, OTHER ".log", T - 9, 0, OTHER, "t0000000000000007", "len", "15");
        wp_core *core = start(&dev);
        sqlite3 *db = NULL;
        vec_check(sqlite3_open_v2(dev.cache_path, &db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK &&
                      sqlite3_exec(db, "DROP TABLE entries", NULL, NULL, NULL) == SQLITE_OK,
                  NULL, "H11", "setup: the table of the cache cannot be dropped");
        sqlite3_close(db);
        int64_t l = -5, c = -5;
        bool refused = true, unavailable = true;
        const char *json = "stale", *damaged = "stale", *clock = "stale", *folder = "stale";
        size_t calls = 0;
        wp_status s = WP_NO_MEMORY;
        switch (which) {
        case SP_NEWEST:
            s = wp_test_newest_lc(core, &l, &c);
            break;
        case SP_NEXT_STAMP:
            s = wp_test_next_stamp(core, &refused, &l, &c);
            break;
        case SP_VALUE:
            s = wp_test_value(core, "t0000000000000007", "len", &json);
            break;
        case SP_EACH:
            s = wp_test_each_entry(core, count_each, &calls);
            break;
        default:
            s = wp_test_store_shown(core, &unavailable, &damaged, &clock, &folder);
            break;
        }
        vec_check(s == WP_OK, NULL, "1.9", "%s on a spoiled cache: %d", names[which], (int)s);
        /* waypoint_test.h: nothing answered, the outputs are "none" */
        const bool lc = which == SP_NEWEST || which == SP_NEXT_STAMP;
        vec_check((!lc || (l == 0 && c == 0)) && (which != SP_NEXT_STAMP || !refused) &&
                      (which != SP_VALUE || json == NULL) && calls == 0 &&
                      (which != SP_SHOWN || (damaged == NULL && clock == NULL)),
                  NULL, "1.9", "%s answered from a spoiled cache", names[which]);
        /* 1.9: the cache is remade at once, from the logs, as wp_test_entry does */
        vec_check(entry_is(core, "t0000000000000007", "len", T - 9, 0, OTHER, "15"), NULL, "1.9",
                  "%s did not remake the spoiled cache", names[which]);
        wp_close(core);
        end_device(&dev);
    }
}

/* ---- every allocation failing in turn, per entry point ------------------------------------ */

/* `core` is a copy (wp_test_clone) of the core of `dev`: its arenas are new, so the first
   allocation of a call needs a block. */
typedef struct oom_world {
    wp_fake dev, dev2;
    wp_core *origin, *core;
} oom_world;

/* A core with entries from another writer: the task t..07 len 15 (a valid line), one damaged line
   (1.9) and `extra` more entries "item"/"field" pairs. */
static void oom_open(oom_world *w, const char *name, const char *item, const char *field1,
                     const char *field2)
{
    new_device(&w->dev, name);
    deliver_line(&w->dev, OTHER ".log", T - 9, 0, OTHER, "t0000000000000007", "len", "15");
    deliver_line(&w->dev, OTHER ".log", T - 8, 0, OTHER, item, field1, "1"); /* "len": 1 */
    if (field2)
        deliver_line(&w->dev, OTHER ".log", T - 7, 0, OTHER, item, field2, "2");
    wp_fake_folder *f = wp_fake_folder_find(&w->dev, ROOT);
    wp_fake_file *old = wp_fake_file_find(f, OTHER ".log");
    uint8_t *all = malloc(old->len + 8);
    if (!all)
        vec_die("out of memory");
    memcpy(all, old->data, old->len);
    memcpy(all + old->len, "damaged\n", 8);
    wp_fake_deliver(f, OTHER ".log", all, old->len + 8);
    free(all);
    w->origin = start(&w->dev);
    new_device(&w->dev2, "oom-copy");
    copy_folder(&w->dev, &w->dev2);
    if (wp_test_clone(w->origin, wp_fake_host(&w->dev2), &w->core) != WP_OK || !w->core)
        vec_die("wp_test_clone failed on a fresh device");
}

static void oom_close(oom_world *w)
{
    wp_close(w->core);
    end_device(&w->dev2);
    wp_close(w->origin);
    end_device(&w->dev);
}

typedef enum oom_call {
    OOM_ENTRY,
    OOM_VALUE,
    OOM_EACH,
    OOM_SHOWN,
    OOM_APPLY,
    OOM_NEWEST,
    OOM_NEXT_STAMP,
    OOM_EDIT,
    OOM_DAY,    /* WO-4.08: wp_test_day */
    OOM_CREATE, /* WO-4.08: wp_test_user_action create_task, with the id the forced bytes give */
    OOM_CALLS
} oom_call;

/* One call; the text of what it answered in `out`. */
static wp_status oom_run(oom_world *w, oom_call which, const char *item, const char *field1,
                         char *out, size_t cap)
{
    wp_core *core = w->core;
    out[0] = '\0';
    switch (which) {
    case OOM_ENTRY: {
        bool found = false;
        int64_t l = 0, c = 0;
        char d[17] = "";
        const uint8_t *v = NULL;
        size_t vl = 0;
        wp_status s = wp_test_entry(core, item, field1, &found, &l, &c, d, &v, &vl);
        if (s == WP_OK)
            snprintf(out, cap, "%d %" PRId64 " %" PRId64 " %s %.*s", (int)found, l, c,
                     found ? d : "", found ? (int)vl : 0, found ? (const char *)v : "");
        return s;
    }
    case OOM_VALUE: {
        const char *json = "stale";
        wp_status s = wp_test_value(core, item, field1, &json);
        if (s == WP_OK)
            snprintf(out, cap, "%s", json ? json : "(null)");
        return s;
    }
    case OOM_EACH: {
        size_t calls = 0;
        wp_status s = wp_test_each_entry(core, count_each, &calls);
        if (s == WP_OK)
            snprintf(out, cap, "%zu", calls);
        return s;
    }
    case OOM_SHOWN: {
        bool unavailable = false;
        const char *damaged = "stale", *clock = "stale", *folder = "stale";
        wp_status s = wp_test_store_shown(core, &unavailable, &damaged, &clock, &folder);
        if (s == WP_OK)
            snprintf(out, cap, "%d|%s|%s|%s", (int)unavailable, damaged ? damaged : "(null)",
                     clock ? clock : "(null)", folder ? folder : "(null)");
        return s;
    }
    case OOM_APPLY: {
        uint8_t line[1200];
        size_t n = make_line(line, sizeof line, T, 0, OTHER, "t0000000000000008", "len", "20");
        bool valid = false;
        wp_status s = wp_test_apply_line(core, line, n, &valid);
        if (s == WP_OK)
            snprintf(out, cap, "%d", (int)valid);
        return s;
    }
    case OOM_NEWEST: {
        int64_t l = 0, c = 0;
        wp_status s = wp_test_newest_lc(core, &l, &c);
        if (s == WP_OK)
            snprintf(out, cap, "%" PRId64 " %" PRId64, l, c);
        return s;
    }
    case OOM_NEXT_STAMP: {
        bool refused = true;
        int64_t l = 0, c = 0;
        wp_status s = wp_test_next_stamp(core, &refused, &l, &c);
        if (s == WP_OK)
            snprintf(out, cap, "%d %" PRId64 " %" PRId64, (int)refused, l, c);
        return s;
    }
#ifdef WP_HAS_M4_ENTRIES
    case OOM_DAY: {
        int64_t f = 0;
        const char *line = NULL;
        bool amber = false;
        wp_status s = wp_test_day(core, e4_day(DAY4), &f, &line, &amber);
        if (s == WP_OK)
            snprintf(out, cap, "%" PRId64 "|%s|%d", f, line ? line : "(NULL)", (int)amber);
        return s;
    }
    case OOM_CREATE: {
        const char *r = NULL;
        e4_clear_forced(&w->dev2);
        wp_fake_force(&w->dev2, (const uint8_t[]){0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11},
                      8);
        wp_status s = wp_test_user_action(core, "create_task", "[\"New\",null,null]", &r);
        if (s == WP_OK)
            snprintf(out, cap, "%s", r ? r : "(NULL)");
        return s;
    }
#else
    case OOM_DAY:
    case OOM_CREATE:
        vec_die("the entry points of WO-4.08 are not built");
#endif
    default: {
        const char *o = "stale";
        wp_status s = wp_test_edit(core,
                                   "[[\"t0000000000000001\",\"len\",30],"
                                   "[\"t0000000000000001\",\"title\",\"A title\"]]",
                                   &o);
        if (s == WP_OK)
            snprintf(out, cap, "%s", o);
        return s;
    }
    }
}

/* The call with every allocation failing in turn: the status is WP_OK with the answer of the call
   with none failing, or WP_NO_MEMORY; the core still works (a read pass remakes what is due) and
   leaks nothing.  Returns how many allocations made it fail. */
static long oom_sweep(oom_call which, const char *item, const char *field1, const char *field2)
{
    static const char *const names[] = {
        "wp_test_entry",      "wp_test_value",     "wp_test_each_entry", "wp_test_store_shown",
        "wp_test_apply_line", "wp_test_newest_lc", "wp_test_next_stamp", "wp_test_edit",
        "wp_test_day",        "create_task"};
    oom_world w;
    char clean[512], out[512];
    oom_open(&w, "oom", item, field1, field2);
    vec_check(oom_run(&w, which, item, field1, clean, sizeof clean) == WP_OK, NULL, "0.1",
              "%s: the clean run", names[which]);
    oom_close(&w);
    long failed = 0;
    bool done = false;
    for (long k = 0; k < 400 && !done; k++) {
        oom_open(&w, "oom", item, field1, field2);
        wp_buf_fail_after(k);
        wp_status s = oom_run(&w, which, item, field1, out, sizeof out);
        wp_buf_fail_after(-1);
        vec_check(s == WP_OK || s == WP_NO_MEMORY, NULL, "0.1",
                  "%s: allocation %ld failing: status %d", names[which], k, (int)s);
        if (s == WP_OK) {
            vec_check(strcmp(out, clean) == 0, NULL, "0.1",
                      "%s: allocation %ld failing but the call went well: %s, not %s", names[which],
                      k, out, clean);
            done = true;
        } else {
            failed++;
            wp_test_fail_cache(w.core, 0, 0);
            vec_check(wp_folder_changed(w.core) == WP_OK, NULL, "1.9",
                      "%s: the read pass after allocation %ld failed", names[which], k);
            const char *json = NULL;
            wp_status vs = wp_test_value(w.core, "t0000000000000007", "len", &json);
            vec_check(vs == WP_OK && json &&
                          strcmp(json, strcmp(item, "t0000000000000007") == 0 ? "1" : "15") == 0,
                      NULL, "1.9", "%s: allocation %ld failed and the core does not work (%s)",
                      names[which], k, json ? json : "(null)");
        }
        oom_close(&w);
    }
    vec_check(done, NULL, "0.1", "%s still fails with 400 allocations allowed", names[which]);
    return failed;
}

static void test_entry_points_out_of_memory(void)
{
    for (int which = 0; which < OOM_CALLS; which++) {
        long failed = oom_sweep((oom_call)which, "t0000000000000007", "len", NULL);
        /* newest_lc and next_stamp allocate nothing. */
        vec_check(failed > 0 || which == OOM_NEWEST || which == OOM_NEXT_STAMP, NULL, "0.1",
                  "no allocation failure reached call %d", which);
    }
    /* wp_test_each_entry copies "item\0field\0" in a buffer of 64 bytes at first: one entry
       longer at each step of the copy, and a second entry that comes after the failure. */
    static const struct {
        size_t item, field1, field2;
    } shape[] = {{17, 3, 4}, {64, 3, 4}, {10, 60, 61}, {10, 53, 54}};
    for (size_t i = 0; i < sizeof shape / sizeof shape[0]; i++) {
        char item[80], f1[80], f2[80];
        memset(item, 'i', shape[i].item);
        item[shape[i].item] = '\0';
        memset(f1, 'f', shape[i].field1);
        f1[shape[i].field1] = '\0';
        memset(f2, 'g', shape[i].field2);
        f2[shape[i].field2] = '\0';
        long failed = oom_sweep(OOM_EACH, item, f1, f2);
        vec_check(failed > 0, NULL, "0.1", "no allocation failure reached each_entry %zu", i);
    }
}

/* ---- a core without its cache (1.9), SQLite out of memory, the edit's own arena -------------- */

/* A core whose cache is gone: a rebuild that ran out of memory leaves none and the rebuild due.
   The same setup as test_rebuild_out_of_memory, with the allocation found once. */
static wp_core *open_without_cache(wp_fake *dev)
{
    static long found = -1;
    for (long k = found < 0 ? 0 : found; k < 200; k++) {
        new_device(dev, "no-cache");
        deliver_line(dev, OTHER ".log", T - 9, 0, OTHER, "t0000000000000007", "len", "15");
        wp_core *core = start(dev);
        wp_test_fail_cache(core, 0, 1);
        uint8_t line[1200];
        size_t n = make_line(line, sizeof line, T, 0, OTHER, "t0000000000000008", "len", "20");
        bool valid = false;
        wp_buf_fail_after(k);
        wp_status s = wp_test_apply_line(core, line, n, &valid);
        wp_buf_fail_after(-1);
        wp_test_fail_cache(core, 0, 0);
        if (s == WP_NO_MEMORY && core->store.cache == NULL) {
            found = k;
            return core;
        }
        wp_close(core);
        end_device(dev);
    }
    vec_die("no allocation failure left the core without a cache");
}

/* 1.9: a call that finds the cache gone remakes it first; when that runs out of memory it says so
   (WP_NO_MEMORY, nothing answered), and when the new cache cannot be made the app ends. */
static void test_call_without_cache(void)
{
    wp_fake dev;
    wp_core *core = open_without_cache(&dev);
    wp_test_fail_cache(core, 0, 1);
    int64_t l = -5, c = -5;
    vec_check(wp_test_newest_lc(core, &l, &c) == WP_EXIT_NO_LOCAL_DATA && l == -5, NULL, "1.9",
              "the cache cannot be made: the app does not end");
    vec_check(wp_test_newest_lc(core, &l, &c) == WP_EXIT_NO_LOCAL_DATA, NULL, "1.9",
              "after the exit the status stays");
    wp_close(core);
    end_device(&dev);
    bool done = false;
    long failed = 0;
    for (long k = 0; k < 100 && !done; k++) {
        core = open_without_cache(&dev);
        wp_buf_fail_after(k);
        wp_status s = wp_test_newest_lc(core, &l, &c);
        wp_buf_fail_after(-1);
        vec_check(s == WP_OK || s == WP_NO_MEMORY, NULL, "1.9",
                  "no cache, allocation %ld failing: status %d", k, (int)s);
        if (s == WP_OK)
            done = true;
        else
            failed++;
        vec_check(wp_folder_changed(core) == WP_OK &&
                      entry_is(core, "t0000000000000007", "len", T - 9, 0, OTHER, "15"),
                  NULL, "1.9", "the cache was not remade after allocation %ld failed", k);
        wp_close(core);
        end_device(&dev);
    }
    vec_check(done && failed > 0, NULL, "1.9", "no allocation failure reached the rebuild");
}

/* The edit's JSON read into an arena of its own: an item of `len` bytes fills the first block to
   the end, so that each following allocation of wp_test_edit in turn needs a block that can fail. */
static void test_edit_arena_out_of_memory(void)
{
    wp_fake dev;
    new_device(&dev, "edit-arena");
    wp_core *core = start(&dev);
    const char *o = NULL;
    vec_check(wp_test_edit(core, NULL, &o) == WP_INVALID_ARGUMENT, NULL, "1.12",
              "wp_test_edit without writes");
    static char json[70000];
    long failed = 0, ok = 0;
    for (size_t len = 65400; len <= 65536; len += 4) {
        for (long k = 0; k < 80; k++) {
            int n = snprintf(json, sizeof json, "[[\"");
            memset(json + n, 'a', len);
            n += (int)len;
            n += snprintf(json + n, sizeof json - (size_t)n, "\",\"f\",1]]");
            o = "stale";
            wp_buf_fail_after(k);
            wp_status s = wp_test_edit(core, json, &o);
            wp_buf_fail_after(-1);
            if (s == WP_NO_MEMORY) {
                failed++;
                continue;
            }
            ok++;
            vec_check(s == WP_OK && o && strcmp(o, "stale") != 0, NULL, "1.12",
                      "item of %zu bytes, allocation %ld failing: status %d", len, k, (int)s);
            break;
        }
    }
    vec_check(failed > 100 && ok > 20, NULL, "0.1", "%ld failed, %ld went well", failed, ok);
    wp_close(core);
    end_device(&dev);
}

/* SQLite's allocator failing in turn under the entry points that read the cache. */
static void test_cache_reads_out_of_memory(void)
{
    static const char *const names[] = {"wp_test_entry", "wp_test_value", "wp_test_each_entry",
                                        "wp_test_store_shown"};
    for (int which = 0; which < 4; which++) {
        oom_world w;
        char clean[512], out[512];
        oom_open(&w, "sqoom", "t0000000000000007", "len", NULL);
        vec_check(oom_run(&w, (oom_call)which, "t0000000000000007", "len", clean, sizeof clean) ==
                      WP_OK,
                  NULL, "0.1", "%s: the clean run", names[which]);
        oom_close(&w);
        bool done = false;
        long failed = 0;
        for (long k = 0; k < 400 && !done; k++) {
            oom_open(&w, "sqoom", "t0000000000000007", "len", NULL);
            sq_fail_after(k);
            wp_status s = oom_run(&w, (oom_call)which, "t0000000000000007", "len", out, sizeof out);
            sq_fail_after(-1);
            vec_check(s == WP_OK || s == WP_NO_MEMORY, NULL, "0.1",
                      "%s: SQLite allocation %ld failing: status %d", names[which], k, (int)s);
            if (s == WP_OK) {
                vec_check(strcmp(out, clean) == 0, NULL, "0.1",
                          "%s: SQLite allocation %ld failing but the call went well: %s",
                          names[which], k, out);
                done = true;
            } else {
                failed++;
                const char *json = NULL;
                vec_check(wp_folder_changed(w.core) == WP_OK &&
                              wp_test_value(w.core, "t0000000000000007", "len", &json) == WP_OK &&
                              json && strcmp(json, "1") == 0,
                          NULL, "1.9",
                          "%s: SQLite allocation %ld failed and the core does not work",
                          names[which], k);
            }
            oom_close(&w);
        }
        vec_check(done && failed > 0, NULL, "0.1", "%s: %ld SQLite allocations failed it",
                  names[which], failed);
    }
    /* wp_test_read_cache_file: the cache file read from outside. */
    wp_fake dev;
    new_device(&dev, "peek-oom");
    deliver_line(&dev, OTHER ".log", T - 9, 0, OTHER, "t0000000000000007", "len", "15");
    wp_core *core = start(&dev);
    bool done = false;
    long failed = 0;
    for (long k = 0; k < 100 && !done; k++) {
        bool exists = false;
        uint64_t generation = 0;
        sq_fail_after(k);
        wp_status s = wp_test_read_cache_file(dev.cache_path, &exists, &generation, NULL, NULL);
        sq_fail_after(-1);
        vec_check(s == WP_OK || s == WP_NO_MEMORY, NULL, "0.1",
                  "wp_test_read_cache_file, SQLite allocation %ld failing: status %d", k, (int)s);
        if (s == WP_OK)
            done = true;
        else
            failed++;
    }
    vec_check(done && failed > 0, NULL, "0.1",
              "no SQLite allocation failed wp_test_read_cache_file");
    wp_close(core);
    end_device(&dev);
}

#ifdef WP_HAS_M4_ENTRIES
/* ---- WO-E4: the entry points of WO-4.08 on a spoiled cache, a run, arguments ----------------- */

static void e4_spoil_cache(e4 *q)
{
    sqlite3 *db = NULL;
    vec_check(sqlite3_open_v2(q->dev.cache_path, &db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK &&
                  sqlite3_exec(db, "DROP TABLE entries", NULL, NULL, NULL) == SQLITE_OK,
              NULL, "H11", "setup: the table of the cache cannot be dropped");
    sqlite3_close(db);
}

/* R5: wp_test_value of a value as long as the line limit allows (a step's `task` may be any string,
   1.3): the value is copied three times into the arena (the entry, the parsed string, the answer),
   each copy a block of its own, and any allocation can fail.  Every failure gives WP_NO_MEMORY, an
   answer is the stored text, and the next call answers. */
static void test_value_big(void)
{
    enum { BIG = 40000, ROOM = BIG + 512 };
    char *value = malloc(BIG + 3);
    char *json = malloc(ROOM);
    uint8_t *line = malloc(ROOM + 16);
    if (!value || !json || !line)
        vec_die("out of memory");
    value[0] = '"';
    memset(value + 1, 'x', BIG);
    value[BIG + 1] = '"';
    value[BIG + 2] = '\0';
    int n = snprintf(json, ROOM,
                     "{\"l\":%" PRId64 ",\"c\":0,\"d\":\"" OTHER "\",\"w\":[[\"s0000000000000001\","
                     "\"task\",%s]]}",
                     (int64_t)(T - 9), value);
    int m = snprintf((char *)line, ROOM + 16, "%08" PRIx32 " %s\n",
                     crc32_of((const uint8_t *)json, (size_t)n), json);
    if (n < 0 || n >= ROOM || m < 0 || m >= ROOM + 16)
        vec_die("line too long");
    wp_fake dev, dev2;
    new_device(&dev, "big");
    wp_fake_deliver(wp_fake_folder_find(&dev, ROOT), OTHER ".log", line, (size_t)m);
    wp_core *origin = start(&dev);
    new_device(&dev2, "big-copy");
    copy_folder(&dev, &dev2);
    long failed = 0;
    for (long k = 0; k < 40; k++) {
        wp_core *copy = NULL;
        if (wp_test_clone(origin, wp_fake_host(&dev2), &copy) != WP_OK || !copy)
            vec_die("wp_test_clone failed on a fresh device");
        const char *got = "stale";
        wp_buf_fail_after(k);
        wp_status st = wp_test_value(copy, "s0000000000000001", "task", &got);
        const bool fired = st == WP_NO_MEMORY;
        wp_buf_fail_after(-1);
        vec_check(st == WP_OK || st == WP_NO_MEMORY, NULL, "0.1",
                  "wp_test_value of a long value, allocation %ld failing: status %d", k, (int)st);
        if (st == WP_OK)
            vec_check(got && strcmp(got, value) == 0, NULL, "1.6",
                      "wp_test_value of a long value, allocation %ld failing: another text", k);
        if (fired) {
            failed++;
            got = "stale";
            vec_check(wp_test_value(copy, "s0000000000000001", "task", &got) == WP_OK && got &&
                          strcmp(got, value) == 0,
                      NULL, "1.6", "wp_test_value after the failure of allocation %ld", k);
        }
        wp_close(copy);
    }
    vec_check(failed > 0, NULL, "0.1", "no allocation failure reached wp_test_value");
    end_device(&dev2);
    wp_close(origin);
    end_device(&dev);
    free(value);
    free(json);
    free(line);
}

static void second_load_offer(void *arg, wp_id task, bool blue)
{
    (void)task;
    (void)blue;
    (*(long *)arg)++;
}

/* One of the entry points of test_m4_second_load: wp_test_day (0), wp_test_offers (1),
   wp_test_undo_offered (2); for wp_test_day *f is its free minutes. */
static wp_status second_load_call(e4 *q, int call, int64_t *f)
{
    const char *line = NULL;
    bool amber = false;
    long offers = 0;
    bool offered = false;
    if (call == 0)
        return wp_test_day(q->core, e4_day(DAY4), f, &line, &amber);
    if (call == 1)
        return wp_test_offers(q->core, e4_day(DAY4), second_load_offer, &offers);
    return wp_test_undo_offered(q->core, e4_id(A4), WP_UNDO_LENGTH, &offered);
}

/* R4: the second load of the snapshot of test_ui_start: with the panel open, the refresh of
   wp_ui_begin meets the cache error in the offers' read of the run (1.9), remakes the cache and
   carries on; the load that follows (the cache changed) can run out of memory.  Every result is
   WP_OK or WP_NO_MEMORY and after the next read pass the call answers from the logs. */
static void test_m4_second_load(void)
{
    static e4 q;
    /* `bare`: no last step of a pass (6.3), whose read of the snapshot (wp_actions_after_read_pass)
       would load it right after the rebuild; the call's own read then loads it whole. */
    for (int call = 0; call < 3; call++) {
        for (int bare = 0; bare < 2; bare++) {
            long failed = 0;
            for (long k = 0; k < 400; k++) {
                e4_fixture(&q);
                vec_check(wp_open_panel(q.core, e4_day(DAY4)) == WP_OK, NULL, "5.3",
                          "setup: the panel");
                if (bare)
                    q.core->store.last_step = NULL;
                e4_spoil_cache(&q);
                int64_t f = 5;
                wp_buf_fail_after(k);
                wp_status st = second_load_call(&q, call, &f);
                wp_buf_fail_after(-1);
                vec_check(st == WP_OK || st == WP_NO_MEMORY, NULL, "1.9",
                          "call %d (bare %d), panel open, spoiled cache, allocation %ld failing: "
                          "status %d",
                          call, bare, k, (int)st);
                if (st == WP_NO_MEMORY) {
                    failed++;
                    /* the cache made empty by the failed rebuild is filled by the next read pass
                       (1.9) */
                    vec_check(wp_folder_changed(q.core) == WP_OK, NULL, "1.9",
                              "setup: the read pass");
                    wp_status again = second_load_call(&q, call, &f);
                    vec_check(again == WP_OK && (call != 0 || f == -50), NULL, "1.9",
                              "call %d after the failure of allocation %ld: status %d, %lld", call,
                              k, (int)again, (long long)f);
                }
                e4_close(&q);
                if (st == WP_OK && k > 0)
                    break;
            }
            vec_check(failed > 0, NULL, "1.9",
                      "call %d (bare %d): no allocation failure reached "
                      "the second load",
                      call, bare);
        }
    }
}

/* 1.9: a cache error met by the day, the offers or Undo on offer: the cache is remade, what was
   asked is not answered, and the next call answers as on a cache that was never spoiled. */
static void test_m4_spoiled_cache(void)
{
    static e4 q;
    int64_t f = 5;
    const char *line = NULL;
    bool amber = true, offered = false;
    offers_out o = {{0}};

    /* The day after an edit and a spoiled cache: the snapshot is read again, the error is met, the
       cache is remade and the day is answered from it (B4 now takes 15 minutes: 100 - 105). */
    for (int fault = 0; fault < 2; fault++) {
        e4_fixture(&q);
        const char *outcome = NULL;
        vec_check(wp_test_day(q.core, e4_day(DAY4), &f, &line, &amber) == WP_OK && f == -50, NULL,
                  "5.1", "setup: the day");
        vec_check(wp_test_edit(q.core, "[[\"" B4 "\",\"len\",15]]", &outcome) == WP_OK && outcome &&
                      strcmp(outcome, "written") == 0,
                  NULL, "1.12", "setup: the edit");
        e4_spoil_cache(&q);
        f = 5;
        line = NULL;
        amber = true;
        if (fault) {
            /* 1.9: the new cache cannot be made: "Cannot open local data". */
            wp_test_fail_cache(q.core, 0, 1);
            vec_check(wp_test_day(q.core, e4_day(DAY4), &f, &line, &amber) ==
                              WP_EXIT_NO_LOCAL_DATA &&
                          f == 5 && line == NULL && amber,
                      NULL, "1.9", "wp_test_day on a spoiled cache that cannot be remade");
            vec_check(wp_test_day(q.core, e4_day(DAY4), &f, &line, &amber) == WP_EXIT_NO_LOCAL_DATA,
                      NULL, "1.9", "after the exit the status stays");
        } else {
            vec_check(wp_test_day(q.core, e4_day(DAY4), &f, &line, &amber) == WP_OK && f == -5 &&
                          line && amber,
                      NULL, "1.9", "wp_test_day on a spoiled cache gave %lld", (long long)f);
        }
        e4_close(&q);
    }

    /* The offers and Undo on offer, with the snapshot made: the cache error is met by their own read. */
    e4_fixture(&q);
    e4_setup(&q);
    vec_check(wp_test_day(q.core, e4_day(DAY4), &f, &line, &amber) == WP_OK, NULL, "5.1",
              "setup: the day");
    e4_spoil_cache(&q);
    vec_check(wp_test_offers(q.core, e4_day(DAY4), e4_offer_cb, &o) == WP_OK && o.text[0] == '\0',
              NULL, "1.9", "wp_test_offers on a spoiled cache gave %s", o.text);
    vec_check(wp_test_offers(q.core, e4_day(DAY4), e4_offer_cb, &o) == WP_OK && o.text[0] != '\0',
              NULL, "5.3", "wp_test_offers after the rebuild gave nothing");
    e4_close(&q);
    e4_fixture(&q);
    e4_setup(&q);
    vec_check(wp_test_undo_offered(q.core, e4_id(A4), WP_UNDO_LENGTH, &offered) == WP_OK && offered,
              NULL, "7.2", "setup: Undo on offer");
    e4_spoil_cache(&q);
    offered = false;
    vec_check(wp_test_undo_offered(q.core, e4_id(A4), WP_UNDO_LENGTH, &offered) == WP_OK &&
                  !offered,
              NULL, "1.9", "wp_test_undo_offered on a spoiled cache answered");
    e4_close(&q);
}

/* 5.3: the task of this install's own run is not offered. */
static void test_m4_offers_with_a_run(void)
{
    static e4 q;
    e4_fixture(&q);
    offers_out o = {{0}};
    vec_check(wp_test_offers(q.core, e4_day(DAY4), e4_offer_cb, &o) == WP_OK &&
                  strcmp(o.text, A4 ":1;" B4 ":1;" C4 ":0") == 0,
              NULL, "5.3", "the offers of the over day: %s", o.text);
    const char *outcome = NULL;
    vec_check(wp_test_edit(q.core,
                           "[[\"r00000000000000aa\",\"run\",{\"task\":\"" A4
                           "\",\"start\":1799999000000}]]",
                           &outcome) == WP_OK &&
                  outcome && strcmp(outcome, "written") == 0,
              NULL, "2.4", "setup: the run");
    o.text[0] = '\0';
    vec_check(wp_test_offers(q.core, e4_day(DAY4), e4_offer_cb, &o) == WP_OK &&
                  strcmp(o.text, B4 ":1;" C4 ":0") == 0,
              NULL, "5.3", "the offers with a run on " A4 ": %s", o.text);
    e4_close(&q);
}

/* The arguments of the user actions that are not a task, a day or a number, and the two actions
   of 8.5. */
static void test_m4_argument_edges(void)
{
    static e4 q;
    e4_fixture(&q);
    wp_core *core = q.core;
    bad4 b = {&q, e4_calls(&q.dev), e4_own_len(&q), 0};
    const char *r = "stale";
    static const struct {
        const char *name, *args;
    } bad[] = {
        {"tick", "[\"" A4 "x\"]"},                        /* 18 bytes: no room for the NUL */
        {"tick", "[\"t00000000000000a1\\u0000\"]"},       /* the NUL inside */
        {"put_on_day", "[\"" A4 "\",\"2027-01-15x\",1]"}, /* 11 bytes: no room for the NUL */
        {"put_on_day", "[\"" A4 "\",\"2027-01-15\\u0000\",1]"},
        {"rename_step", "[1,\"x\"]"}, /* a step is a string */
        {"move_step", "[null,null]"},
        {"create_task", "[\"x\",\"" DAY4 "\",null]"}, /* a day needs its part */
        {"create_task", "[\"x\",\"" TOMORROW4 "\",null]"},
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char what[160];
        snprintf(what, sizeof what, "wp_test_user_action(%s, %s)", bad[i].name, bad[i].args);
        bad4_check(&b, what, wp_test_user_action(core, bad[i].name, bad[i].args, &r));
    }
    vec_check(strcmp(r, "stale") == 0, NULL, "0.1", "an invalid call set *result_json");

    /* 8.5: "Use N" writes len = N, "Keep" writes kept = N. */
    const char *json = NULL;
    vec_check(e4_act(&q, "use_usual", "[\"" A4 "\",45]", &r) == WP_OK && r &&
                  strcmp(r, "null") == 0,
              NULL, "8.5", "use_usual");
    vec_check(wp_test_value(core, A4, "len", &json) == WP_OK && json && strcmp(json, "45") == 0,
              NULL, "8.5", "use_usual: len is %s", json ? json : "(null)");
    vec_check(e4_act(&q, "keep_length", "[\"" B4 "\",30]", &r) == WP_OK && r &&
                  strcmp(r, "null") == 0,
              NULL, "8.5", "keep_length");
    vec_check(wp_test_value(core, B4, "kept", &json) == WP_OK && json && strcmp(json, "30") == 0,
              NULL, "8.5", "keep_length: kept is %s", json ? json : "(null)");
    e4_close(&q);
}

/* ---- M5: the timer through the test entry points (6.1 to 6.5, D-M5-11) ------------------------- */

#define MIN5 ((int64_t)60000)
#define NOBODY5 "t00000000000000ff"

/* wp_test_own_run: the run is on `task` since `start`, or (task NULL) there is none. */
static bool e5_on(e4 *q, const char *task, int64_t start)
{
    bool running = task == NULL;
    wp_id id;
    int64_t at = -5;
    memset(&id, 'z', sizeof id);
    if (wp_test_own_run(q->core, &running, &id, &at) != WP_OK)
        return false;
    if (task == NULL)
        return !running && id.text[0] == '\0' && at == 0;
    return running && strcmp(id.text, task) == 0 && at == start;
}

static int64_t e5_measured(e4 *q, const char *task)
{
    int64_t minutes = -5;
    if (wp_test_measured_minutes(q->core, e4_id(task), &minutes) != WP_OK)
        return -1;
    return minutes;
}

/* The user action did nothing: no line, "null". */
static bool e5_nothing(e4 *q, const char *name, const char *args)
{
    const size_t own = e4_own_len(q);
    const char *r = NULL;
    return e4_act(q, name, args, &r) == WP_OK && r && strcmp(r, "null") == 0 &&
           e4_own_len(q) == own;
}

static bool e5_edit(e4 *q, const char *name, const char *args)
{
    const size_t own = e4_own_len(q);
    const char *r = NULL;
    return e4_act(q, name, args, &r) == WP_OK && r && strcmp(r, "null") == 0 && e4_own_len(q) > own;
}

/* A line of the other install applied with no last step after it (wp_test_apply_line). */
static void e5_apply(e4 *q, int64_t l, const char *item, const char *field, const char *value)
{
    uint8_t line[1200];
    const size_t n = make_line(line, sizeof line, l, 0, OTHER, item, field, value);
    bool valid = false;
    vec_check(wp_test_apply_line(q->core, line, n, &valid) == WP_OK && valid, NULL, "1.5",
              "setup: the line of %s %s", item, field);
}

/* Start, stop, the three answers of the question, the last step of a pass alone, the run and the
   measured minutes, on a task of 60 minutes (A4, B4: T = 120) and one of 30 (C4: T = 60). */
static void test_m5_direct(void)
{
    static e4 q;
    e4_fixture(&q);
    wp_core *core = q.core;
    const int64_t t0 = NOW4;
    vec_check(e5_on(&q, NULL, 0) && e5_measured(&q, A4) == 0, NULL, "2.4",
              "a new install has a run or measured minutes");
    vec_check(e5_nothing(&q, "stop_timer", "[]") && e5_nothing(&q, "stop_now", "[]") &&
                  e5_nothing(&q, "still_working", "[]") && e5_nothing(&q, "save_minutes", "[0]") &&
                  e5_nothing(&q, "save_minutes", "[null]"),
              NULL, "6.2", "an end of no timer did something");
    vec_check(e5_nothing(&q, "start_timer", "[\"" NOBODY5 "\"]") && e5_on(&q, NULL, 0), NULL, "6.1",
              "a start on a task that is not visible");
    vec_check(e5_edit(&q, "start_timer", "[\"" A4 "\"]") && e5_on(&q, A4, t0), NULL, "6.1",
              "start on " A4);
    vec_check(e5_nothing(&q, "start_timer", "[\"" A4 "\"]") && e5_on(&q, A4, t0), NULL, "6.1",
              "a start on the task of the run did something");
    q.dev.now_ms = t0 + 10 * MIN5 + 30000;
    vec_check(e5_nothing(&q, "stop_now", "[]") && e5_nothing(&q, "still_working", "[]") &&
                  e5_nothing(&q, "save_minutes", "[3]") && e5_on(&q, A4, t0),
              NULL, "6.5", "an answer to a question that is not shown did something");
    vec_check(e5_edit(&q, "stop_timer", "[]") && e5_on(&q, NULL, 0) && e5_measured(&q, A4) == 10 &&
                  e5_measured(&q, B4) == 0 && e5_measured(&q, NOBODY5) == 0,
              NULL, "6.4", "stop after 10.5 minutes: measured %lld",
              (long long)e5_measured(&q, A4));

    /* 6.5: Still working at 125 of T = 120: the question is back at 245; Save then */
    const int64_t t1 = q.dev.now_ms;
    vec_check(e5_edit(&q, "start_timer", "[\"" B4 "\"]") && e5_on(&q, B4, t1), NULL, "6.1",
              "start on " B4);
    q.dev.now_ms = t1 + 125 * MIN5;
    vec_check(e5_nothing(&q, "still_working", "[]") && e5_nothing(&q, "save_minutes", "[5]") &&
                  e5_nothing(&q, "stop_now", "[]") && e5_on(&q, B4, t1),
              NULL, "6.5", "Still working, then the answers of the snoozed question");
    q.dev.now_ms = t1 + 244 * MIN5 + 59999;
    vec_check(e5_nothing(&q, "save_minutes", "[5]") && e5_on(&q, B4, t1), NULL, "6.5",
              "Save one millisecond before the snooze ends");
    q.dev.now_ms = t1 + 245 * MIN5;
    vec_check(e5_nothing(&q, "save_minutes", "[null]") && e5_nothing(&q, "save_minutes", "[246]") &&
                  e5_nothing(&q, "save_minutes", "[-1]") &&
                  e5_nothing(&q, "save_minutes", "[-9007199254740991]") && e5_on(&q, B4, t1),
              NULL, "6.5",
              "Save of an empty field, of more than the elapsed minutes, or of less than 0");
    vec_check(e5_edit(&q, "save_minutes", "[100]") && e5_on(&q, NULL, 0) &&
                  e5_measured(&q, B4) == 100,
              NULL, "6.5", "Save of 100: measured %lld", (long long)e5_measured(&q, B4));

    /* Stop now at 61 of T = 60 */
    const int64_t t2 = q.dev.now_ms;
    vec_check(e5_edit(&q, "start_timer", "[\"" C4 "\"]") && e5_on(&q, C4, t2), NULL, "6.1",
              "start on " C4);
    q.dev.now_ms = t2 + 59 * MIN5;
    vec_check(e5_nothing(&q, "stop_now", "[]") && e5_on(&q, C4, t2), NULL, "6.5",
              "Stop now at 59 elapsed minutes of a task of 30");
    q.dev.now_ms = t2 + 61 * MIN5;
    vec_check(e5_edit(&q, "stop_now", "[]") && e5_on(&q, NULL, 0) && e5_measured(&q, C4) == 61,
              NULL, "6.5", "Stop now at 61: measured %lld", (long long)e5_measured(&q, C4));

    /* 6.3 rule 1 by the last step alone: the line that ticks the task is applied with no pass */
    const int64_t t3 = q.dev.now_ms;
    char value[160];
    vec_check(e5_edit(&q, "start_timer", "[\"" A4 "\"]") && e5_on(&q, A4, t3), NULL, "6.1",
              "start on " A4 " again");
    snprintf(value, sizeof value, "%" PRId64, t3 + 3 * MIN5);
    e5_apply(&q, t3 + 1, A4, "done", value);
    q.dev.now_ms = t3 + 10 * MIN5;
    size_t own = e4_own_len(&q);
    vec_check(e5_on(&q, A4, t3) && e4_own_len(&q) == own, NULL, "6.3",
              "a line applied alone ended the timer");
    vec_check(wp_test_after_read_pass(core, -1) == WP_INVALID_ARGUMENT &&
                  wp_test_after_read_pass(core, INT64_C(9007199254740992)) == WP_INVALID_ARGUMENT &&
                  wp_test_after_read_pass(core, INT64_MIN) == WP_INVALID_ARGUMENT &&
                  wp_test_after_read_pass(core, INT64_MAX) == WP_INVALID_ARGUMENT &&
                  e4_own_len(&q) == own && e5_on(&q, A4, t3),
              NULL, "0.1", "wp_test_after_read_pass with a now that is no time");
    vec_check(wp_test_after_read_pass(core, q.dev.now_ms) == WP_OK && e4_own_len(&q) > own &&
                  e5_on(&q, NULL, 0) && e5_measured(&q, A4) == 13,
              NULL, "6.3", "the last step with the task done: measured %lld",
              (long long)e5_measured(&q, A4));
    own = e4_own_len(&q);
    vec_check(wp_test_after_read_pass(core, q.dev.now_ms) == WP_OK &&
                  wp_test_after_read_pass(core, 0) == WP_OK &&
                  wp_test_after_read_pass(core, INT64_C(9007199254740991)) == WP_OK &&
                  e4_own_len(&q) == own,
              NULL, "6.3", "the last step with no timer wrote a line");

    /* 2.4: a run on a string that is no task id; one that does not fit a wp_id has an empty id.
       6.3 rule 2 ends each at the last step. */
    static const struct {
        const char *json, *id;
    } runs[] = {{"x", "x"},
                {"t00000000000000a", "t00000000000000a"},
                {NOBODY5, NOBODY5},
                {"", ""},
                {A4 "x", ""},
                {"a\\u0000b", ""},
                {"a very long string that is no task id at all", ""}};
    for (size_t i = 0; i < sizeof runs / sizeof runs[0]; i++) {
        const int64_t now = q.dev.now_ms += MIN5;
        snprintf(value, sizeof value, "{\"task\":\"%s\",\"start\":%" PRId64 "}", runs[i].json,
                 now - 5 * MIN5 - (int64_t)i);
        e5_apply(&q, now, "r" ME, "run", value);
        own = e4_own_len(&q);
        vec_check(e5_on(&q, runs[i].id, now - 5 * MIN5 - (int64_t)i), NULL, "2.4",
                  "the run on \"%s\"", runs[i].json);
        vec_check(wp_test_after_read_pass(core, now) == WP_OK && e4_own_len(&q) > own &&
                      e5_on(&q, NULL, 0),
                  NULL, "6.3", "the last step with a run on \"%s\"", runs[i].json);
    }
    e4_close(&q);
}

/* The entry points of the timer after an exit, and with the arguments they refuse. */
static void test_m5_invalid(void)
{
    static const wp_status exits[] = {WP_EXIT_ALREADY_RUNNING, WP_EXIT_NO_LOCAL_DATA, WP_RESTART};
    static e4 q;
    for (size_t e = 0; e < sizeof exits / sizeof exits[0]; e++) {
        e4_fixture(&q);
        wp_core *core = q.core;
        vec_check(e5_edit(&q, "start_timer", "[\"" A4 "\"]"), NULL, "6.1", "setup: the timer");
        core->store.exit = exits[e];
        const unsigned long calls = e4_calls(&q.dev);
        const size_t own = e4_own_len(&q);
        bool running = false;
        wp_id id = e4_id(B4);
        int64_t at = -5, minutes = -5;
        const char *r = NULL;
        vec_check(wp_test_after_read_pass(core, NOW4) == exits[e] &&
                      wp_test_after_read_pass(core, -1) == exits[e],
                  NULL, "1.9", "wp_test_after_read_pass after exit %d", (int)exits[e]);
        vec_check(wp_test_own_run(core, &running, &id, &at) == exits[e] && !running &&
                      strcmp(id.text, B4) == 0 && at == -5,
                  NULL, "1.9", "wp_test_own_run after exit %d", (int)exits[e]);
        vec_check(wp_test_measured_minutes(core, e4_id(A4), &minutes) == exits[e] &&
                      wp_test_measured_minutes(core, e4_id("s00000000000000a1"), &minutes) ==
                          exits[e] &&
                      minutes == -5,
                  NULL, "1.9", "wp_test_measured_minutes after exit %d", (int)exits[e]);
        vec_check(wp_test_user_action(core, "stop_timer", "[]", &r) == exits[e] && r == NULL, NULL,
                  "1.9", "stop_timer after exit %d", (int)exits[e]);
        vec_check(e4_calls(&q.dev) == calls && e4_own_len(&q) == own, NULL, "1.9",
                  "an entry point of the timer did something after exit %d", (int)exits[e]);
        core->store.exit = WP_OK;
        e4_close(&q);
    }
    e4_fixture(&q);
    wp_core *core = q.core;
    bad4 b = {&q, e4_calls(&q.dev), e4_own_len(&q), 0};
    int64_t minutes = -5;
    const char *r = "stale";
    static const char *const not_tasks[] = {"s00000000000000a1", "g00000000000000a1",
                                            "r00000000000000aa", "t00000000000000A1",
                                            "t00000000000000a",  ""};
    for (size_t i = 0; i < sizeof not_tasks / sizeof not_tasks[0]; i++) {
        wp_id id;
        memset(&id, 0, sizeof id);
        memcpy(id.text, not_tasks[i], strlen(not_tasks[i]));
        BAD4(wp_test_measured_minutes(core, id, &minutes));
    }
    wp_id full;
    memset(&full, 't', sizeof full); /* no NUL in the id */
    BAD4(wp_test_measured_minutes(core, full, &minutes));
    vec_check(minutes == -5, NULL, "0.1", "an invalid call set *minutes");
    static const struct {
        const char *name, *args;
    } bad[] = {
        {"start_timer", "[]"},
        {"start_timer", "[null]"},
        {"start_timer", "[\"s00000000000000a1\"]"},
        {"start_timer", "[\"" A4 "\",1]"},
        {"stop_timer", "[\"" A4 "\"]"},
        {"still_working", "[1]"},
        {"stop_now", "[null]"},
        {"save_minutes", "[]"},
        {"save_minutes", "[\"5\"]"},
        {"save_minutes", "[5.5]"},
        {"save_minutes", "[true]"},
        {"save_minutes", "[5,5]"},
        {"save_minutes", "[9007199254740992]"},
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char what[160];
        snprintf(what, sizeof what, "wp_test_user_action(%s, %s)", bad[i].name, bad[i].args);
        bad4_check(&b, what, wp_test_user_action(core, bad[i].name, bad[i].args, &r));
    }
    vec_check(strcmp(r, "stale") == 0, NULL, "0.1", "an invalid call set *result_json");
    e4_close(&q);
}

/* A state for the failing calls: this install's timer on A4 for 125 minutes (the question is
   shown), and a line that ticked A4 three minutes after the start applied with no last step. */
static void e5_fixture(e4 *q)
{
    e4_fixture(q);
    char value[64];
    vec_check(e5_edit(q, "start_timer", "[\"" A4 "\"]"), NULL, "6.1", "setup: the timer");
    snprintf(value, sizeof value, "%" PRId64, NOW4 + 3 * MIN5);
    e5_apply(q, NOW4 + 1, A4, "done", value);
    q->dev.now_ms = NOW4 + 125 * MIN5;
}

typedef enum call5 {
    C5_OWN_RUN,
    C5_MEASURED,
    C5_LAST_STEP,
    C5_STOP,
    C5_STOP_NOW,
    C5_STILL,
    C5_SAVE,
    C5_START,
    C5_COUNT
} call5;

static const char *const call5_name[C5_COUNT] = {"wp_test_own_run",
                                                 "wp_test_measured_minutes",
                                                 "wp_test_after_read_pass",
                                                 "stop_timer",
                                                 "stop_now",
                                                 "still_working",
                                                 "save_minutes",
                                                 "start_timer"};

/* The minutes at which the clean call ends the timer, or -1 when it does not. */
static const int64_t call5_end[C5_COUNT] = {-1, -1, 3, 125, 125, -1, 7, 125};

static wp_status e5_call(e4 *q, call5 which)
{
    const char *r = NULL;
    bool running = false;
    wp_id id;
    int64_t n = 0;
    switch (which) {
    case C5_OWN_RUN:
        return wp_test_own_run(q->core, &running, &id, &n);
    case C5_MEASURED:
        return wp_test_measured_minutes(q->core, e4_id(A4), &n);
    case C5_LAST_STEP:
        return wp_test_after_read_pass(q->core, q->dev.now_ms);
    case C5_STOP:
        return wp_test_user_action(q->core, "stop_timer", "[]", &r);
    case C5_STOP_NOW:
        return wp_test_user_action(q->core, "stop_now", "[]", &r);
    case C5_STILL:
        return wp_test_user_action(q->core, "still_working", "[]", &r);
    case C5_SAVE:
        return wp_test_user_action(q->core, "save_minutes", "[7]", &r);
    default:
        return wp_test_user_action(q->core, "start_timer", "[\"" B4 "\"]", &r);
    }
}

/* After a call that may have failed: the core answers, and the timer is as it was or ended where
   the clean call ends it (measured minutes say where). */
static void e5_check(e4 *q, call5 which, size_t own, bool clean, const char *how, long k)
{
    const bool grown = e4_own_len(q) != own;
    bool running = false;
    wp_id id;
    int64_t at = 0;
    wp_status st = wp_test_own_run(q->core, &running, &id, &at);
    const int64_t measured = e5_measured(q, A4);
    vec_check(st == WP_OK && measured >= 0, NULL, "1.9", "%s, %s %ld: no answer afterwards: %d",
              call5_name[which], how, k, (int)st);
    if (grown)
        vec_check(call5_end[which] >= 0 && measured == call5_end[which] &&
                      (which == C5_START ? running && strcmp(id.text, B4) == 0 : !running),
                  NULL, "6.2", "%s, %s %ld: a line, measured %lld, running %d", call5_name[which],
                  how, k, (long long)measured, (int)running);
    else
        vec_check(running && strcmp(id.text, A4) == 0 && at == NOW4 && measured == 0 &&
                      !(clean && call5_end[which] >= 0),
                  NULL, "6.2", "%s, %s %ld: no line, measured %lld, running %d", call5_name[which],
                  how, k, (long long)measured, (int)running);
}

/* Every allocation of the core, then of SQLite, failing in turn; the cache spoiled (1.9: remade, or
   the app ends when it cannot be); the statements of the cache interrupted one instruction after
   the other. */
static void test_m5_failures(void)
{
    static e4 q;
    for (int which = 0; which < C5_COUNT; which++) {
        e5_fixture(&q);
        size_t own = e4_own_len(&q);
        wp_status st = e5_call(&q, (call5)which);
        vec_check(st == WP_OK, NULL, "0.1", "%s: the clean call gave %d", call5_name[which],
                  (int)st);
        e5_check(&q, (call5)which, own, true, "clean", 0);
        e4_close(&q);
        /* Kinds 2 and 3 are 0 and 1 with the snapshot loaded whole by the call: a patch that
           fails is followed by a load (items.h), so its failures look clean, and three of them
           in a row would end the sweep before the call's later allocations. */
        for (int kinds = 0; kinds < 4; kinds++) {
            const int kind = kinds % 2;
            long clean = 0, failed = 0;
            for (long k = 0; k < 4000 && clean < 3; k++) {
                e5_fixture(&q);
                own = e4_own_len(&q);
                if (kinds >= 2)
                    q.core->items.loaded = false;
                if (kind == 0)
                    wp_buf_fail_after(k);
                else
                    sq_fail_after(k);
                st = e5_call(&q, (call5)which);
                wp_buf_fail_after(-1);
                const bool fired = kind == 0 ? st == WP_NO_MEMORY : sq_countdown < 0;
                sq_fail_after(-1);
                vec_check(st == WP_OK || st == WP_NO_MEMORY, NULL, "0.1",
                          "%s, allocation %d.%ld failing: status %d", call5_name[which], kind, k,
                          (int)st);
                failed += st == WP_NO_MEMORY;
                clean = fired ? 0 : clean + 1;
                e5_check(&q, (call5)which, own, !fired, kind ? "SQLite's allocation" : "allocation",
                         k);
                e4_close(&q);
            }
            vec_check(clean == 3, NULL, "0.1", "%s still fails with 4000 failures of kind %d",
                      call5_name[which], kind);
            (void)failed;
        }
        for (int ends = 0; ends < 2; ends++) {
            for (int loaded = 0; loaded < 2; loaded++) {
                e5_fixture(&q);
                if (loaded) /* the snapshot is read: the error is met by the call's own read */
                    vec_check(e5_measured(&q, A4) == 0, NULL, "6.4", "setup: the snapshot");
                own = e4_own_len(&q);
                e4_spoil_cache(&q);
                q.dev.fail_delete_cache = ends == 1;
                st = e5_call(&q, (call5)which);
                q.dev.fail_delete_cache = false;
                if (loaded && which == C5_MEASURED) /* answered from the snapshot: no read */
                    vec_check(st == WP_OK, NULL, "6.4",
                              "%s on a spoiled cache, the snapshot read: status %d",
                              call5_name[which], (int)st);
                else if (ends)
                    vec_check(st == WP_EXIT_NO_LOCAL_DATA, NULL, "1.9",
                              "%s on a spoiled cache that cannot be deleted: status %d",
                              call5_name[which], (int)st);
                else
                    vec_check(st == WP_OK && q.core->store.exit == WP_OK, NULL, "1.9",
                              "%s on a spoiled cache: status %d", call5_name[which], (int)st);
                e4_close(&q);
            }
        }
        for (int ends = 0; ends < 2; ends++) {
            long exits = 0;
            bool fired = true;
            for (long k = 0; fired; k++) {
                if (k > 20000)
                    vec_die("%s: more than 20000 instructions", call5_name[which]);
                e5_fixture(&q);
                if (which != C5_MEASURED) /* the snapshot is read: the call's own reads are met */
                    vec_check(e5_measured(&q, A4) == 0, NULL, "6.4", "setup: the snapshot");
                own = e4_own_len(&q);
                sqlite3 *db = wp_cache_db(q.core->store.cache);
                const uint64_t serial = q.core->store.cache_serial;
                q.dev.fail_delete_cache = ends == 1;
                if (which == C5_MEASURED) /* a whole load: no patch, which a load follows */
                    q.core->items.loaded = false;
                sqh_arm(db, SQH_INTERRUPT, k);
                st = e5_call(&q, (call5)which);
                fired = sqh_fired();
                if (q.core->store.cache != NULL && q.core->store.cache_serial == serial)
                    sqh_unarm(db);
                else
                    sqh_left = -1;
                q.dev.fail_delete_cache = false;
                vec_check(st == q.core->store.exit &&
                              (st == WP_OK || (ends == 1 && fired && st == WP_EXIT_NO_LOCAL_DATA)),
                          NULL, "1.9", "%s, instruction %ld interrupted (ends %d): status %d",
                          call5_name[which], k, ends, (int)st);
                if (st == WP_OK)
                    e5_check(&q, (call5)which, own, !fired, "instruction", k);
                else
                    exits++;
                e4_close(&q);
            }
            vec_check(ends == 0 || exits > 0, NULL, "1.9", "%s: no interrupted run ended the app",
                      call5_name[which]);
        }
    }
}

/* As test_m4_second_load, with an edit in the rebuild: this install's timer is on D4 and a line that
   ticks D4 is in the folder, not read yet.  The panel's offers meet the spoiled cache in the
   refresh, the rebuild's pass reads the line and its last step ends the timer (6.3 rule 1), so the
   snapshot the refresh read is older than the cache and the entry point reads it again: that can
   run out of memory (WP_NO_MEMORY, nothing answered).  The timer is ended once, at the done time. */
static void test_m5_second_load(void)
{
    static e4 q;
    long failed = 0, clean = 0;
    for (long k = 0; k < 600 && clean < 3; k++) {
        e4_fixture(&q);
        vec_check(e5_edit(&q, "start_timer", "[\"" D4 "\"]") &&
                      wp_open_panel(q.core, e4_day(DAY4)) == WP_OK,
                  NULL, "5.3", "setup: the timer and the panel");
        uint8_t line[1200];
        char value[64];
        snprintf(value, sizeof value, "%" PRId64, NOW4 + 2 * MIN5);
        const size_t n =
            make_line(line, sizeof line, NOW4 + 1, 0, "00000000000000ee", D4, "done", value);
        wp_fake_deliver(wp_fake_folder_find(&q.dev, PATH4), "00000000000000ee.log", line, n);
        q.dev.now_ms = NOW4 + 10 * MIN5;
        int64_t f = 5;
        const char *text = NULL;
        bool amber = false;
        vec_check(wp_test_day(q.core, e4_day(DAY4), &f, &text, &amber) == WP_OK && f == -50, NULL,
                  "5.1", "setup: the day");
        e4_spoil_cache(&q);
        f = 5;
        wp_buf_fail_after(k);
        wp_status st = wp_test_day(q.core, e4_day(DAY4), &f, &text, &amber);
        wp_buf_fail_after(-1);
        vec_check(st == WP_OK ? f == -50 : st == WP_NO_MEMORY && f == 5, NULL, "1.9",
                  "wp_test_day, an edit in the rebuild, allocation %ld failing: status %d, %lld", k,
                  (int)st, (long long)f);
        failed += st == WP_NO_MEMORY;
        clean = st == WP_OK ? clean + 1 : 0;
        vec_check(wp_folder_changed(q.core) == WP_OK &&
                      wp_test_day(q.core, e4_day(DAY4), &f, &text, &amber) == WP_OK && f == -50 &&
                      e5_on(&q, NULL, 0) && e5_measured(&q, D4) == 2,
                  NULL, "6.3", "after allocation %ld failed: the day %lld, measured %lld", k,
                  (long long)f, (long long)e5_measured(&q, D4));
        e4_close(&q);
    }
    vec_check(failed > 0 && clean == 3, NULL, "1.9", "an edit in the rebuild: %ld calls failed",
              failed);
}
#endif

int main(int argc, char **argv)
{
    sq_install();
    const char *vectors = vec_path(argc, argv, "storage.tsv");
    g_dir = argc > 2 ? argv[2] : argv[1];
    app a;
    memset(&a, 0, sizeof a);
    scn_driver driver = {
        .ctx = &a,
        .start = drv_start,
        .stop = drv_stop,
        .read_pass = drv_read_pass,
        .thirty = drv_thirty,
        .edit = drv_edit,
        .change_folder = drv_change,
        .fail_cache = drv_fail_cache,
        .exit = drv_exit,
        .mode = drv_mode,
        .damaged = drv_damaged,
        .transactions = NULL, /* not visible through the API */
        .entries = drv_entries,
        .logs = drv_logs,
    };
    static const struct {
        const char *prefix, *rule;
    } areas[] = {
        {"readpass/", "1.7"}, {"edits/", "1.12"}, {"store/", "1.9"}, {"folderchange/", "3.10"}};
    scn_file_tag = "te-"; /* readpass_test etc. run the same scenarios */
    long skipped_before = scn_skipped;
    for (size_t i = 0; i < sizeof areas / sizeof areas[0]; i++) {
        long ran = scn_ran;
        scn_run(vectors, areas[i].prefix, &driver, g_dir);
        vec_check(scn_ran > ran, NULL, areas[i].rule, "no %s scenario ran", areas[i].prefix);
    }
    long early = scenarios_with_early_faults(vectors);
    vec_check(scn_skipped - skipped_before == early, NULL, "H11",
              "%ld scenarios were skipped; only the %ld that fail the cache before the start "
              "may be",
              scn_skipped - skipped_before, early);
    test_edit_arguments();
    test_edit_values_are_written_in_form();
    test_edit_stamps();
    test_store_shown();
    test_apply_line_and_values();
    test_cache_error_in_apply_line();
    test_clone();
    test_rebuild_out_of_memory();
    test_rebuild_in_unavailable_mode();
    test_host_text_is_copied();
    test_entry_cache_error();
    test_every_entry_after_exit();
    test_entry_arguments();
    test_clone_fails();
    test_spoiled_cache();
    test_entry_points_out_of_memory();
    test_call_without_cache();
    test_edit_arena_out_of_memory();
    test_cache_reads_out_of_memory();
#ifdef WP_HAS_M4_ENTRIES
    test_m4_spoiled_cache();
    test_value_big();
    test_m4_second_load();
    test_m4_offers_with_a_run();
    test_m4_argument_edges();
    test_m5_direct();
    test_m5_invalid();
    test_m5_failures();
    test_m5_second_load();
#endif
#ifdef WP_HAS_M4_ENTRIES
    run_m4_entries(vec_path(argc, argv, "entries4.tsv"));
#endif
    return vec_done("test_entries");
}
