/*
 * The storage scenario runner (docs/PLAN.md harness item H11).  Not part
 * of the core.
 *
 * harness/vectors/gen.py (generator "storage") runs scripted operations
 * on reference/storage.py App over the Python fakes and writes, after
 * every operation, what the device and the app then hold.  This runner
 * replays the same operations on the C fakes (harness/fakes/c/fakes.h)
 * and an implementation reached through a driver, and checks the same
 * things.
 *
 * Each check file brings its own driver, at the level its work order
 * has (the read pass of WO-2.09 on a wp_store it sets up, the public API
 * of WO-2.13, ...).  A driver leaves a callback NULL for what it cannot
 * do: a scenario that needs an operation the driver lacks is skipped
 * (and counted), and a state the driver cannot tell is not checked.
 *
 * The file, storage.tsv (vec.h format, one row per line):
 *
 *   scenario NAME                    a scenario starts; NAME is "area/what"
 *   end                              it ends
 *
 * Operations on the device (done here, on the fakes):
 *   clock NOW_MS UTC_OFFSET_MIN      set the clock (forward or back)
 *   force HEX                        the next random draw gives these bytes
 *   put KEY HEX                      a value in private storage ("-": empty)
 *   lock 0|1                         another process holds the lock
 *   mkdir PATH                       a folder appears
 *   fail_create 0|1                  creating a folder fails
 *   deliver PATH NAME HEX            the sync tool writes the file
 *   remove PATH NAME                 the file goes
 *   damage PATH NAME OFFSET BYTE     one byte changes
 *   power_cut PATH                   unflushed appends are lost
 *   fault PATH KIND [NAME] [N]       a fault of the folder (KIND: available,
 *                                    read_only, fail_append, fail_flush,
 *                                    tear_append, die_in_append,
 *                                    die_after_flush, unreadable,
 *                                    unreadable_from, unopenable, clear)
 *   cache_junk | cache_delete        the cache file is junk / is gone
 *
 * Operations of the app (through the driver):
 *   start                            a process starts (the lock as it is)
 *   stop                             the process ends; its lock is released
 *   read_pass                        a file in the folder changed (1.8)
 *   thirty                           30 seconds passed (1.8, 1.10)
 *   edit NOW N                       one edit (1.12) of the N rows that follow:
 *   write ITEM FIELD VALUE           hex of the item, the field, the value's JSON
 *   change_folder PATH               3.10
 *   fail_cache GOOD FAILING          wp_test_fail_cache; before `start`: from
 *                                    the process's first transaction on
 *
 * What holds after the operation above them ("x" rows):
 *   x died                           the app died in it (a fake's fault)
 *   x exit WORD                      none, already_running, no_local_data, restart
 *   x mode 0|1                       "Folder unavailable" (1.10)
 *   x damaged N                      N of 1.9
 *   x transactions N                 cache transactions begun in this operation
 *   x outcome WORD [L C]             of an edit; L and C when written
 *   x result WORD                    of change_folder: restart, cannot_use, none
 *   x entries N                      the cache holds N entries, these:
 *   x entry ITEM FIELD L C D VALUE   (hex of item, field, value)
 *   x logs N                         the cache records N logs, these:
 *   x log NAME POS HEAD              (HEAD in decimal)
 *   x files PATH N                   the folder holds N files, these:
 *   x file PATH NAME HEX
 *   x nofolder PATH                  no such folder
 *   x privates N / x private KEY HEX app-private values
 *   x locked 0|1
 *
 * Use (in a check file that includes vec.h):
 *   scn_driver d = {...};
 *   scn_run(vec_path(argc, argv, "storage.tsv"), "readpass/", &d, argv[1]);
 *   return vec_done("readpass");
 */
#ifndef WP_TEST_SCENARIO_H
#define WP_TEST_SCENARIO_H

#include "vec.h"
#include "fakes.h"

#include <inttypes.h>

typedef struct scn_write {
    const uint8_t *item;
    size_t item_len;
    const uint8_t *field;
    size_t field_len;
    const uint8_t *value; /* JSON text, as 1.12 step 4 writes it */
    size_t value_len;
} scn_write;

typedef struct scn_entry {
    const uint8_t *item;
    size_t item_len;
    const uint8_t *field;
    size_t field_len;
    int64_t l;
    int64_t c;
    const char *d; /* 16 hex digits */
    const uint8_t *value;
    size_t value_len;
} scn_entry;

typedef struct scn_driver {
    void *ctx;
    /* The app's operations.  NULL: the driver cannot (skip the scenario). */
    /* A process starts on the device's host.  `good` and `failing`: cache
       faults from its first transaction on ((0, 0): none).  False when
       the driver cannot inject those (skip). */
    bool (*start)(void *ctx, wp_fake *device, size_t good, size_t failing);
    /* The process ends (also after it died or exited): drop the core. */
    void (*stop)(void *ctx);
    void (*read_pass)(void *ctx);
    void (*thirty)(void *ctx);
    /* `*outcome`: written, dropped, refused, disabled, behind, failed,
       rebuilt.  *l and *c when written. */
    void (*edit)(void *ctx, int64_t now, const scn_write *writes, size_t count,
                 const char **outcome, int64_t *l, int64_t *c);
    /* `*result`: restart, cannot_use, none. */
    void (*change_folder)(void *ctx, const char *path, const char **result);
    void (*fail_cache)(void *ctx, size_t good, size_t failing);

    /* What the app holds.  NULL or false: not known (not checked). */
    bool (*exit)(void *ctx, const char **word);
    bool (*mode)(void *ctx, bool *unavailable);
    bool (*damaged)(void *ctx, int64_t *n);
    /* Cache transactions begun since the process started. */
    bool (*transactions)(void *ctx, uint64_t *n);
    bool (*entries)(void *ctx, void (*each)(void *arg, const scn_entry *e), void *arg);
    bool (*logs)(void *ctx, void (*each)(void *arg, const char *name, uint64_t pos, uint32_t head),
                 void *arg);
} scn_driver;

/* ---- The runner ------------------------------------------------------------ */

static long scn_skipped = 0;
static long scn_ran = 0;

typedef struct scn_bytes_list {
    char **rows; /* one canonical text per entry or log, for comparison */
    size_t count;
    size_t cap;
} scn_bytes_list;

static inline void scn_list_add(scn_bytes_list *list, const char *text)
{
    if (list->count == list->cap) {
        size_t cap = list->cap ? list->cap * 2 : 16;
        char **p = realloc(list->rows, cap * sizeof *p);
        if (!p)
            vec_die("out of memory");
        list->rows = p;
        list->cap = cap;
    }
    size_t n = strlen(text) + 1;
    char *copy = malloc(n);
    if (!copy)
        vec_die("out of memory");
    memcpy(copy, text, n);
    list->rows[list->count++] = copy;
}

static inline void scn_list_free(scn_bytes_list *list)
{
    for (size_t i = 0; i < list->count; i++)
        free(list->rows[i]);
    free(list->rows);
    memset(list, 0, sizeof *list);
}

static inline int scn_cmp(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* Hex of bytes into a fresh string ("-" for none, as gen.py writes). */
static inline char *scn_hex(const uint8_t *data, size_t len)
{
    char *s = malloc(len * 2 + 2);
    if (!s)
        vec_die("out of memory");
    if (len == 0) {
        strcpy(s, "-");
        return s;
    }
    for (size_t i = 0; i < len; i++)
        snprintf(s + 2 * i, 3, "%02x", data[i]);
    return s;
}

static inline void scn_each_entry(void *arg, const scn_entry *e)
{
    char *item = scn_hex(e->item, e->item_len);
    char *field = scn_hex(e->field, e->field_len);
    char *value = scn_hex(e->value, e->value_len);
    size_t n = strlen(item) + strlen(field) + strlen(value) + 96;
    char *row = malloc(n);
    if (!row)
        vec_die("out of memory");
    snprintf(row, n, "%s %s %" PRId64 " %" PRId64 " %.16s %s", item, field, e->l, e->c,
             e->d ? e->d : "", value);
    scn_list_add(arg, row);
    free(row);
    free(item);
    free(field);
    free(value);
}

static inline void scn_each_log(void *arg, const char *name, uint64_t pos, uint32_t head)
{
    size_t n = strlen(name) + 64;
    char *row = malloc(n);
    if (!row)
        vec_die("out of memory");
    snprintf(row, n, "%s %" PRIu64 " %" PRIu32, name, pos, head);
    scn_list_add(arg, row);
    free(row);
}

/* Compare what the driver gave with what the rows said, as sets. */
static inline void scn_compare(scn_bytes_list *want, scn_bytes_list *got, const vec_file *at,
                               const char *what, const char *scenario)
{
    if (want->count > 1)
        qsort(want->rows, want->count, sizeof *want->rows, scn_cmp);
    if (got->count > 1)
        qsort(got->rows, got->count, sizeof *got->rows, scn_cmp);
    size_t i = 0, k = 0;
    bool same = want->count == got->count;
    const char *first_want = NULL, *first_got = NULL;
    while (i < want->count || k < got->count) {
        int c = i == want->count ? 1 : k == got->count ? -1 : strcmp(want->rows[i], got->rows[k]);
        if (c == 0) {
            i++;
            k++;
            continue;
        }
        same = false;
        if (c < 0) {
            if (!first_want)
                first_want = want->rows[i];
            i++;
        } else {
            if (!first_got)
                first_got = got->rows[k];
            k++;
        }
    }
    vec_check(same, at, "S1", "%s: %s: expected %zu, got %zu; missing \"%s\", unexpected \"%s\"",
              scenario, what, want->count, got->count, first_want ? first_want : "",
              first_got ? first_got : "");
}

typedef struct scn_state {
    const scn_driver *d;
    wp_fake device;
    bool running;                   /* a process is there (started, not stopped) */
    bool holds_lock;                /* it took the lock */
    bool died;                      /* it died in the last operation */
    size_t pend_good, pend_failing; /* fail_cache before start */
    uint64_t tx_before;             /* driver transactions before the operation */
    bool tx_known;
    char name[256];
    bool skip; /* the driver cannot run this scenario */
    /* "x entries"/"x logs" collected until the next non-entry row. */
    scn_bytes_list want_entries, want_logs;
    bool want_entries_open, want_logs_open;
    bool died_expected;      /* an "x died" row followed the operation */
    const char *last_result; /* of the last edit or change_folder */
    int64_t last_l, last_c;
} scn_state;

static inline const char *scn_field(const vec_file *v, int i)
{
    return vec_str(v, i);
}

static inline bool scn_bool(const vec_file *v, int i)
{
    long long n = vec_int(v, i);
    if (n != 0 && n != 1)
        vec_die("%s:%ld: field %d is not 0 or 1", v->path, v->number, i);
    return n == 1;
}

static inline size_t scn_size(const vec_file *v, int i)
{
    long long n = vec_int(v, i);
    if (n < 0)
        vec_die("%s:%ld: field %d is negative", v->path, v->number, i);
    return (size_t)n;
}

static inline wp_fake_folder *scn_folder(scn_state *s, const vec_file *v, int i)
{
    wp_fake_folder *d = wp_fake_folder_find(&s->device, scn_field(v, i));
    if (!d)
        vec_die("%s:%ld: no folder %s", v->path, v->number, scn_field(v, i));
    return d;
}

/* The process ends: drop the core; the system releases its lock. */
static inline void scn_end_process(scn_state *s)
{
    if (!s->running)
        return;
    if (s->d->stop)
        s->d->stop(s->d->ctx);
    s->running = false;
    wp_fake_restart(&s->device);
    if (s->holds_lock)
        s->device.locked = false;
    s->holds_lock = false;
}

static inline void scn_fault(scn_state *s, const vec_file *v)
{
    wp_fake_folder *d = scn_folder(s, v, 1);
    const char *kind = scn_field(v, 2);
    if (strcmp(kind, "available") == 0)
        d->available = scn_bool(v, 3);
    else if (strcmp(kind, "read_only") == 0)
        d->read_only = scn_bool(v, 3);
    else if (strcmp(kind, "fail_append") == 0)
        d->fail_append = (long)vec_int(v, 3);
    else if (strcmp(kind, "fail_flush") == 0)
        d->fail_flush = (long)vec_int(v, 3);
    else if (strcmp(kind, "tear_append") == 0) {
        d->has_tear_append = true;
        d->tear_append = scn_size(v, 3);
    } else if (strcmp(kind, "die_in_append") == 0) {
        d->has_die_in_append = true;
        d->die_in_append = (long)vec_int(v, 3);
    } else if (strcmp(kind, "die_after_flush") == 0)
        d->die_after_flush = true;
    else if (strcmp(kind, "unreadable") == 0)
        wp_fake_file_at(d, scn_field(v, 3))->unreadable = scn_bool(v, 4);
    else if (strcmp(kind, "unreadable_from") == 0) {
        wp_fake_file *file = wp_fake_file_at(d, scn_field(v, 3));
        long long k = vec_int(v, 4);
        file->has_unreadable_from = k >= 0;
        file->unreadable_from = k >= 0 ? (uint64_t)k : 0;
    } else if (strcmp(kind, "unopenable") == 0)
        wp_fake_file_at(d, scn_field(v, 3))->unopenable = scn_bool(v, 4);
    else if (strcmp(kind, "clear") == 0)
        wp_fake_clear_faults(d);
    else
        vec_die("%s:%ld: unknown fault %s", v->path, v->number, kind);
}

/* Before an operation of the app: note the driver's transaction count. */
static inline void scn_before(scn_state *s)
{
    s->died = false;
    s->tx_known = s->running && s->d->transactions && s->d->transactions(s->d->ctx, &s->tx_before);
}

/* After an operation of the app: a process that died is gone. */
static inline void scn_after(scn_state *s)
{
    if (s->device.dead) {
        s->died = true;
        scn_end_process(s);
    }
}

/* Rows of the operation's expectations that need the app.  False when not
   known: the check is skipped. */
static inline void scn_expect(scn_state *s, const vec_file *v)
{
    const scn_driver *d = s->d;
    const char *what = scn_field(v, 1);
    bool alive = s->running;
    if (strcmp(what, "died") == 0) {
        s->died_expected = true;
        vec_check(s->died, v, "1.8", "%s: the app should have died", s->name);
        return;
    }
    if (strcmp(what, "outcome") == 0) {
        const char *want = scn_field(v, 2);
        const char *got = s->last_result ? s->last_result : "(null)";
        bool ok = strcmp(got, want) == 0;
        if (ok && strcmp(want, "written") == 0)
            ok = s->last_l == vec_int(v, 3) && s->last_c == vec_int(v, 4);
        vec_check(ok, v, "1.12", "%s: edit %s %s %s, got %s %" PRId64 " %" PRId64, s->name, want,
                  v->count > 3 ? scn_field(v, 3) : "", v->count > 4 ? scn_field(v, 4) : "", got,
                  s->last_l, s->last_c);
        return;
    }
    if (strcmp(what, "result") == 0) {
        const char *got = s->last_result ? s->last_result : "(null)";
        vec_check(strcmp(got, scn_field(v, 2)) == 0, v, "3.10", "%s: change folder %s, got %s",
                  s->name, scn_field(v, 2), got);
        return;
    }
    if (strcmp(what, "exit") == 0) {
        const char *word = NULL;
        if (alive && d->exit && d->exit(d->ctx, &word))
            vec_check(word && strcmp(word, scn_field(v, 2)) == 0, v, "1.9", "%s: exit %s, got %s",
                      s->name, scn_field(v, 2), word ? word : "(null)");
        return;
    }
    if (strcmp(what, "mode") == 0) {
        bool m;
        if (alive && d->mode && d->mode(d->ctx, &m))
            vec_check(m == scn_bool(v, 2), v, "1.10", "%s: Folder unavailable %d, got %d", s->name,
                      (int)scn_bool(v, 2), (int)m);
        return;
    }
    if (strcmp(what, "damaged") == 0) {
        int64_t n;
        if (alive && d->damaged && d->damaged(d->ctx, &n))
            vec_check(n == vec_int(v, 2), v, "1.9", "%s: N %lld, got %" PRId64, s->name,
                      vec_int(v, 2), n);
        return;
    }
    if (strcmp(what, "transactions") == 0) {
        uint64_t n;
        if (alive && s->tx_known && d->transactions(d->ctx, &n))
            vec_check(n - s->tx_before == (uint64_t)vec_int(v, 2), v, "1.9",
                      "%s: %lld cache transactions, got %" PRIu64, s->name, vec_int(v, 2),
                      n - s->tx_before);
        return;
    }
    if (strcmp(what, "entries") == 0) {
        s->want_entries_open = true;
        return;
    }
    if (strcmp(what, "entry") == 0) {
        char row[8192];
        int n = snprintf(row, sizeof row, "%s %s %s %s %s %s", scn_field(v, 2), scn_field(v, 3),
                         scn_field(v, 4), scn_field(v, 5), scn_field(v, 6), scn_field(v, 7));
        if (n < 0 || (size_t)n >= sizeof row)
            vec_die("%s:%ld: entry too long", v->path, v->number);
        scn_list_add(&s->want_entries, row);
        return;
    }
    if (strcmp(what, "logs") == 0) {
        s->want_logs_open = true;
        return;
    }
    if (strcmp(what, "log") == 0) {
        char row[1024];
        int n = snprintf(row, sizeof row, "%s %s %s", scn_field(v, 2), scn_field(v, 3),
                         scn_field(v, 4));
        if (n < 0 || (size_t)n >= sizeof row)
            vec_die("%s:%ld: log row too long", v->path, v->number);
        scn_list_add(&s->want_logs, row);
        return;
    }
    vec_die("%s:%ld: unknown expectation %s", v->path, v->number, what);
}

/* Expectations on the device: checked here, whatever the driver can do. */
static inline bool scn_expect_device(scn_state *s, const vec_file *v)
{
    const char *what = scn_field(v, 1);
    if (strcmp(what, "files") == 0) {
        wp_fake_folder *d = wp_fake_folder_find(&s->device, scn_field(v, 2));
        size_t n = 0;
        if (d)
            for (size_t i = 0; i < d->count; i++)
                n += d->files[i]->exists;
        vec_check(d && n == scn_size(v, 3), v, "1.12", "%s: %s holds %zu files, expected %zu",
                  s->name, scn_field(v, 2), n, scn_size(v, 3));
        return true;
    }
    if (strcmp(what, "file") == 0) {
        wp_fake_folder *d = wp_fake_folder_find(&s->device, scn_field(v, 2));
        wp_fake_file *file = d ? wp_fake_file_find(d, scn_field(v, 3)) : NULL;
        size_t len;
        uint8_t *want = vec_bytes(v, 4, &len);
        bool ok = file && file->exists && file->len == len &&
                  (len == 0 || memcmp(file->data, want, len) == 0);
        if (!ok) {
            char *got = file && file->exists ? scn_hex(file->data, file->len) : NULL;
            vec_check(false, v, "1.12", "%s: file %s/%s is %s", s->name, scn_field(v, 2),
                      scn_field(v, 3), got ? got : "missing");
            free(got);
        } else {
            vec_check(true, v, "1.12", "");
        }
        free(want);
        return true;
    }
    if (strcmp(what, "nofolder") == 0) {
        vec_check(wp_fake_folder_find(&s->device, scn_field(v, 2)) == NULL, v, "1.1",
                  "%s: folder %s should not exist", s->name, scn_field(v, 2));
        return true;
    }
    if (strcmp(what, "privates") == 0) {
        vec_check(s->device.value_count == scn_size(v, 2), v, "1.2",
                  "%s: %zu private values, expected %zu", s->name, s->device.value_count,
                  scn_size(v, 2));
        return true;
    }
    if (strcmp(what, "private") == 0) {
        size_t len, glen;
        uint8_t *want = vec_bytes(v, 3, &len);
        const uint8_t *got = wp_fake_get(&s->device, scn_field(v, 2), &glen);
        vec_check(got && glen == len && (len == 0 || memcmp(got, want, len) == 0), v, "1.2",
                  "%s: private value \"%s\" differs", s->name, scn_field(v, 2));
        free(want);
        return true;
    }
    if (strcmp(what, "locked") == 0) {
        vec_check(s->device.locked == scn_bool(v, 2), v, "1.13", "%s: locked %d, expected %d",
                  s->name, (int)s->device.locked, (int)scn_bool(v, 2));
        return true;
    }
    return false;
}

/* Close the "x entries" and "x logs" lists: ask the driver and compare. */
static inline void scn_flush_lists(scn_state *s, const vec_file *v)
{
    const scn_driver *d = s->d;
    if (s->want_entries_open) {
        scn_bytes_list got = {0};
        if (s->running && d->entries && d->entries(d->ctx, scn_each_entry, &got))
            scn_compare(&s->want_entries, &got, v, "entries", s->name);
        scn_list_free(&got);
    }
    if (s->want_logs_open) {
        scn_bytes_list got = {0};
        if (s->running && d->logs && d->logs(d->ctx, scn_each_log, &got))
            scn_compare(&s->want_logs, &got, v, "logs", s->name);
        scn_list_free(&got);
    }
    scn_list_free(&s->want_entries);
    scn_list_free(&s->want_logs);
    s->want_entries_open = s->want_logs_open = false;
}

/* Does the driver have what this operation needs? */
static inline bool scn_can(const scn_driver *d, const char *op)
{
    if (strcmp(op, "start") == 0)
        return d->start != NULL;
    if (strcmp(op, "read_pass") == 0)
        return d->read_pass != NULL;
    if (strcmp(op, "thirty") == 0)
        return d->thirty != NULL;
    if (strcmp(op, "edit") == 0)
        return d->edit != NULL;
    if (strcmp(op, "change_folder") == 0)
        return d->change_folder != NULL;
    if (strcmp(op, "fail_cache") == 0)
        return d->fail_cache != NULL;
    return true;
}

static inline void scn_device_op(scn_state *s, const vec_file *v, const char *op)
{
    wp_fake *f = &s->device;
    if (strcmp(op, "clock") == 0) {
        f->now_ms = vec_int(v, 1);
        f->utc_offset_min = (int)vec_int(v, 2);
    } else if (strcmp(op, "force") == 0) {
        size_t len;
        uint8_t *b = vec_bytes(v, 1, &len);
        wp_fake_force(f, b, len);
        free(b);
    } else if (strcmp(op, "put") == 0) {
        size_t len;
        uint8_t *b = vec_bytes(v, 2, &len);
        wp_fake_put(f, scn_field(v, 1), b, len);
        free(b);
    } else if (strcmp(op, "lock") == 0) {
        f->locked = scn_bool(v, 1);
    } else if (strcmp(op, "mkdir") == 0) {
        wp_fake_mkdir(f, scn_field(v, 1));
    } else if (strcmp(op, "fail_create") == 0) {
        f->fail_create = scn_bool(v, 1);
    } else if (strcmp(op, "deliver") == 0) {
        size_t len;
        uint8_t *b = vec_bytes(v, 3, &len);
        wp_fake_deliver(scn_folder(s, v, 1), scn_field(v, 2), b, len);
        free(b);
    } else if (strcmp(op, "remove") == 0) {
        wp_fake_remove(scn_folder(s, v, 1), scn_field(v, 2));
    } else if (strcmp(op, "damage") == 0) {
        wp_fake_damage(scn_folder(s, v, 1), scn_field(v, 2), scn_size(v, 3),
                       (uint8_t)vec_int(v, 4));
    } else if (strcmp(op, "power_cut") == 0) {
        wp_fake_power_cut(scn_folder(s, v, 1));
    } else if (strcmp(op, "fault") == 0) {
        scn_fault(s, v);
    } else if (strcmp(op, "cache_junk") == 0) {
        wp_fake_cache_junk(f);
    } else if (strcmp(op, "cache_delete") == 0) {
        wp_fake_cache_delete(f);
    } else {
        vec_die("%s:%ld: unknown operation %s", v->path, v->number, op);
    }
}

/* Run one app operation; `v` is at its row.  Reads the write rows of an
   edit. */
static inline void scn_app_op(scn_state *s, vec_file *v, const char *op)
{
    const scn_driver *d = s->d;
    if (strcmp(op, "start") == 0) {
        scn_end_process(s);
        bool was_locked = s->device.locked;
        s->died = false;
        if (!d->start(d->ctx, &s->device, s->pend_good, s->pend_failing)) {
            s->skip = true;
            return;
        }
        s->pend_good = s->pend_failing = 0;
        s->running = true;
        s->holds_lock = !was_locked && s->device.locked;
        /* Transactions of a start count from 0. */
        s->tx_before = 0;
        s->tx_known = d->transactions != NULL;
        scn_after(s);
        return;
    }
    if (strcmp(op, "stop") == 0) {
        scn_end_process(s);
        return;
    }
    if (strcmp(op, "fail_cache") == 0) {
        size_t good = scn_size(v, 1), failing = scn_size(v, 2);
        if (s->running)
            d->fail_cache(d->ctx, good, failing);
        else {
            s->pend_good = good;
            s->pend_failing = failing;
        }
        return;
    }
    if (!s->running)
        vec_die("%s:%ld: %s with no process", v->path, v->number, op);
    scn_before(s);
    s->last_result = NULL;
    s->last_l = s->last_c = -1;
    if (strcmp(op, "read_pass") == 0) {
        d->read_pass(d->ctx);
    } else if (strcmp(op, "thirty") == 0) {
        d->thirty(d->ctx);
    } else if (strcmp(op, "change_folder") == 0) {
        const char *result = NULL;
        d->change_folder(d->ctx, scn_field(v, 1), &result);
        s->last_result = result;
    } else if (strcmp(op, "edit") == 0) {
        int64_t now = vec_int(v, 1);
        size_t count = scn_size(v, 2);
        scn_write *w = calloc(count ? count : 1, sizeof *w);
        uint8_t **owned = calloc(count * 3 + 1, sizeof *owned);
        if (!w || !owned)
            vec_die("out of memory");
        for (size_t i = 0; i < count; i++) {
            if (!vec_next(v) || strcmp(vec_str(v, 0), "write") != 0)
                vec_die("%s:%ld: edit needs %zu write rows", v->path, v->number, count);
            owned[3 * i] = vec_bytes(v, 1, &w[i].item_len);
            owned[3 * i + 1] = vec_bytes(v, 2, &w[i].field_len);
            owned[3 * i + 2] = vec_bytes(v, 3, &w[i].value_len);
            w[i].item = owned[3 * i];
            w[i].field = owned[3 * i + 1];
            w[i].value = owned[3 * i + 2];
        }
        const char *outcome = NULL;
        int64_t l = -1, c = -1;
        d->edit(d->ctx, now, w, count, &outcome, &l, &c);
        s->last_result = outcome;
        s->last_l = l;
        s->last_c = c;
        for (size_t i = 0; i < count * 3; i++)
            free(owned[i]);
        free(owned);
        free(w);
    }
    scn_after(s);
}

/* The end of an operation's "x" rows. */
static inline void scn_close_op(scn_state *s, const vec_file *v)
{
    scn_flush_lists(s, v);
    if (s->died && !s->died_expected)
        vec_check(false, v, "1.8", "%s: the app died where the reference lives on", s->name);
    s->died = false;
    s->died_expected = false;
}

/* Replay every scenario of `path` whose name starts with `prefix` on a
   fresh device whose cache file is in `dir` (":memory:" when NULL). */
/* Put in front of each cache file name, so two test programs that run the
   same scenarios at once (ctest -j) never share a cache file. */
static const char *scn_file_tag = "";

static inline void scn_run(const char *path, const char *prefix, const scn_driver *d,
                           const char *dir)
{
    vec_file v;
    vec_open(&v, path);
    scn_state s;
    memset(&s, 0, sizeof s);
    s.d = d;
    bool in = false, mine = false;
    long n = 0, ran = scn_ran, skipped = scn_skipped;
    char cache[4096];
    while (vec_next(&v)) {
        const char *op = vec_str(&v, 0);
        if (strcmp(op, "scenario") == 0) {
            if (in)
                vec_die("%s:%ld: scenario inside a scenario", v.path, v.number);
            in = true;
            mine = strncmp(vec_str(&v, 1), prefix, strlen(prefix)) == 0;
            if (!mine)
                continue;
            snprintf(s.name, sizeof s.name, "%s", vec_str(&v, 1));
            if (dir) {
                int k = snprintf(cache, sizeof cache, "%s/scn-%s%s-%ld.sqlite", dir, scn_file_tag,
                                 prefix, n++);
                if (k < 0 || (size_t)k >= sizeof cache)
                    vec_die("cache path too long");
                for (char *p = cache + strlen(dir) + 1; *p; p++) /* tag, prefix */
                    if (*p == '/')
                        *p = '_';
            } else {
                snprintf(cache, sizeof cache, ":memory:");
            }
            wp_fake_init(&s.device, cache, 1);
            s.skip = false;
            s.pend_good = s.pend_failing = 0; /* a skipped start leaves them set */
            continue;
        }
        if (!in)
            vec_die("%s:%ld: %s outside a scenario", v.path, v.number, op);
        if (strcmp(op, "end") == 0) {
            in = false;
            if (!mine)
                continue;
            scn_close_op(&s, &v);
            scn_end_process(&s);
            wp_fake_cache_delete(&s.device);
            wp_fake_free(&s.device);
            if (s.skip)
                scn_skipped++;
            else
                scn_ran++;
            continue;
        }
        if (!mine || s.skip)
            continue;
        if (strcmp(op, "x") == 0) {
            if (!scn_expect_device(&s, &v))
                scn_expect(&s, &v);
            continue;
        }
        scn_close_op(&s, &v);
        if (strcmp(op, "write") == 0)
            vec_die("%s:%ld: write outside an edit", v.path, v.number);
        if (!scn_can(d, op)) {
            s.skip = true;
            continue;
        }
        if (strcmp(op, "start") == 0 || strcmp(op, "stop") == 0 || strcmp(op, "read_pass") == 0 ||
            strcmp(op, "thirty") == 0 || strcmp(op, "edit") == 0 ||
            strcmp(op, "change_folder") == 0 || strcmp(op, "fail_cache") == 0)
            scn_app_op(&s, &v, op);
        else
            scn_device_op(&s, &v, op);
    }
    if (in)
        vec_die("%s: the last scenario has no end", path);
    printf("scenarios %s: %ld run, %ld skipped (the driver lacks an operation)\n", prefix,
           scn_ran - ran, scn_skipped - skipped);
}

/* Every row of the file is one this runner knows, with its fields: so
   that the generator and the runner cannot drift apart unnoticed (the
   self-test of the fakes runs this; a check file need not). */
static inline void scn_check_file(const char *path)
{
    static const struct {
        const char *op;
        int min, max; /* fields, the op included */
    } known[] = {
        {"scenario", 2, 2}, {"end", 1, 1},           {"clock", 3, 3},        {"force", 2, 2},
        {"put", 3, 3},      {"lock", 2, 2},          {"mkdir", 2, 2},        {"fail_create", 2, 2},
        {"deliver", 4, 4},  {"remove", 3, 3},        {"damage", 5, 5},       {"power_cut", 2, 2},
        {"fault", 3, 5},    {"cache_junk", 1, 1},    {"cache_delete", 1, 1}, {"start", 1, 1},
        {"stop", 1, 1},     {"read_pass", 1, 1},     {"thirty", 1, 1},       {"edit", 3, 3},
        {"write", 4, 4},    {"change_folder", 2, 2}, {"fail_cache", 3, 3},
    };
    static const struct {
        const char *what;
        int min, max;
    } expects[] = {
        {"died", 2, 2},         {"exit", 3, 3},     {"mode", 3, 3},     {"damaged", 3, 3},
        {"transactions", 3, 3}, {"outcome", 3, 5},  {"result", 3, 3},   {"entries", 3, 3},
        {"entry", 8, 8},        {"logs", 3, 3},     {"log", 5, 5},      {"files", 4, 4},
        {"file", 5, 5},         {"nofolder", 3, 3}, {"privates", 3, 3}, {"private", 4, 4},
        {"locked", 3, 3},
    };
    vec_file v;
    vec_open(&v, path);
    long scenarios = 0;
    while (vec_next(&v)) {
        const char *op = vec_str(&v, 0);
        bool ok = false;
        if (strcmp(op, "x") == 0) {
            const char *what = vec_str(&v, 1);
            for (size_t i = 0; i < sizeof expects / sizeof expects[0]; i++)
                if (strcmp(what, expects[i].what) == 0)
                    ok = v.count >= expects[i].min && v.count <= expects[i].max;
        } else {
            for (size_t i = 0; i < sizeof known / sizeof known[0]; i++)
                if (strcmp(op, known[i].op) == 0)
                    ok = v.count >= known[i].min && v.count <= known[i].max;
        }
        scenarios += strcmp(op, "scenario") == 0;
        vec_check(ok, &v, "H11", "row \"%s\" with %d fields is not one the runner knows", op,
                  v.count);
    }
    vec_check(scenarios > 0, NULL, "H11", "%s holds no scenario", path);
}

#endif
