// covers: 12.1, 12.2, 12.3, 12.4
/* The export of section 12 through the public API (wp_export_text), against
   harness/vectors export.tsv from the reference (reference/export.py).  A row
   is one of
     export LINES TEXT   the lines (hex joined by ';', "-": none) are one log
                         in the folder of a new install; after a read pass
                         wp_export_text gives exactly TEXT (hex)
     utc T TEXT          wp_export_utc(T) (12.3)
     field BYTES TEXT    wp_export_field(BYTES) (12.4; "-": empty)
   Then the direct checks of 12.1: export makes no edit (the folder's files
   are the same bytes), commits no field (a dirty budget stays dirty and
   shows its content), changes nothing shown, works in "Folder unavailable"
   mode, and gives NULL when memory runs out, every allocation failing in
   turn, and the text again after that.

   export_test VECTOR_DIR */
#include "vec.h"

#include <inttypes.h>

#include "buf.h"
#include "core.h"
#include "crc32.h"
#include "export.h"
#include "fakes.h"
#include "waypoint.h"
#include "waypoint_test.h"

#define ROOT "/private/logs"
#define OTHER_LOG "0123456789abcdef.log" /* the lines' own install (gen.py EFF_ID) */

typedef struct device {
    wp_fake fake;
    wp_core *core;
} device;

static void open_device(device *d)
{
    const uint8_t id[8] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xfe};
    wp_fake_init(&d->fake, ":memory:", 5);
    wp_fake_force(&d->fake, id, sizeof id);
    d->core = NULL;
    wp_status s = wp_open(wp_fake_host(&d->fake), &d->core);
    if (s != WP_OK || !d->core)
        vec_die("wp_open gave status %d", (int)s);
}

static void close_device(device *d)
{
    wp_close(d->core);
    wp_fake_free(&d->fake);
}

/* The log of `hex` lines ("-": none) in the folder, then a read pass. */
static void deliver(device *d, const char *hex)
{
    wp_buf log;
    wp_buf_init(&log);
    if (strcmp(hex, "-") != 0) {
        size_t n = strlen(hex);
        for (size_t i = 0; i + 1 < n; i += 2) {
            if (hex[i] == ';') {
                i--; /* the next pair starts after the ';' */
                continue;
            }
            int hi = vec_hexdigit(hex[i]), lo = vec_hexdigit(hex[i + 1]);
            if (hi < 0 || lo < 0 || wp_buf_append_byte(&log, (uint8_t)(hi * 16 + lo)) != WP_ERR_OK)
                vec_die("bad lines in a vector");
        }
    }
    wp_fake_deliver(wp_fake_mkdir(&d->fake, ROOT), OTHER_LOG, log.data, log.len);
    wp_buf_free(&log);
    if (wp_folder_changed(d->core) != WP_OK)
        vec_die("read pass failed");
}

static bool same_text(const char *got, size_t got_len, const uint8_t *want, size_t want_len)
{
    return got != NULL && got_len == want_len &&
           (want_len == 0 || memcmp(got, want, want_len) == 0);
}

static void row_export(const vec_file *v)
{
    device d;
    size_t want_len = 0, len = 0;
    uint8_t *want = vec_bytes(v, 2, &want_len);
    open_device(&d);
    deliver(&d, vec_str(v, 1));
    const char *got = wp_export_text(d.core, &len);
    vec_check(same_text(got, len, want, want_len), v, "12.2 12.3 12.4",
              "export text differs (%zu bytes, want %zu)", len, want_len);
    /* Asked again, nothing having changed: the same text. */
    got = wp_export_text(d.core, &len);
    vec_check(same_text(got, len, want, want_len), v, "12.1", "a second export differs");
    free(want);
    close_device(&d);
}

static void row_utc(const vec_file *v)
{
    char out[WP_EXPORT_UTC_CAP];
    size_t want_len = 0;
    uint8_t *want = vec_bytes(v, 2, &want_len);
    size_t n = wp_export_utc((int64_t)vec_int(v, 1), out);
    vec_check(n == want_len && memcmp(out, want, n) == 0 && out[n] == '\0', v, "12.3",
              "utc of %s gave \"%s\"", vec_str(v, 1), out);
    free(want);
}

static void row_field(const vec_file *v)
{
    size_t in_len = 0, want_len = 0;
    uint8_t *in = vec_bytes(v, 1, &in_len);
    uint8_t *want = vec_bytes(v, 2, &want_len);
    wp_buf out;
    wp_buf_init(&out);
    wp_err e = wp_export_field(&out, in ? in : (const uint8_t *)"", in_len);
    vec_check(e == WP_ERR_OK && out.len == want_len &&
                  (want_len == 0 || memcmp(out.data, want, want_len) == 0),
              v, "12.4", "field %s written wrong", vec_str(v, 1));
    wp_buf_free(&out);
    free(in);
    free(want);
}

/* ---- 12.1 ----------------------------------------------------------------------------- */

/* A task with a comma in its title and a step, made through the API. */
static void add_task(device *d)
{
    const wp_field todo = {WP_FIELD_CREATE_TODO, {{0}}, 0};
    if (wp_show_view(d->core, WP_VIEW_TODO) != WP_OK ||
        wp_field_changed(d->core, todo, "Buy milk, eggs", NULL) != WP_OK ||
        wp_field_enter(d->core, todo) != WP_OK)
        vec_die("adding a task failed");
}

static wp_fake_file *own_log(device *d)
{
    wp_fake_folder *f = wp_fake_folder_find(&d->fake, ROOT);
    for (size_t i = 0; f && i < f->count; i++)
        if (strncmp(f->files[i]->name, "fffffffffffffffe", 16) == 0)
            return f->files[i];
    return NULL;
}

static void test_no_edit_no_commit(void)
{
    device d;
    open_device(&d);
    add_task(&d);
    const wp_field budget = {WP_FIELD_BUDGET, {{0}}, 0};
    if (wp_show_view(d.core, WP_VIEW_SETTINGS) != WP_OK ||
        wp_field_changed(d.core, budget, "123", NULL) != WP_OK)
        vec_die("typing in a budget failed");
    wp_fake_file *log = own_log(&d);
    if (!log)
        vec_die("no own log");
    size_t before_len = log->len;
    uint8_t *before = malloc(before_len ? before_len : 1);
    if (!before)
        vec_die("out of memory");
    memcpy(before, log->data, before_len);

    size_t len = 0;
    const char *text = wp_export_text(d.core, &len);
    vec_check(text != NULL && len > 0, NULL, "12.1", "no export text");
    bool found = false;
    for (size_t i = 0; text != NULL && i + 16 <= len && !found; i++)
        found = memcmp(text + i, "\"Buy milk, eggs\"", 16) == 0;
    vec_check(found, NULL, "12.4", "the title with a comma is not quoted in the export");
    log = own_log(&d);
    vec_check(log && log->len == before_len && memcmp(log->data, before, before_len) == 0, NULL,
              "12.1", "export changed the own log");
    const wp_screen *s = wp_screen_now(d.core);
    vec_check(s && s->view == WP_VIEW_SETTINGS && strcmp(s->budgets[0].content, "123") == 0, NULL,
              "12.1", "the dirty budget field did not stay dirty");
    free(before);
    close_device(&d);
}

static void test_folder_unavailable(void)
{
    device d;
    open_device(&d);
    add_task(&d);
    size_t len = 0;
    const char *text = wp_export_text(d.core, &len);
    char *was = malloc(len ? len : 1);
    if (!text || !was)
        vec_die("no export text");
    memcpy(was, text, len);
    size_t was_len = len;
    wp_fake_folder_find(&d.fake, ROOT)->available = false;
    if (wp_folder_changed(d.core) != WP_OK)
        vec_die("read pass failed");
    const wp_screen *s = wp_screen_now(d.core);
    vec_check(s && s->banner != NULL && !s->can_edit, NULL, "12.1",
              "the folder did not become unavailable");
    text = wp_export_text(d.core, &len);
    vec_check(same_text(text, len, (const uint8_t *)was, was_len), NULL, "12.1",
              "export in \"Folder unavailable\" mode differs from the cache");
    free(was);
    close_device(&d);
}

/* Lines from another install that add `count` tasks with long titles, so
   that the items, the screen and the export text all need more memory at
   the next call. */
static void grow(device *d, int count)
{
    static int l = 1000; /* every line newer than the last */
    static int next = 0x700;
    wp_fake_folder *f = wp_fake_mkdir(&d->fake, ROOT);
    wp_fake_file *log = wp_fake_file_find(f, OTHER_LOG);
    wp_buf all;
    wp_buf_init(&all);
    if (log && log->exists && wp_buf_append(&all, log->data, log->len) != WP_ERR_OK)
        vec_die("out of memory");
    for (int k = 0; k < count; k++) {
        char json[400], line[440], title[201];
        memset(title, 'a' + k % 26, 200);
        title[200] = '\0';
        snprintf(
            json, sizeof json,
            "{\"l\":%d,\"c\":0,\"d\":\"0123456789abcdef\",\"w\":[[\"t%016x\",\"title\",\"%s\"]]}",
            l++, next++, title);
        uint32_t crc = wp_crc32((const uint8_t *)json, strlen(json));
        snprintf(line, sizeof line, "%08" PRIx32 " %s\n", crc, json);
        if (wp_buf_append(&all, line, strlen(line)) != WP_ERR_OK)
            vec_die("out of memory");
    }
    wp_fake_deliver(f, OTHER_LOG, all.data, all.len);
    wp_buf_free(&all);
    (void)wp_folder_changed(d->core); /* may fail under cache faults */
}

/* Every allocation failing in turn: NULL, and the text again at the next
   call.  Before each try the folder grows, so that the call must allocate. */
static void test_no_memory(void)
{
    device d;
    open_device(&d);
    add_task(&d);
    bool finished = false;
    long failed = 0;
    for (long n = 0; n < 2000 && !finished; n++) {
        grow(&d, 8);
        wp_buf_fail_after(n);
        size_t len = 0;
        const char *text = wp_export_text(d.core, &len);
        wp_buf_fail_after(-1);
        finished = text != NULL;
        failed += text == NULL;
        vec_check(text != NULL || len == 0, NULL, "12.1", "NULL export with a length");
        size_t again_len = 0;
        const char *again = wp_export_text(d.core, &again_len);
        vec_check(again != NULL && (!text || (len == again_len && memcmp(text, again, len) == 0)),
                  NULL, "12.1", "export after allocation %ld failed differs", n);
    }
    vec_check(finished && failed > 0, NULL, "12.1",
              "export never failed, or never finished within 2000 allocations (%ld failed)",
              failed);
    close_device(&d);
}

/* wp_export_build with an arena that cannot give the sort keys. */
static void test_build_no_memory(void)
{
    device d;
    open_device(&d);
    add_task(&d);
    size_t len = 0;
    if (!wp_export_text(d.core, &len))
        vec_die("no export text");
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_buf out;
    wp_buf_init(&out);
    wp_buf_fail_after(0);
    wp_err e = wp_export_build(&d.core->items, arena, &out);
    wp_buf_fail_after(-1);
    vec_check(e == WP_ERR_NO_MEMORY, NULL, "12.2", "no memory for the keys gave %d", (int)e);
    wp_buf_free(&out);
    wp_arena_free(arena);
    close_device(&d);
}

/* Cache transactions failing from the `good`-th on: no text, or the text
   of the cache, and never a half one; after the faults the text again. */
static void test_cache_faults(void)
{
    long nulls = 0;
    for (size_t good = 0; good < 12; good++) {
        device d;
        open_device(&d);
        add_task(&d);
        size_t len = 0;
        const char *text = wp_export_text(d.core, &len);
        char *was = malloc(len ? len : 1);
        if (!text || !was)
            vec_die("no export text");
        memcpy(was, text, len);
        size_t was_len = len;
        wp_test_fail_cache(d.core, good, 1000);
        grow(&d, 1); /* a read pass that cannot write the cache */
        text = wp_export_text(d.core, &len);
        if (text) { /* the new task is in it */
            free(was);
            was = malloc(len);
            if (!was)
                vec_die("out of memory");
            memcpy(was, text, len);
            was_len = len;
        }
        nulls += text == NULL;
        vec_check(text != NULL || len == 0, NULL, "12.1", "NULL export with a length");
        wp_test_fail_cache(d.core, 0, 0);
        /* NULL means: ask again after the next call; after an exit status
           (1.9: the cache could not be made) there is none. */
        wp_status st = wp_folder_changed(d.core);
        text = wp_export_text(d.core, &len);
        vec_check(st != WP_OK ? text == NULL : text != NULL && len >= was_len, NULL, "12.1",
                  "export after the cache faults ended (good %zu, status %d)", good, (int)st);
        free(was);
        close_device(&d);
    }
    vec_check(nulls > 0, NULL, "12.1", "no cache fault gave a NULL export");
}

int main(int argc, char **argv)
{
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "export.tsv"));
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        if (strcmp(kind, "export") == 0)
            row_export(&v);
        else if (strcmp(kind, "utc") == 0)
            row_utc(&v);
        else if (strcmp(kind, "field") == 0)
            row_field(&v);
        else
            vec_die("%s:%ld: unknown vector kind %s", v.path, v.number, kind);
    }
    test_no_edit_no_commit();
    test_folder_unavailable();
    test_no_memory();
    test_build_no_memory();
    test_cache_faults();
    return vec_done("export");
}
