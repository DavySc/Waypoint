// covers: 1.3, 1.5, 1.7, 1.9, 1.10, 1.12, S3, S5
/* Checks of WO-2.10 (core/src/edits.h): the six steps of an edit (1.12) on
   the C fakes of H11.  The scenarios of harness/vectors storage.tsv (area
   "edits/") are replayed through the model of WO-2.11 (app_model.h: start-up,
   read pass, rebuild, mode and what runs after an action) with the edit
   done by wp_edits_make, and compare what the reference recorded: outcome
   and stamp, entries, pos and head per log, mode, exit, the count of cache
   transactions and the bytes of every file (so the line is the one of the
   reference's write_line).  Direct checks follow: every outcome and what it
   leaves behind, the host calls an edit makes, the own log in every state
   step 2 must catch, the stamp at its limits, step 5 failing, step 6 failing
   in and out of the last step of a rebuilding pass, and every allocation
   failing in turn.

   edits_test VECTOR_DIR [CACHE_DIR]
   The cache files of the scenarios go to CACHE_DIR (default: VECTOR_DIR); the checks of the logs of the cache need a file, not memory. */
#include <sqlite3.h>

#include "scenario.h"
#include "sqfail.h"

#include "app_model.h"
#include "crc32.h"
#include "edits.h"
#include "line_build.h"

#define OTHER "00000000000000bb.log"
#define OTHER_ID "00000000000000bb"
#define LIMIT ((int64_t)9007199254740991)
#define T ((int64_t)1800000000000)
#define NONE_YET ((wp_edits_outcome)99)

/* ---- The driver: the edit of the scenarios --------------------------------- */

static const char *outcome_word(wp_edits_outcome o)
{
    switch (o) {
    case WP_EDITS_WRITTEN:
        return "written";
    case WP_EDITS_DROPPED:
        return "dropped";
    case WP_EDITS_REFUSED:
        return "refused";
    case WP_EDITS_DISABLED:
        return "disabled";
    case WP_EDITS_BEHIND:
        return "behind";
    case WP_EDITS_FAILED:
        return "failed";
    case WP_EDITS_REBUILT:
        return "rebuilt";
    }
    return "(unknown)";
}

static void drv_edit(void *ctx, int64_t now, const scn_write *writes, size_t count,
                     const char **outcome, int64_t *l, int64_t *c)
{
    app *a = ctx;
    wp_out_write *w = calloc(count, sizeof *w);
    bool *kept = calloc(count, sizeof *kept);
    if (!w || !kept)
        vec_die("out of memory");
    for (size_t i = 0; i < count; i++)
        w[i] = (wp_out_write){writes[i].item,      writes[i].item_len, writes[i].field,
                              writes[i].field_len, writes[i].value,    writes[i].value_len};
    wp_edits_outcome o = NONE_YET;
    wp_stamp st = {-1, -1, {0}};
    wp_err e = wp_edits_make(&a->store, wp_hlc_now(now), w, count, kept, &o, &st);
    vec_check(e == WP_ERR_OK, NULL, "1.12", "wp_edits_make gave error %d", (int)e);
    if (e == WP_ERR_OK) {
        *outcome = outcome_word(o);
        if (o == WP_EDITS_WRITTEN) {
            *l = st.l;
            *c = st.c;
        }
    }
    app_after_action(a);
    free(w);
    free(kept);
}

/* ---- Helpers of the direct checks ------------------------------------------- */

/* A valid line (1.3) with one write of `value` (JSON text) to (item, field). */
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
    uint32_t crc = wp_crc32((const uint8_t *)json, (size_t)n);
    int m = snprintf((char *)out, cap, "%08" PRIx32 " %s\n", crc, json);
    if (m < 0 || (size_t)m >= cap)
        vec_die("line too long");
    return (size_t)m;
}

static wp_out_write W(const char *item, const char *field, const char *value)
{
    return (wp_out_write){(const uint8_t *)item, strlen(item),           (const uint8_t *)field,
                          strlen(field),         (const uint8_t *)value, strlen(value)};
}

static const char *TASK = "t0000000000000001";
static const char *TASK2 = "t0000000000000002";

/* What the host was asked, as the difference of the fakes' counters. */
typedef struct calls {
    unsigned long n[WP_FAKE_CALL_COUNT];
} calls;

static calls calls_now(const wp_fake *dev)
{
    calls c;
    memcpy(c.n, dev->calls, sizeof c.n);
    return c;
}

static unsigned long calls_since(const wp_fake *dev, const calls *before, int which)
{
    return dev->calls[which] - before->n[which];
}

static unsigned long folder_calls_since(const wp_fake *dev, const calls *before)
{
    return calls_since(dev, before, WP_FAKE_CALL_LIST) +
           calls_since(dev, before, WP_FAKE_CALL_CREATE) +
           calls_since(dev, before, WP_FAKE_CALL_CAN_WRITE) +
           calls_since(dev, before, WP_FAKE_CALL_SIZE) +
           calls_since(dev, before, WP_FAKE_CALL_READ) +
           calls_since(dev, before, WP_FAKE_CALL_APPEND) +
           calls_since(dev, before, WP_FAKE_CALL_FLUSH);
}

/* The value text of an entry in a fresh buffer, NULL when there is none. */
static char *entry_text(app *a, const char *item, const char *field)
{
    wp_arena *arena = a->store.arena;
    bool found = false;
    wp_stamp stamp;
    const uint8_t *value = NULL;
    size_t len = 0;
    wp_arena_reset(arena);
    if (wp_entries_get(a->store.cache, (const uint8_t *)item, strlen(item), (const uint8_t *)field,
                       strlen(field), arena, &found, &stamp, &value, &len) != WP_ERR_OK)
        vec_die("wp_entries_get failed");
    if (!found)
        return NULL;
    char *s = malloc(len + 1);
    if (!s)
        vec_die("out of memory");
    memcpy(s, value, len);
    s[len] = '\0';
    return s;
}

static bool entry_is(app *a, const char *item, const char *field, const char *want)
{
    char *s = entry_text(a, item, field);
    bool ok = s && strcmp(s, want) == 0;
    free(s);
    return ok;
}

static bool entry_stamp(app *a, const char *item, const char *field, wp_stamp *stamp)
{
    wp_arena *arena = a->store.arena;
    bool found = false;
    const uint8_t *value = NULL;
    size_t len = 0;
    wp_arena_reset(arena);
    if (wp_entries_get(a->store.cache, (const uint8_t *)item, strlen(item), (const uint8_t *)field,
                       strlen(field), arena, &found, stamp, &value, &len) != WP_ERR_OK)
        vec_die("wp_entries_get failed");
    return found;
}

static void count_entry(void *arg, const uint8_t *item, size_t item_len, const uint8_t *field,
                        size_t field_len, const wp_stamp *stamp, const uint8_t *value,
                        size_t value_len)
{
    (void)item;
    (void)item_len;
    (void)field;
    (void)field_len;
    (void)stamp;
    (void)value;
    (void)value_len;
    ++*(size_t *)arg;
}

static size_t entries_of(app *a)
{
    size_t n = 0;
    if (wp_entries_each(a->store.cache, count_entry, &n) != WP_ERR_OK)
        vec_die("cannot count the entries");
    return n;
}

static const wp_fake_file *own_file(wp_fake *dev, app *a)
{
    wp_fake_file *f = wp_fake_file_find(root_of(dev), a->store.own);
    return f && f->exists ? f : NULL;
}

static size_t own_len(wp_fake *dev, app *a)
{
    const wp_fake_file *f = own_file(dev, a);
    return f ? f->len : 0;
}

/* The own log's pos and head are those of its bytes, and pos is its length. */
static bool own_caught_up(wp_fake *dev, app *a)
{
    const wp_fake_file *f = own_file(dev, a);
    uint64_t pos;
    uint32_t head;
    bool found = position_of(a, a->store.own, &pos, &head);
    size_t len = f ? f->len : 0;
    if (!found)
        return len == 0;
    return f && pos == len && head == wp_crc32(f->data, len);
}

static void put_other(wp_fake *dev, app *a, int64_t l, int64_t c, const char *field,
                      const char *value)
{
    uint8_t line[1024];
    size_t n = make_line(line, sizeof line, l, c, OTHER_ID, TASK, field, value);
    wp_fake_deliver(root_of(dev), OTHER, line, n);
    app_read_pass(a);
}

/* A started app on a device, in memory; the own log is empty and caught up. */
static void up(wp_fake *dev, app *a)
{
    device_up(dev, a, 0, 0);
}

static wp_edits_outcome make(app *a, int64_t now, const wp_out_write *w, size_t n, bool *kept,
                             wp_stamp *st, wp_err *err)
{
    wp_edits_outcome o = NONE_YET;
    *err = wp_edits_make(&a->store, now, w, n, kept, &o, st);
    return o;
}

/* One edit of one write, no checks. */
static wp_edits_outcome one(app *a, int64_t now, const char *item, const char *field,
                            const char *value, wp_stamp *st)
{
    wp_out_write w = W(item, field, value);
    bool kept[1];
    wp_err e;
    wp_edits_outcome o = make(a, now, &w, 1, kept, st, &e);
    if (e != WP_ERR_OK)
        vec_die("wp_edits_make gave error %d", (int)e);
    return o;
}

/* ---- every outcome and what it leaves behind -------------------------------- */

static void test_disabled(void)
{
    wp_fake dev;
    app a;
    up(&dev, &a);
    wp_out_write w = W(TASK, "title", "\"A\"");
    bool kept[1] = {true};
    wp_stamp st = {-7, -7, {0}};

    /* 1.10: "Folder unavailable" mode, and 1.8/1.9: the app has ended: DISABLED, whatever the
       writes are (even one step 1 would drop), and not a call on the host. */
    a.store.unavailable = true;
    calls before = calls_now(&dev);
    uint64_t tx = app_tx(&a);
    wp_edits_outcome o = NONE_YET;
    wp_err e = wp_edits_make(&a.store, T, &w, 1, kept, &o, &st);
    vec_check(e == WP_ERR_OK && o == WP_EDITS_DISABLED, NULL, "1.10",
              "an edit in the mode: error %d, outcome %d", (int)e, (int)o);
    vec_check(folder_calls_since(&dev, &before) == 0 && app_tx(&a) == tx &&
                  a.store.due == WP_DUE_NONE && st.l == -7,
              NULL, "1.10", "a disabled edit touched the folder, the cache, due or the stamp");
    a.store.unavailable = false;

    wp_out_write dropped = W(TASK, "len", "0");
    a.store.exit = WP_RESTART;
    o = NONE_YET;
    e = wp_edits_make(&a.store, T, &dropped, 1, kept, &o, &st);
    vec_check(e == WP_ERR_OK && o == WP_EDITS_DISABLED, NULL, "1.12",
              "an edit after the app ended: error %d, outcome %d (DISABLED comes first)", (int)e,
              (int)o);
    a.store.exit = WP_OK;
    device_down(&dev, &a);
}

static void test_dropped(void)
{
    wp_fake dev;
    app a;
    up(&dev, &a);
    put_other(&dev, &a, T, 0, "title", "\"A\"");
    /* An entry whose object value was written in another member order. */
    uint8_t line[1024];
    size_t n = make_line(line, sizeof line, T + 1, 0, OTHER_ID, TASK2, "place",
                         "{\"part\":1,\"at\":5,\"start\":null,\"day\":\"2026-12-08\"}");
    {
        uint8_t first[1024];
        size_t n1 = make_line(first, sizeof first, T, 0, OTHER_ID, TASK, "title", "\"A\"");
        uint8_t both[2048];
        memcpy(both, first, n1);
        memcpy(both + n1, line, n);
        wp_fake_deliver(root_of(&dev), OTHER, both, n1 + n);
        app_read_pass(&a);
    }

    calls before = calls_now(&dev);
    uint64_t tx = app_tx(&a);
    size_t entries = entries_of(&a);
    bool kept[4];
    wp_stamp st;
    wp_err e;
    wp_out_write same[] = {
        W(TASK, "title", "\"A\""), /* equal to the cache value */
        W(TASK, "len", "0"),       /* no entry: the default */
        W(TASK2, "place", "{\"day\":\"2026-12-08\",\"part\":1,\"start\":null,\"at\":5}"),
        W(TASK, "deleted", "false"),
    };
    wp_edits_outcome o = make(&a, T + 5, same, 4, kept, &st, &e);
    vec_check(e == WP_ERR_OK && o == WP_EDITS_DROPPED, NULL, "1.12",
              "writes equal to the cache or to the default were not dropped (outcome %d)", (int)o);
    vec_check(folder_calls_since(&dev, &before) == 0 && app_tx(&a) == tx &&
                  entries_of(&a) == entries && a.store.due == WP_DUE_NONE && !a.store.unavailable,
              NULL, "1.12", "a dropped edit called the folder or began a transaction");

    /* A field with no entry holds its default (0.6: equal characters, so "0" and not "00"). */
    wp_out_write differ = W(TASK, "len", "30");
    o = make(&a, T + 5, &differ, 1, kept, &st, &e);
    vec_check(e == WP_ERR_OK && o == WP_EDITS_WRITTEN && kept[0], NULL, "1.12",
              "a write that differs from the default was not kept (outcome %d)", (int)o);

    /* Some writes dropped, some kept: kept[] says which, and only those are written. */
    wp_out_write mixed[] = {W(TASK, "title", "\"B\""), W(TASK, "len", "30"),
                            W(TASK2, "title", "\"C\""), W(TASK, "icon", "\"task\"")};
    size_t len_before = own_len(&dev, &a);
    o = make(&a, T + 6, mixed, 4, kept, &st, &e);
    vec_check(e == WP_ERR_OK && o == WP_EDITS_WRITTEN, NULL, "1.12", "mixed edit: outcome %d",
              (int)o);
    vec_check(kept[0] && !kept[1] && kept[2] && !kept[3], NULL, "1.12",
              "kept[] is %d%d%d%d, expected 1010", kept[0], kept[1], kept[2], kept[3]);
    const wp_fake_file *f = own_file(&dev, &a);
    wp_buf want;
    wp_buf_init(&want);
    wp_out_write only[] = {mixed[0], mixed[2]};
    wp_stamp expect = st;
    vec_check(o == WP_EDITS_WRITTEN && f && wp_line_build(&want, &expect, only, 2) == WP_ERR_OK &&
                  f->len == len_before + want.len &&
                  memcmp(f->data + len_before, want.data, want.len) == 0,
              NULL, "1.12", "the line is not the kept writes, in order, as wp_line_build writes");
    wp_buf_free(&want);
    device_down(&dev, &a);
}

static void test_written(void)
{
    wp_fake dev;
    app a;
    up(&dev, &a);
    put_other(&dev, &a, T, 5, "len", "15");
    const char *id = a.store.install_id;

    calls before = calls_now(&dev);
    uint64_t tx = app_tx(&a);
    size_t cap = a.store.bytes.cap;
    size_t other_len = wp_fake_file_find(root_of(&dev), OTHER)->len;
    wp_stamp st = {-1, -1, {0}};
    wp_edits_outcome o = one(&a, T, TASK, "title", "\"Mine\"", &st);
    vec_check(o == WP_EDITS_WRITTEN, NULL, "1.12", "outcome %d, expected WRITTEN", (int)o);
    vec_check(st.l == T && st.c == 6 && strcmp(st.d, id) == 0, NULL, "1.12",
              "the stamp of an edit at the clock of the newest line is (%" PRId64 ", %" PRId64
              ", %s), expected (T, 6, own id)",
              st.l, st.c, st.d);
    vec_check(app_tx(&a) - tx == 1, NULL, "S5", "the edit took %" PRIu64 " cache transactions",
              app_tx(&a) - tx);
    vec_check(calls_since(&dev, &before, WP_FAKE_CALL_APPEND) == 1 &&
                  calls_since(&dev, &before, WP_FAKE_CALL_FLUSH) == 1 &&
                  calls_since(&dev, &before, WP_FAKE_CALL_LIST) == 1,
              NULL, "1.12", "an edit made %lu appends, %lu flushes, %lu lists, expected 1 1 1",
              calls_since(&dev, &before, WP_FAKE_CALL_APPEND),
              calls_since(&dev, &before, WP_FAKE_CALL_FLUSH),
              calls_since(&dev, &before, WP_FAKE_CALL_LIST));
    vec_check(calls_since(&dev, &before, WP_FAKE_CALL_CREATE) == 0 &&
                  calls_since(&dev, &before, WP_FAKE_CALL_CAN_WRITE) == 0 &&
                  calls_since(&dev, &before, WP_FAKE_CALL_NOW) == 0 &&
                  calls_since(&dev, &before, WP_FAKE_CALL_BYTES) == 0,
              NULL, "1.12", "an edit created a folder, asked can_write, read the clock or drew");
    vec_check(a.store.bytes.cap >= cap, NULL, "1.12", "store->bytes shrank");

    /* Step 5 (one append of the whole line, newline last), step 6 (applied, positions past it). */
    const wp_fake_file *f = own_file(&dev, &a);
    wp_buf want;
    wp_buf_init(&want);
    wp_out_write w = W(TASK, "title", "\"Mine\"");
    vec_check(o == WP_EDITS_WRITTEN && f && wp_line_build(&want, &st, &w, 1) == WP_ERR_OK &&
                  f->len == want.len && memcmp(f->data, want.data, want.len) == 0 &&
                  f->data[f->len - 1] == '\n',
              NULL, "1.12", "the own log is not the one line wp_line_build gives for the stamp");
    wp_buf_free(&want);
    vec_check(entry_is(&a, TASK, "title", "\"Mine\""), NULL, "1.5", "the edit was not applied");
    wp_stamp es;
    vec_check(entry_stamp(&a, TASK, "title", &es) && es.l == st.l && es.c == st.c &&
                  strcmp(es.d, id) == 0,
              NULL, "1.5", "the entry does not have the edit's stamp");
    vec_check(own_caught_up(&dev, &a), NULL, "1.12",
              "after WRITTEN the own log's pos is not its length, or its head is not its CRC");
    vec_check(a.store.due == WP_DUE_NONE && !a.store.unavailable && a.store.exit == WP_OK, NULL,
              "1.12", "a written edit left due, the mode or exit set");
    vec_check(wp_fake_file_find(root_of(&dev), OTHER)->len == other_len, NULL, "1.12",
              "an edit wrote to the log of another install");

    /* The next edit is not BEHIND, and its stamp is after the first (c counts up at one clock). */
    o = one(&a, T, TASK, "len", "20", &st);
    vec_check(o == WP_EDITS_WRITTEN && st.l == T && st.c == 7, NULL, "1.12",
              "the second edit: outcome %d, stamp (%" PRId64 ", %" PRId64 ")", (int)o, st.l, st.c);
    /* A clock after L: (w, 0). A clock before: (L, C + 1). */
    o = one(&a, T + 9, TASK, "len", "21", &st);
    vec_check(o == WP_EDITS_WRITTEN && st.l == T + 9 && st.c == 0, NULL, "1.12",
              "an edit after the newest line: (%" PRId64 ", %" PRId64 ")", st.l, st.c);
    o = one(&a, T - 100, TASK, "len", "22", &st);
    vec_check(o == WP_EDITS_WRITTEN && st.l == T + 9 && st.c == 1, NULL, "1.12",
              "an edit at an earlier clock: (%" PRId64 ", %" PRId64 ")", st.l, st.c);
    vec_check(own_caught_up(&dev, &a), NULL, "1.12",
              "the own log is not caught up after three edits");
    device_down(&dev, &a);
}

/* ---- step 2: the own log in every state it must catch ----------------------- */

typedef void (*spoil)(wp_fake *dev, app *a);

static void own_grown(wp_fake *dev, app *a)
{
    uint8_t line[1024];
    size_t n = make_line(line, sizeof line, T + 50, 0, a->store.install_id, TASK2, "len", "40");
    const wp_fake_file *f = own_file(dev, a);
    uint8_t *data = malloc(f->len + n);
    memcpy(data, f->data, f->len);
    memcpy(data + f->len, line, n);
    wp_fake_deliver(root_of(dev), a->store.own, data, f->len + n);
    free(data);
}

static void own_torn(wp_fake *dev, app *a)
{
    const wp_fake_file *f = own_file(dev, a);
    uint8_t *data = malloc(f->len + 10);
    memcpy(data, f->data, f->len);
    memcpy(data + f->len, "0000 {\"l\":", 10);
    wp_fake_deliver(root_of(dev), a->store.own, data, f->len + 10);
    free(data);
}

static void own_shrunk(wp_fake *dev, app *a)
{
    const wp_fake_file *f = own_file(dev, a);
    uint8_t *data = malloc(f->len);
    memcpy(data, f->data, f->len);
    wp_fake_deliver(root_of(dev), a->store.own, data, f->len - 1);
    free(data);
}

static void own_missing(wp_fake *dev, app *a)
{
    wp_fake_remove(root_of(dev), a->store.own);
}

static void own_replaced_same_length(wp_fake *dev, app *a)
{
    wp_fake_damage(root_of(dev), a->store.own, 20,
                   'Z'); /* inside the JSON: the CRC no longer fits */
}

static void own_first_byte_changed(wp_fake *dev, app *a)
{
    const wp_fake_file *f = own_file(dev, a);
    wp_fake_damage(root_of(dev), a->store.own, 0, f->data[0] == '0' ? '1' : '0');
}

static void own_unreadable(wp_fake *dev, app *a)
{
    wp_fake_file_at(root_of(dev), a->store.own)->unreadable = true;
}

static void own_unreadable_late(wp_fake *dev, app *a)
{
    wp_fake_file_at(root_of(dev), a->store.own)->has_unreadable_from = true;
    wp_fake_file_at(root_of(dev), a->store.own)->unreadable_from = 3;
}

static void own_unopenable(wp_fake *dev, app *a)
{
    wp_fake_file_at(root_of(dev), a->store.own)->unopenable = true;
}

static void folder_unlistable(wp_fake *dev, app *a)
{
    (void)a;
    root_of(dev)->available = false;
}

static void test_behind(void)
{
    static const struct {
        const char *what;
        spoil spoil;
        bool mode_after; /* the catch-up cannot be made: the repair fails */
    } cases[] = {
        {"grown by a valid line", own_grown, false},
        {"grown by half a line", own_torn, false},
        {"shrunk by a byte", own_shrunk, false},
        {"missing while pos is above 0", own_missing, false},
        {"replaced by bytes of the same length", own_replaced_same_length, false},
        {"first byte changed", own_first_byte_changed, false},
        {"unreadable", own_unreadable, true},
        {"unreadable from the third byte", own_unreadable_late, true},
        {"unopenable", own_unopenable, true},
        {"folder not listable", folder_unlistable, true},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        wp_fake dev;
        app a;
        up(&dev, &a);
        wp_stamp st;
        if (one(&a, T, TASK, "title", "\"First\"", &st) != WP_EDITS_WRITTEN)
            vec_die("the first edit was not written");
        cases[i].spoil(&dev, &a);

        calls before = calls_now(&dev);
        uint64_t tx = app_tx(&a);
        size_t entries = entries_of(&a);
        size_t len = own_len(&dev, &a);
        wp_edits_outcome o = one(&a, T + 1, TASK, "title", "\"Second\"", &st);
        vec_check(o == WP_EDITS_BEHIND, NULL, "1.12", "own log %s: outcome %d, expected BEHIND",
                  cases[i].what, (int)o);
        vec_check(a.store.due == WP_DUE_CATCH_UP, NULL, "1.12",
                  "own log %s: due is %d, expected CATCH_UP", cases[i].what, (int)a.store.due);
        vec_check(calls_since(&dev, &before, WP_FAKE_CALL_APPEND) == 0 && app_tx(&a) == tx &&
                      entries_of(&a) == entries && own_len(&dev, &a) == len,
                  NULL, "1.12", "own log %s: BEHIND appended, or changed the cache", cases[i].what);
        vec_check(!a.store.unavailable && a.store.exit == WP_OK, NULL, "1.10",
                  "own log %s: a BEHIND edit set the mode or exit (the catch-up does that)",
                  cases[i].what);
        vec_check(entry_is(&a, TASK, "title", "\"First\""), NULL, "S3",
                  "own log %s: the cache changed", cases[i].what);

        /* What runs after the action (WO-2.11): repair, then a read pass.  Then the edit goes. */
        app_after_action(&a);
        vec_check(a.store.due == WP_DUE_NONE, NULL, "1.12", "own log %s: due was not cleared",
                  cases[i].what);
        if (cases[i].mode_after) {
            vec_check(a.store.unavailable, NULL, "1.10",
                      "own log %s: the repair failed but the mode did not start", cases[i].what);
            o = one(&a, T + 2, TASK, "title", "\"Third\"", &st);
            vec_check(o == WP_EDITS_DISABLED, NULL, "1.10", "own log %s: %d in the mode",
                      cases[i].what, (int)o);
            wp_fake_clear_faults(root_of(&dev));
            app_thirty(&a);
            vec_check(!a.store.unavailable, NULL, "1.10", "own log %s: the attempt failed",
                      cases[i].what);
        }
        o = one(&a, T + 2, TASK, "title", "\"Third\"", &st);
        vec_check(o == WP_EDITS_WRITTEN, NULL, "1.12", "own log %s: outcome %d after the catch-up",
                  cases[i].what, (int)o);
        vec_check(own_caught_up(&dev, &a) && entry_is(&a, TASK, "title", "\"Third\""), NULL, "1.12",
                  "own log %s: pos is not the length after the edit", cases[i].what);
        device_down(&dev, &a);
    }
}

static void test_missing_at_zero(void)
{
    /* A missing own log has length 0: when pos is 0 the log is caught up, and the edit creates it. */
    wp_fake dev;
    app a;
    up(&dev, &a);
    wp_fake_remove(root_of(&dev), a.store.own);
    wp_stamp st;
    calls before = calls_now(&dev);
    wp_edits_outcome o = one(&a, T, TASK, "title", "\"Created\"", &st);
    vec_check(o == WP_EDITS_WRITTEN, NULL, "1.12", "a missing own log with pos 0: outcome %d",
              (int)o);
    vec_check(own_file(&dev, &a) && own_caught_up(&dev, &a), NULL, "1.12",
              "the edit did not create the own log, or pos is not its length");
    vec_check(calls_since(&dev, &before, WP_FAKE_CALL_READ) == 0, NULL, "1.12",
              "a missing own log was read");
    device_down(&dev, &a);

    /* The head stored for pos 0 is 0 and the CRC of no bytes is 0: a new own log is caught up. */
    up(&dev, &a);
    uint64_t pos;
    uint32_t head;
    vec_check(!position_of(&a, a.store.own, &pos, &head) && pos == 0 && head == 0, NULL, "1.7",
              "a new own log has a position");
    o = one(&a, T, TASK, "title", "\"First\"", &st);
    vec_check(o == WP_EDITS_WRITTEN, NULL, "1.12", "the first edit on a new own log: %d", (int)o);
    device_down(&dev, &a);
}

/* ---- the stamp (step 3) --------------------------------------------------------- */

static void test_stamp(void)
{
    wp_fake dev;
    app a;
    up(&dev, &a);
    put_other(&dev, &a, T + 1000, LIMIT - 2, "len", "15");
    wp_stamp st = {-1, -1, {0}};
    wp_edits_outcome o = one(&a, T, TASK, "title", "\"A\"", &st);
    vec_check(o == WP_EDITS_WRITTEN && st.l == T + 1000 && st.c == LIMIT - 1, NULL, "1.12",
              "c just below the limit: outcome %d, (%" PRId64 ", %" PRId64 ")", (int)o, st.l, st.c);
    o = one(&a, T, TASK, "len", "16", &st);
    vec_check(o == WP_EDITS_WRITTEN && st.l == T + 1000 && st.c == LIMIT, NULL, "1.12",
              "c = 2^53 - 1: outcome %d, (%" PRId64 ", %" PRId64 ")", (int)o, st.l, st.c);

    calls before = calls_now(&dev);
    uint64_t tx = app_tx(&a);
    size_t len = own_len(&dev, &a);
    st = (wp_stamp){-5, -5, {0}};
    o = one(&a, T, TASK, "len", "17", &st);
    vec_check(o == WP_EDITS_REFUSED, NULL, "1.12", "c would be 2^53: outcome %d, expected REFUSED",
              (int)o);
    vec_check(calls_since(&dev, &before, WP_FAKE_CALL_APPEND) == 0 && app_tx(&a) == tx &&
                  own_len(&dev, &a) == len && a.store.due == WP_DUE_NONE && !a.store.unavailable &&
                  a.store.exit == WP_OK,
              NULL, "1.12", "a refused edit wrote, began a transaction or left due or the mode");
    vec_check(entry_is(&a, TASK, "len", "16"), NULL, "1.12", "a refused edit changed the cache");
    /* The stamp limit is for this stamp only: an edit at a later clock goes. */
    o = one(&a, T + 2000, TASK, "len", "17", &st);
    vec_check(o == WP_EDITS_WRITTEN && st.l == T + 2000 && st.c == 0, NULL, "1.12",
              "a clock past L after a refusal: outcome %d, (%" PRId64 ", %" PRId64 ")", (int)o,
              st.l, st.c);
    device_down(&dev, &a);

    /* L at its largest: w never exceeds it, the stamp is (L, C + 1). */
    up(&dev, &a);
    put_other(&dev, &a, LIMIT, 0, "len", "15");
    o = one(&a, LIMIT, TASK, "title", "\"A\"", &st);
    vec_check(o == WP_EDITS_WRITTEN && st.l == LIMIT && st.c == 1, NULL, "1.12",
              "L = 2^53 - 1: outcome %d, (%" PRId64 ", %" PRId64 ")", (int)o, st.l, st.c);
    device_down(&dev, &a);
}

/* ---- step 5 failing ---------------------------------------------------------------- */

static void test_step5(void)
{
    static const char *const kinds[] = {"append fails", "short write", "flush fails"};
    for (size_t k = 0; k < 3; k++) {
        wp_fake dev;
        app a;
        up(&dev, &a);
        wp_stamp st;
        one(&a, T, TASK, "title", "\"A\"", &st);
        uint8_t line[1024];
        size_t n = make_line(line, sizeof line, T + 10, 0, OTHER_ID, TASK2, "len", "9");
        wp_fake_deliver(root_of(&dev), OTHER, line, n);
        app_read_pass(&a);

        size_t entries = entries_of(&a);
        uint64_t tx = app_tx(&a);
        size_t len = own_len(&dev, &a);
        wp_fake_folder *d = root_of(&dev);
        if (k == 0)
            d->fail_append = 1;
        else if (k == 1) {
            d->has_tear_append = true;
            d->tear_append = 7;
        } else
            d->fail_flush = 1;
        wp_edits_outcome o = one(&a, T + 20, TASK, "title", "\"B\"", &st);
        vec_check(o == WP_EDITS_FAILED, NULL, "1.12", "%s: outcome %d, expected FAILED", kinds[k],
                  (int)o);
        vec_check(a.store.unavailable && a.store.exit == WP_OK && a.store.due == WP_DUE_NONE, NULL,
                  "1.10", "%s: unavailable %d, exit %d, due %d", kinds[k], (int)a.store.unavailable,
                  (int)a.store.exit, (int)a.store.due);
        vec_check(app_tx(&a) == tx && entries_of(&a) == entries &&
                      entry_is(&a, TASK, "title", "\"A\""),
                  NULL, "1.12", "%s: the cache was changed (no transaction, no entry)", kinds[k]);
        vec_check(own_len(&dev, &a) >= len, NULL, "1.12", "%s: the own log shrank", kinds[k]);

        /* In the mode no edit is made. */
        o = one(&a, T + 21, TASK, "title", "\"C\"", &st);
        vec_check(o == WP_EDITS_DISABLED, NULL, "1.10", "%s: outcome %d in the mode", kinds[k],
                  (int)o);
        /* An attempt (WO-2.11: repair, read pass): the mode ends; a line that did reach the file
           is applied like any other. */
        wp_fake_clear_faults(d);
        app_thirty(&a);
        vec_check(!a.store.unavailable, NULL, "1.10", "%s: the attempt did not end the mode",
                  kinds[k]);
        bool applied = entry_is(&a, TASK, "title", "\"B\"");
        vec_check(applied == (k == 2), NULL, "1.12",
                  "%s: the failed edit is %s in the cache after the attempt (a flush that fails "
                  "leaves the whole line in the file; a short write does not)",
                  kinds[k], applied ? "applied" : "not applied");
        o = one(&a, T + 30, TASK, "title", "\"D\"", &st);
        vec_check(o == WP_EDITS_WRITTEN, NULL, "1.12", "%s: the edit after the attempt: %d",
                  kinds[k], (int)o);
        device_down(&dev, &a);
    }
}

/* ---- step 6 failing ------------------------------------------------------------------- */

static void test_step6(void)
{
    /* Out of the last step of a read pass: due REBUILD, and the line is in the log. */
    wp_fake dev;
    app a;
    up(&dev, &a);
    put_other(&dev, &a, T, 0, "len", "15");
    wp_stamp st;
    one(&a, T + 1, TASK, "title", "\"Before\"", &st);
    size_t len = own_len(&dev, &a);
    uint64_t pos;
    uint32_t head;
    position_of(&a, a.store.own, &pos, &head);

    app_set_faults(&a, 0, 1);
    uint64_t tx = app_tx(&a);
    wp_edits_outcome o = one(&a, T + 2, TASK, "title", "\"Rebuilt\"", &st);
    app_rearm(&a);
    vec_check(o == WP_EDITS_REBUILT, NULL, "1.9", "step 6 failing: outcome %d, expected REBUILT",
              (int)o);
    vec_check(a.store.due == WP_DUE_REBUILD && a.store.exit == WP_OK && !a.store.unavailable, NULL,
              "1.9", "step 6 failing outside a pass: due %d, exit %d", (int)a.store.due,
              (int)a.store.exit);
    vec_check(app_tx(&a) - tx == 1, NULL, "S5", "a failed step 6 began %" PRIu64 " transactions",
              app_tx(&a) - tx);
    uint64_t pos2;
    uint32_t head2;
    position_of(&a, a.store.own, &pos2, &head2);
    vec_check(entry_is(&a, TASK, "title", "\"Before\"") && pos2 == pos && head2 == head, NULL, "S5",
              "step 6 failing changed the entry or pos and head (one transaction: all or nothing)");
    vec_check(own_len(&dev, &a) > len, NULL, "1.12",
              "step 6 failing: the line is not in the log (the rebuild reads it from there)");
    app_after_action(&a);
    vec_check(a.store.exit == WP_OK && a.store.due == WP_DUE_NONE &&
                  entry_is(&a, TASK, "title", "\"Rebuilt\"") && entry_is(&a, TASK, "len", "15") &&
                  own_caught_up(&dev, &a),
              NULL, "S3", "after the rebuild the edit is not what the install shows");
    device_down(&dev, &a);
}

/* An edit made in the last step of a read pass (6.3 does it in M5). */
typedef struct hook {
    app *a;
    wp_fake *dev;
    int calls;
    bool fail_step6;
    wp_edits_outcome outcome;
    int64_t nows[4];
    wp_err err;
    bool exit_seen_in_step;
    bool spoil; /* the own log grows first */
} hook;

static void last_step_edit(void *ctx, int64_t now)
{
    hook *h = ctx;
    if (h->calls < 4)
        h->nows[h->calls] = now;
    h->calls++;
    if (h->calls != 1)
        return; /* the one edit of the test; the rebuild's last step makes none */
    if (h->fail_step6)
        app_set_faults(h->a, 0, 1);
    if (h->spoil) {
        uint8_t line[1024];
        const wp_fake_file *f = wp_fake_file_find(root_of(h->dev), h->a->store.own);
        size_t n =
            make_line(line, sizeof line, T + 50, 0, h->a->store.install_id, TASK2, "len", "40");
        uint8_t *data = malloc((f ? f->len : 0) + n);
        if (f && f->len)
            memcpy(data, f->data, f->len);
        memcpy(data + (f ? f->len : 0), line, n);
        wp_fake_deliver(root_of(h->dev), h->a->store.own, data, (f ? f->len : 0) + n);
        free(data);
    }
    wp_out_write w = W(TASK, "title", "\"In the last step\"");
    bool kept[1];
    wp_stamp st;
    h->outcome = NONE_YET;
    h->err = wp_edits_make(&h->a->store, now, &w, 1, kept, &h->outcome, &st);
    h->exit_seen_in_step = h->a->store.exit != WP_OK;
    app_after_action(h->a); /* inside the last step: nothing runs yet (WO-2.11) */
    h->dev->now_ms += 7000; /* the next pass has its own "now" */
}

static void test_step6_in_last_step(void)
{
    /* A rebuilding pass: the cache was found missing, the pass reads a log, its last step edits
       and step 6 fails: "Cannot open local data" (1.9: "its last step included"). */
    wp_fake dev;
    app a;
    up(&dev, &a);
    put_other(&dev, &a, T, 0, "len", "15");
    hook h = {.a = &a, .dev = &dev, .fail_step6 = true};
    a.store.last_step = last_step_edit;
    a.store.last_step_ctx = &h;
    a.store.fresh = true; /* as after app_new_cache: the next pass that reads a log rebuilds */
    app_read_pass(&a);
    app_rearm(&a);
    vec_check(h.calls == 1 && h.err == WP_ERR_OK && h.outcome == WP_EDITS_REBUILT, NULL, "1.9",
              "in the last step of a rebuilding pass: %d calls, error %d, outcome %d", h.calls,
              (int)h.err, (int)h.outcome);
    vec_check(a.store.exit == WP_EXIT_NO_LOCAL_DATA && a.store.due == WP_DUE_NONE &&
                  h.exit_seen_in_step,
              NULL, "1.9",
              "step 6 failing in the last step of the rebuilding pass: exit %d, due %d (expected "
              "NO_LOCAL_DATA and none, set by the edit itself)",
              (int)a.store.exit, (int)a.store.due);
    wp_stamp st;
    vec_check(one(&a, T, TASK, "len", "9", &st) == WP_EDITS_DISABLED, NULL, "1.12",
              "an edit after the app ended");
    device_down(&dev, &a);

    /* A pass that is not the rebuilding one: due REBUILD, run when the pass has ended, with
       its own "now"; the edit is in the log and in the cache after it. */
    up(&dev, &a);
    put_other(&dev, &a, T, 0, "len", "15");
    h = (hook){.a = &a, .dev = &dev, .fail_step6 = true};
    a.store.last_step = last_step_edit;
    a.store.last_step_ctx = &h;
    a.store.fresh = false;
    dev.now_ms = T + 100;
    unsigned long passes = a.passes;
    app_read_pass(&a);
    app_rearm(&a);
    vec_check(h.outcome == WP_EDITS_REBUILT && h.err == WP_ERR_OK, NULL, "1.9",
              "in the last step of an ordinary pass: error %d, outcome %d", (int)h.err,
              (int)h.outcome);
    vec_check(a.store.exit == WP_OK && h.calls == 2 && a.passes - passes == 2, NULL, "1.9",
              "the rebuild was not a new read pass after the pass ended (exit %d, %d last steps, "
              "%lu passes)",
              (int)a.store.exit, h.calls, a.passes - passes);
    vec_check(h.calls == 2 && h.nows[0] == T + 100 && h.nows[1] == T + 100 + 7000, NULL, "1.9",
              "the rebuild did not have its own now (%" PRId64 ", %" PRId64 ")", h.nows[0],
              h.nows[1]);
    vec_check(entry_is(&a, TASK, "title", "\"In the last step\"") && own_caught_up(&dev, &a), NULL,
              "S3", "the edit of the last step is not applied after the rebuild");
    device_down(&dev, &a);

    /* No failure: the edit in the last step is written, due stays empty. */
    up(&dev, &a);
    h = (hook){.a = &a, .dev = &dev};
    a.store.last_step = last_step_edit;
    a.store.last_step_ctx = &h;
    app_read_pass(&a);
    vec_check(h.outcome == WP_EDITS_WRITTEN && a.store.due == WP_DUE_NONE &&
                  own_caught_up(&dev, &a),
              NULL, "1.12", "an edit in the last step of a pass: outcome %d", (int)h.outcome);
    device_down(&dev, &a);

    /* BEHIND in the last step: due CATCH_UP, run when the pass has ended (a new pass). */
    up(&dev, &a);
    h = (hook){.a = &a, .dev = &dev, .spoil = true};
    a.store.last_step = last_step_edit;
    a.store.last_step_ctx = &h;
    passes = a.passes;
    app_read_pass(&a);
    vec_check(h.outcome == WP_EDITS_BEHIND && h.err == WP_ERR_OK, NULL, "1.12",
              "an edit in the last step with the own log grown: outcome %d", (int)h.outcome);
    vec_check(a.passes - passes == 2 && a.store.due == WP_DUE_NONE && a.store.exit == WP_OK &&
                  entry_is(&a, TASK2, "len", "40") && own_caught_up(&dev, &a),
              NULL, "1.12", "the catch-up did not run when the pass ended (%lu passes)",
              a.passes - passes);
    device_down(&dev, &a);
}

/* ---- every allocation failing in turn ---------------------------------------------------- */

static void test_out_of_memory(void)
{
    wp_fake dev;
    app a;
    wp_stamp st;
    bool reached_end = false;
    for (long k = 0; k < 200 && !reached_end; k++) {
        up(&dev, &a);
        put_other(&dev, &a, T, 0, "len", "15");
        one(&a, T + 1, TASK, "title", "\"Before\"", &st);
        size_t len = own_len(&dev, &a);
        size_t entries = entries_of(&a);
        wp_out_write w[] = {W(TASK, "title", "\"After\""), W(TASK2, "len", "40")};
        bool kept[2] = {false, false};
        wp_stamp out = {-3, -3, {0}};
        wp_edits_outcome o = NONE_YET;
        wp_buf_fail_after(k);
        wp_err e = wp_edits_make(&a.store, T + 2, w, 2, kept, &o, &out);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.12",
                  "an edit with allocation %ld failing gave error %d", k, (int)e);
        if (e == WP_ERR_NO_MEMORY) {
            vec_check(o == NONE_YET && out.l == -3, NULL, "1.12",
                      "an edit out of memory changed *outcome or *stamp (k=%ld)", k);
        } else {
            reached_end = true;
            vec_check(o == WP_EDITS_WRITTEN && out.l == T + 2, NULL, "1.12",
                      "the edit with allocation %ld surviving: outcome %d", k, (int)o);
        }
        /* Whatever happened: the cache and the log agree once the app has caught up. */
        bool in_log = own_len(&dev, &a) > len;
        vec_check(e == WP_ERR_OK || entries_of(&a) == entries || in_log, NULL, "S5",
                  "k=%ld: an edit out of memory changed the cache before its line was written", k);
        /* A line that reached the log is never reported as "nothing changed" without the next
           read being due to apply it (1.12 step 6). */
        vec_check(e == WP_ERR_OK || !in_log || a.store.due == WP_DUE_CATCH_UP, NULL, "1.12",
                  "k=%ld: WP_NO_MEMORY hid a written line (due %d)", k, (int)a.store.due);
        a.store.due = WP_DUE_CATCH_UP;
        app_after_action(&a);
        vec_check(a.store.exit == WP_OK && own_caught_up(&dev, &a), NULL, "1.12",
                  "k=%ld: not caught up after an edit out of memory", k);
        char *second = entry_text(&a, TASK2, "len");
        vec_check(entry_is(&a, TASK, "title", in_log ? "\"After\"" : "\"Before\"") &&
                      (second != NULL) == in_log,
                  NULL, "S5", "k=%ld: the own log %s the edit, the cache disagrees", k,
                  in_log ? "holds" : "does not hold");
        free(second);
        device_down(&dev, &a);
    }
    vec_check(reached_end, NULL, "1.12", "the edit still failed with 200 allocations allowed");

    /* BEHIND and DROPPED out of memory: nothing written. */
    up(&dev, &a);
    one(&a, T, TASK, "title", "\"A\"", &st);
    own_grown(&dev, &a);
    reached_end = false;
    for (long k = 0; k < 50 && !reached_end; k++) {
        wp_out_write w = W(TASK, "title", "\"Z\"");
        bool kept[1];
        wp_edits_outcome o = NONE_YET;
        size_t len = own_len(&dev, &a);
        wp_buf_fail_after(k);
        wp_err e = wp_edits_make(&a.store, T + 5, &w, 1, kept, &o, &st);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.12",
                  "a behind edit with allocation %ld failing gave error %d", k, (int)e);
        vec_check(own_len(&dev, &a) == len, NULL, "1.12", "k=%ld: a behind edit wrote", k);
        if (e == WP_ERR_OK) {
            vec_check(o == WP_EDITS_BEHIND, NULL, "1.12", "k=%ld: outcome %d", k, (int)o);
            reached_end = true;
        }
    }
    vec_check(reached_end, NULL, "1.12", "a behind edit still failed with 50 allocations allowed");
    device_down(&dev, &a);
}

/* ---- the cache failing under an edit, and the edits that cannot be applied --------- */

/* 1.9: a cache failure met by an edit before step 5 writes nothing; the rebuild is due. */
static void test_cache_failures(void)
{
    wp_fake dev;
    app a;
    wp_stamp st;
    wp_err e;
    bool kept[1];
    wp_out_write w = W(TASK, "len", "30");

    /* A cache that cannot say where the own log stands (step 2). */
    up(&dev, &a);
    one(&a, T, TASK, "title", "\"A\"", &st);
    size_t len = own_len(&dev, &a);
    char *msg = NULL;
    vec_check(sqlite3_exec(wp_cache_db(a.store.cache), "DROP TABLE logs", NULL, NULL, &msg) ==
                  SQLITE_OK,
              NULL, "1.9", "cannot break the cache");
    sqlite3_free(msg);
    wp_edits_outcome o = make(&a, T + 1, &w, 1, kept, &st, &e);
    vec_check(e == WP_ERR_OK && o == WP_EDITS_REBUILT && a.store.due == WP_DUE_REBUILD &&
                  a.store.exit == WP_OK && own_len(&dev, &a) == len,
              NULL, "1.9", "step 2 on a broken cache: error %d, outcome %d, due %d", (int)e, (int)o,
              (int)a.store.due);
    device_down(&dev, &a);

    /* A cache whose newest entry is out of range (step 3). */
    up(&dev, &a);
    one(&a, T, TASK, "title", "\"A\"", &st);
    len = own_len(&dev, &a);
    vec_check(sqlite3_exec(wp_cache_db(a.store.cache),
                           "INSERT INTO entries VALUES(x'7a', x'7a', 9007199254740992, 0, "
                           "'0000000000000000', x'31')",
                           NULL, NULL, &msg) == SQLITE_OK,
              NULL, "1.9", "cannot poison the cache");
    sqlite3_free(msg);
    o = make(&a, T + 1, &w, 1, kept, &st, &e);
    vec_check(e == WP_ERR_OK && o == WP_EDITS_REBUILT && a.store.due == WP_DUE_REBUILD &&
                  own_len(&dev, &a) == len,
              NULL, "1.9", "step 3 on a broken cache: error %d, outcome %d, due %d", (int)e, (int)o,
              (int)a.store.due);
    device_down(&dev, &a);

    /* 1.9, 1.10: no cache (a rebuild ran out of memory before) and the rebuild the edit makes
       first ends the app (the cache cannot be made), or leaves "Folder unavailable": DISABLED. */
    up(&dev, &a);
    wp_cache_close(a.store.cache);
    a.store.cache = NULL;
    a.store.cache_serial++;
    app_set_faults(&a, 0, 1);
    o = make(&a, T + 1, &w, 1, kept, &st, &e);
    app_rearm(&a);
    vec_check(e == WP_ERR_OK && o == WP_EDITS_DISABLED && a.store.exit == WP_EXIT_NO_LOCAL_DATA &&
                  own_len(&dev, &a) == 0,
              NULL, "1.9", "an edit whose rebuild fails: error %d, outcome %d, exit %d", (int)e,
              (int)o, (int)a.store.exit);
    device_down(&dev, &a);

    up(&dev, &a);
    wp_cache_close(a.store.cache);
    a.store.cache = NULL;
    a.store.cache_serial++;
    folder_unlistable(&dev, &a);
    o = make(&a, T + 1, &w, 1, kept, &st, &e);
    vec_check(e == WP_ERR_OK && o == WP_EDITS_DISABLED && a.store.unavailable &&
                  a.store.exit == WP_OK,
              NULL, "1.10", "an edit whose rebuild cannot read the folder: error %d, outcome %d",
              (int)e, (int)o);
    device_down(&dev, &a);

    /* The rebuild before the edit running out of memory: the error is reported, nothing is
       written, and the next action makes the cache. */
    bool made = false;
    for (long k = 0; k < 60 && !made; k++) {
        up(&dev, &a);
        wp_cache_close(a.store.cache);
        a.store.cache = NULL;
        a.store.cache_serial++;
        wp_edits_outcome out = NONE_YET;
        if (k % 2 == 0)
            wp_buf_fail_after(k / 2);
        else
            sq_fail_after(k / 2);
        e = wp_edits_make(&a.store, T + 1, &w, 1, kept, &out, &st);
        wp_buf_fail_after(-1);
        sq_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.9",
                  "no cache, allocation %ld failing: error %d", k, (int)e);
        if (e == WP_ERR_OK) {
            made = true;
            vec_check(out == WP_EDITS_WRITTEN || out == WP_EDITS_REBUILT, NULL, "1.9",
                      "no cache, allocation %ld passing: outcome %d", k, (int)out);
        } else {
            a.store.due = WP_DUE_REBUILD;
            app_after_action(&a);
        }
        device_down(&dev, &a);
    }
    vec_check(made, NULL, "1.9", "an edit without a cache never succeeded");

    /* SQLite's allocator failing in turn through a whole edit: step 2 (the own log's position),
       step 3 and step 6 each meet the failure, which is reported as out of memory (or, when
       the line is already in the log, leaves the catch-up due). */
    bool reached_end = false;
    for (long k = 0; k < 400 && !reached_end; k++) {
        up(&dev, &a);
        one(&a, T, TASK, "title", "\"Before\"", &st);
        wp_out_write ws[2] = {W(TASK, "title", "\"After\""), W(TASK2, "len", "40")};
        bool kept2[2] = {false, false};
        wp_edits_outcome out = NONE_YET;
        size_t before = own_len(&dev, &a);
        sq_fail_after(k);
        e = wp_edits_make(&a.store, T + 2, ws, 2, kept2, &out, &st);
        sq_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.12",
                  "an edit with SQLite allocation %ld failing gave error %d", k, (int)e);
        bool in_log = own_len(&dev, &a) > before;
        vec_check(e == WP_ERR_OK || !in_log || a.store.due == WP_DUE_CATCH_UP, NULL, "1.12",
                  "k=%ld: out of memory hid a written line (due %d)", k, (int)a.store.due);
        if (e == WP_ERR_OK)
            reached_end = out == WP_EDITS_WRITTEN;
        a.store.due = WP_DUE_CATCH_UP;
        app_after_action(&a);
        vec_check(a.store.exit == WP_OK && own_caught_up(&dev, &a), NULL, "1.12",
                  "k=%ld: not caught up after an edit with SQLite out of memory", k);
        device_down(&dev, &a);
    }
    vec_check(reached_end, NULL, "1.12",
              "the edit still failed with 400 SQLite allocations allowed");
}

/* The host's append, with the cache broken as the line reaches the log: step 6 then finds the
   cache unable to say where the own log stands. */
static bool (*g_real_append)(void *ctx, const char *folder, const char *name, const uint8_t *data,
                             size_t len);
static sqlite3 *g_break_db;

static bool breaking_append(void *ctx, const char *folder, const char *name, const uint8_t *data,
                            size_t len)
{
    char *msg = NULL;
    vec_check(sqlite3_exec(g_break_db, "DROP TABLE logs", NULL, NULL, &msg) == SQLITE_OK, NULL,
              "1.9", "cannot break the cache");
    sqlite3_free(msg);
    return g_real_append(ctx, folder, name, data, len);
}

static void test_cache_broken_in_step_6(void)
{
    wp_fake dev;
    app a;
    wp_stamp st;
    up(&dev, &a);
    one(&a, T, TASK, "title", "\"A\"", &st);
    size_t len = own_len(&dev, &a);
    g_real_append = a.store.host.folder.append;
    g_break_db = wp_cache_db(a.store.cache);
    a.store.host.folder.append = breaking_append;
    wp_edits_outcome o = one(&a, T + 1, TASK, "len", "30", &st);
    a.store.host.folder.append = g_real_append;
    vec_check(o == WP_EDITS_REBUILT && a.store.due == WP_DUE_REBUILD && a.store.exit == WP_OK &&
                  own_len(&dev, &a) > len,
              NULL, "1.9", "step 6 on a broken cache: outcome %d, due %d, line in the log %d",
              (int)o, (int)a.store.due, own_len(&dev, &a) > len);
    device_down(&dev, &a);
}

/* 1.3 g: a line with the same (item, field) twice is not valid, so it is not an edit: the line
   still goes to the log, and step 6 moves pos and head past it without applying anything, so
   the own log stays caught up (1.7). */
static void test_invalid_line(void)
{
    wp_fake dev;
    app a;
    up(&dev, &a);
    wp_stamp st;
    one(&a, T, TASK, "title", "\"A\"", &st);
    size_t len = own_len(&dev, &a);
    wp_out_write w[2] = {W(TASK, "title", "\"B\""), W(TASK, "title", "\"C\"")};
    bool kept[2];
    wp_err e;
    wp_edits_outcome o = make(&a, T + 1, w, 2, kept, &st, &e);
    vec_check(e == WP_ERR_OK && o == WP_EDITS_WRITTEN, NULL, "1.12",
              "an edit with a repeated pair: error %d, outcome %d", (int)e, (int)o);
    vec_check(own_len(&dev, &a) > len && own_caught_up(&dev, &a) &&
                  entry_is(&a, TASK, "title", "\"A\""),
              NULL, "1.3", "a line that is not valid was applied, or the own log is not caught up");
    device_down(&dev, &a);
}

/* One edit of `count` writes with allocation k failing; true when the edit was made. */
static bool big_edit(const wp_out_write *w, bool *kept, size_t count, const char *last_item, long k)
{
    wp_fake dev;
    app a;
    wp_stamp st;
    up(&dev, &a);
    one(&a, T, TASK, "title", "\"Before\"", &st);
    wp_edits_outcome o = NONE_YET;
    size_t before = own_len(&dev, &a);
    wp_buf_fail_after(k);
    wp_err e = wp_edits_make(&a.store, T + 1, w, count, kept, &o, &st);
    wp_buf_fail_after(-1);
    vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "1.12",
              "a big edit with allocation %ld failing gave error %d", k, (int)e);
    if (e == WP_ERR_OK)
        vec_check(o == WP_EDITS_WRITTEN && own_len(&dev, &a) > before &&
                      entry_is(&a, last_item, "len", "7"),
                  NULL, "1.12", "the big edit after %ld passing allocations: outcome %d", k,
                  (int)o);
    else
        vec_check(own_len(&dev, &a) == before || a.store.due == WP_DUE_CATCH_UP, NULL, "1.12",
                  "k=%ld: out of memory hid a written line", k);
    a.store.due = WP_DUE_CATCH_UP;
    app_after_action(&a);
    vec_check(a.store.exit == WP_OK && own_caught_up(&dev, &a), NULL, "1.12",
              "k=%ld: not caught up after a big edit out of memory", k);
    device_down(&dev, &a);
    return e == WP_ERR_OK;
}

/* An edit of 1,400 writes: their copy needs more than the arena's first block, so the arena
   itself must allocate.  The edit makes thousands of allocations (step 1 makes some for each
   write): the first count that lets it pass is found by halving, and every allocation from just
   before it, and the first few, fail in turn. */
static void test_many_writes(void)
{
    enum { COUNT = 1400 };
    wp_out_write *w = calloc(COUNT, sizeof *w);
    bool *kept = calloc(COUNT, sizeof *kept);
    char(*item)[18] = calloc(COUNT, sizeof *item);
    if (!w || !kept || !item)
        vec_die("out of memory");
    for (size_t i = 0; i < COUNT; i++) {
        snprintf(item[i], sizeof item[i], "t%016zx", i + 16);
        w[i] = W(item[i], "len", "7");
    }
    long lo = 0, hi = 20000;
    vec_check(big_edit(w, kept, COUNT, item[COUNT - 1], hi), NULL, "1.12",
              "the big edit fails with 20000 allocations allowed");
    while (hi - lo > 1) {
        long mid = lo + (hi - lo) / 2;
        if (big_edit(w, kept, COUNT, item[COUNT - 1], mid))
            hi = mid;
        else
            lo = mid;
    }
    for (long k = 0; k < 12; k++)
        big_edit(w, kept, COUNT, item[COUNT - 1], k);
    for (long k = hi > 80 ? hi - 80 : 0; k <= hi; k++)
        big_edit(w, kept, COUNT, item[COUNT - 1], k);
    free(w);
    free(kept);
    free(item);
}

int main(int argc, char **argv)
{
    sq_install();
    const char *vectors = vec_path(argc, argv, "storage.tsv");
    app a;
    memset(&a, 0, sizeof a);
    scn_driver driver = {
        .ctx = &a,
        .start = app_start,
        .stop = app_stop,
        .read_pass = app_read_pass,
        .thirty = app_thirty,
        .edit = drv_edit,
        .fail_cache = app_fail_cache,
        .exit = app_exit,
        .mode = app_mode,
        .damaged = app_damaged,
        .transactions = app_transactions,
        .entries = app_entries,
        .logs = app_logs,
    };
    scn_run(vectors, "edits/", &driver, argc > 2 ? argv[2] : argv[1]);
    vec_check(scn_ran > 0, NULL, "S3", "no edits scenario ran (%ld skipped)", scn_skipped);
    vec_check(scn_skipped == 0, NULL, "H11", "%ld edits scenarios were skipped", scn_skipped);
    test_disabled();
    test_dropped();
    test_written();
    test_behind();
    test_missing_at_zero();
    test_stamp();
    test_step5();
    test_step6();
    test_step6_in_last_step();
    test_out_of_memory();
    test_cache_failures();
    test_cache_broken_in_step_6();
    test_invalid_line();
    test_many_writes();
    return vec_done("edits");
}
