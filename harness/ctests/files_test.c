/* Checks of WO-2.06 (core/src/files.h) on the C folder fake of H11
   (harness/fakes/c): list sizes and failure, reading in pieces, a file
   that shrinks during a read, append as one call, the repair of 1.8, and
   every allocation failing in turn.  A thin layer between the core and the
   fake records the sequence of host calls, can fail the k-th call, and
   changes the file or the size a call reports.  No vectors. */
// covers: 1.8, 1.12
#include "buf.h"
#include "fakes.h"
#include "files.h"
#include "vec.h"

#define DIR "/folder"
#define PIECE 65536

/* A request for memory no machine has must fail, not abort, under ASan. */
const char *__asan_default_options(void);
const char *__asan_default_options(void)
{
    return "allocator_may_return_null=1";
}

static uint8_t pat(size_t i)
{
    return (uint8_t)((i * 31 + (i >> 8)) & 0xff);
}

static uint8_t *pattern(size_t n)
{
    uint8_t *p = malloc(n ? n : 1);
    if (!p)
        vec_die("out of memory");
    for (size_t i = 0; i < n; i++)
        p[i] = pat(i);
    return p;
}

/* ---- the layer between the core and the fake ---------------------------- */

typedef struct tap {
    wp_fake *fake;
    wp_folder inner;
    wp_folder folder; /* what the core gets */
    char log[64];     /* one letter per host call: L S R A F */
    size_t nlog;
    long fail_at; /* the call with this number (from 0) fails; -1: none */
    struct {
        uint64_t offset;
        size_t len;
    } reads[64];
    size_t nreads;
    size_t append_len[8];
    size_t nappends;
    /* After a size call the file becomes the first `change_to` bytes of the pattern. */
    bool change_after_size;
    size_t change_to;
    bool override_size; /* the size call reports this */
    uint64_t size_override;
    size_t list_stop; /* the list call delivers this many names, then fails */
    size_t list_delivered;
    long list_calls;
    int got_lies; /* a read that worked reports 1: one byte more than asked, 2: no bytes */
} tap;

static bool take(tap *t, char letter)
{
    long number = (long)t->nlog;
    if (t->nlog < sizeof t->log - 1) {
        t->log[t->nlog++] = letter;
        t->log[t->nlog] = '\0';
    }
    return t->fail_at == number;
}

typedef struct each_ctx {
    tap *t;
    void (*each)(void *arg, const char *name);
    void *arg;
} each_ctx;

/* The name is valid during the callback only (the trap of WO-2.06). */
static void each_clobbered(void *arg, const char *name)
{
    each_ctx *c = arg;
    if (c->t->list_delivered >= c->t->list_stop)
        return;
    c->t->list_delivered++;
    size_t n = strlen(name);
    char *scratch = malloc(n + 1);
    if (!scratch)
        vec_die("out of memory");
    memcpy(scratch, name, n + 1);
    c->each(c->arg, scratch);
    memset(scratch, 'X', n);
    free(scratch);
}

static bool t_list(void *ctx, const char *folder, void (*each)(void *arg, const char *name),
                   void *arg)
{
    tap *t = ctx;
    t->list_calls++;
    t->list_delivered = 0;
    if (take(t, 'L'))
        return false;
    each_ctx c = {t, each, arg};
    bool ok = t->inner.list(t->inner.ctx, folder, each_clobbered, &c);
    return ok && t->list_stop == SIZE_MAX;
}

static bool t_create(void *ctx, const char *folder)
{
    tap *t = ctx;
    return t->inner.create(t->inner.ctx, folder);
}

static bool t_can_write(void *ctx, const char *folder)
{
    tap *t = ctx;
    return t->inner.can_write(t->inner.ctx, folder);
}

static bool t_size(void *ctx, const char *folder, const char *name, uint64_t *size)
{
    tap *t = ctx;
    if (take(t, 'S'))
        return false;
    bool ok = t->inner.size(t->inner.ctx, folder, name, size);
    if (ok && t->override_size)
        *size = t->size_override;
    if (ok && t->change_after_size) {
        uint8_t *data = pattern(t->change_to);
        wp_fake_deliver(wp_fake_folder_find(t->fake, folder), name, data, t->change_to);
        free(data);
    }
    return ok;
}

static bool t_read(void *ctx, const char *folder, const char *name, uint64_t offset, uint8_t *out,
                   size_t len, size_t *got)
{
    tap *t = ctx;
    if (t->nreads < sizeof t->reads / sizeof t->reads[0]) {
        t->reads[t->nreads].offset = offset;
        t->reads[t->nreads].len = len;
    }
    t->nreads++;
    if (take(t, 'R'))
        return false;
    bool ok = t->inner.read(t->inner.ctx, folder, name, offset, out, len, got);
    if (ok && t->got_lies == 1)
        *got = len + 1;
    else if (ok && t->got_lies == 2)
        *got = 0;
    return ok;
}

static bool t_append(void *ctx, const char *folder, const char *name, const uint8_t *data,
                     size_t len)
{
    tap *t = ctx;
    if (t->nappends < sizeof t->append_len / sizeof t->append_len[0])
        t->append_len[t->nappends] = len;
    t->nappends++;
    if (take(t, 'A'))
        return false;
    return t->inner.append(t->inner.ctx, folder, name, data, len);
}

static bool t_flush(void *ctx, const char *folder, const char *name)
{
    tap *t = ctx;
    if (take(t, 'F'))
        return false;
    return t->inner.flush(t->inner.ctx, folder, name);
}

static wp_fake g_fake;
static tap g_tap;

/* A new device with the folder DIR, and a tap in front of it. */
static void reset(void)
{
    static bool first = true;
    if (!first)
        wp_fake_free(&g_fake);
    first = false;
    wp_fake_init(&g_fake, ":memory:", 1);
    wp_fake_mkdir(&g_fake, DIR);
    memset(&g_tap, 0, sizeof g_tap);
    g_tap.fake = &g_fake;
    g_tap.inner = wp_fake_host(&g_fake)->folder;
    g_tap.fail_at = -1;
    g_tap.list_stop = SIZE_MAX;
    g_tap.folder = (wp_folder){.ctx = &g_tap,
                               .list = t_list,
                               .create = t_create,
                               .can_write = t_can_write,
                               .size = t_size,
                               .read = t_read,
                               .append = t_append,
                               .flush = t_flush};
}

static void clear_log(void)
{
    g_tap.nlog = 0;
    g_tap.log[0] = '\0';
    g_tap.nreads = 0;
    g_tap.nappends = 0;
}

static wp_fake_folder *dir(void)
{
    return wp_fake_folder_find(&g_fake, DIR);
}

static void put(const char *name, const uint8_t *data, size_t len)
{
    wp_fake_deliver(dir(), name, data, len);
}

static void put_str(const char *name, const char *s)
{
    put(name, (const uint8_t *)s, strlen(s));
}

/* The bytes of `name` in the fake; *exists false when there is no such file. */
static const uint8_t *file_bytes(const char *name, size_t *len, bool *exists)
{
    wp_fake_file *f = wp_fake_file_find(dir(), name);
    *exists = f && f->exists;
    *len = *exists ? f->len : 0;
    return *exists ? f->data : NULL;
}

static bool file_is(const char *name, const char *want)
{
    size_t len;
    bool exists;
    const uint8_t *data = file_bytes(name, &len, &exists);
    return exists && len == strlen(want) && (len == 0 || memcmp(data, want, len) == 0);
}

static bool log_is(const char *want)
{
    return strcmp(g_tap.log, want) == 0;
}

static wp_arena *new_arena(void)
{
    wp_arena *a = NULL;
    if (wp_arena_new(&a) != WP_ERR_OK)
        vec_die("out of memory");
    return a;
}

/* ---- list ---------------------------------------------------------------- */

static void name_of(size_t i, char out[16])
{
    snprintf(out, 16, "n%05zu", i);
}

static void fill_folder(size_t count)
{
    for (size_t i = 0; i < count; i++) {
        char name[16];
        name_of(i, name);
        put(name, (const uint8_t *)"x", 1);
    }
}

#define NAMES_SENTINEL ((const char **)(uintptr_t)8)

static void check_list_sizes(void)
{
    static const size_t sizes[] = {0, 1, 3, 3000};
    for (size_t s = 0; s < sizeof sizes / sizeof sizes[0]; s++) {
        size_t n = sizes[s];
        reset();
        fill_folder(n);
        wp_arena *arena = new_arena();
        bool ok = false;
        const char **names = NAMES_SENTINEL;
        size_t count = 777;
        wp_err e = wp_files_list(&g_tap.folder, DIR, arena, &ok, &names, &count);
        vec_check(e == WP_ERR_OK && ok, NULL, "1.7", "list of %zu files gave %d, ok %d", n, (int)e,
                  (int)ok);
        vec_check(count == n, NULL, "1.7", "list of %zu files counted %zu", n, count);
        vec_check(g_tap.list_calls == 1 && g_fake.calls[WP_FAKE_CALL_LIST] == 1, NULL, "1.7",
                  "list is one host call");
        bool all = e == WP_ERR_OK && count == n && (n == 0 || names != NULL);
        for (size_t i = 0; all && i < n; i++) {
            char want[16];
            name_of(i, want); /* the host's order: the fake lists by the bytes of the name */
            all = names[i] != NULL && strcmp(names[i], want) == 0;
        }
        vec_check(all, NULL, "MEM-1", "the %zu names are not copies in the order of the host", n);
        /* Found by contains. */
        if (n > 0 && all) {
            char first[16], last[16];
            name_of(0, first);
            name_of(n - 1, last);
            vec_check(wp_files_contains((const char *const *)names, count, first) &&
                          wp_files_contains((const char *const *)names, count, last),
                      NULL, "1.7", "contains misses a name of the list");
        }
        wp_arena_free(arena);
    }
}

static void check_list_failures(void)
{
    /* No such folder, the folder away, the list call failing, and a list that fails half-way. */
    for (int how = 0; how < 4; how++) {
        reset();
        fill_folder(10);
        const char *folder = DIR;
        if (how == 0)
            folder = "/missing";
        else if (how == 1)
            dir()->available = false;
        else if (how == 2)
            g_tap.fail_at = 0;
        else
            g_tap.list_stop = 4;
        wp_arena *arena = new_arena();
        bool ok = true;
        const char **names = NAMES_SENTINEL;
        size_t count = 777;
        wp_err e = wp_files_list(&g_tap.folder, folder, arena, &ok, &names, &count);
        /* A failed host call is not an error of the core (1.7). */
        vec_check(e == WP_ERR_OK, NULL, "1.7", "failed list (case %d) gave error %d", how, (int)e);
        vec_check(!ok, NULL, "1.7", "failed list (case %d) set ok", how);
        vec_check(names == NAMES_SENTINEL && count == 777, NULL, "1.7",
                  "failed list (case %d) changed its outputs", how);
        wp_arena_free(arena);
    }
}

static void check_contains(void)
{
    const char *names[] = {"a.log", "b.log", "ab.log", ""};
    vec_check(wp_files_contains(names, 4, "a.log"), NULL, "1.7", "contains: first");
    vec_check(wp_files_contains(names, 4, "ab.log"), NULL, "1.7", "contains: third");
    vec_check(wp_files_contains(names, 4, ""), NULL, "1.7", "contains: empty name");
    vec_check(!wp_files_contains(names, 4, "a.lo"), NULL, "1.7", "contains: prefix");
    vec_check(!wp_files_contains(names, 4, "a.logx"), NULL, "1.7", "contains: longer");
    vec_check(!wp_files_contains(names, 4, "A.log"), NULL, "1.7", "contains: case");
    vec_check(!wp_files_contains(names, 3, ""), NULL, "1.7", "contains: past the count");
    vec_check(!wp_files_contains(names, 0, "a.log"), NULL, "1.7", "contains: no names");
    vec_check(!wp_files_contains(NULL, 0, "a.log"), NULL, "1.7", "contains: NULL, no names");
}

/* ---- read ---------------------------------------------------------------- */

static bool buf_is_pattern(const wp_buf *b, size_t n)
{
    if (b->len != n)
        return false;
    for (size_t i = 0; i < n; i++)
        if (b->data[i] != pat(i))
            return false;
    return true;
}

static void junk_buf(wp_buf *b)
{
    wp_buf_init(b);
    if (wp_buf_append_str(b, "junk") != WP_ERR_OK)
        vec_die("out of memory");
}

static void check_read_sizes(void)
{
    static const size_t sizes[] = {0, 1, PIECE - 1, PIECE, PIECE + 1, 2 * PIECE, 200000};
    for (size_t s = 0; s < sizeof sizes / sizeof sizes[0]; s++) {
        size_t n = sizes[s];
        reset();
        uint8_t *data = pattern(n);
        put("f.log", data, n);
        free(data);
        wp_buf out;
        junk_buf(&out);
        bool ok = false;
        wp_err e = wp_files_read_all(&g_tap.folder, DIR, "f.log", &out, &ok);
        vec_check(e == WP_ERR_OK && ok, NULL, "1.7", "read of %zu bytes gave %d, ok %d", n, (int)e,
                  (int)ok);
        vec_check(buf_is_pattern(&out, n), NULL, "1.7",
                  "read of %zu bytes: wrong content, %zu bytes", n, out.len);
        vec_check(g_tap.log[0] == 'S' && g_fake.calls[WP_FAKE_CALL_SIZE] == 1, NULL, "1.7",
                  "read of %zu bytes does not start with one size call", n);
        /* In pieces of at most 65536 bytes, from offset 0, each where the last ended. */
        bool pieces = g_tap.nreads <= 64 && g_tap.nreads >= (n + PIECE - 1) / PIECE &&
                      g_tap.nreads <= n / PIECE + 1;
        uint64_t at = 0;
        for (size_t i = 0; pieces && i < g_tap.nreads; i++) {
            pieces = g_tap.reads[i].offset == at && g_tap.reads[i].len <= PIECE &&
                     (g_tap.reads[i].len > 0 || n == 0); /* 0 bytes: one read of 0 */
            at += g_tap.reads[i].len;
        }
        vec_check(pieces, NULL, "1.7", "read of %zu bytes made %zu reads, not in pieces of %d", n,
                  g_tap.nreads, PIECE);
        wp_buf_free(&out);
    }
}

/* MEM-6, MEM-7: an empty file into a buffer with no memory; memory kept for the next read. */
static void check_read_memory(void)
{
    reset();
    put("empty.log", NULL, 0);
    wp_buf out;
    wp_buf_init(&out);
    bool ok = false;
    wp_err e = wp_files_read_all(&g_tap.folder, DIR, "empty.log", &out, &ok);
    vec_check(e == WP_ERR_OK && ok && out.len == 0, NULL, "MEM-6", "read of an empty file");
    wp_buf_free(&out);

    uint8_t *data = pattern(200000);
    put("big.log", data, 200000);
    free(data);
    wp_buf_init(&out);
    if (wp_buf_reserve(&out, 300000) != WP_ERR_OK)
        vec_die("out of memory");
    size_t cap = out.cap;
    uint8_t *mem = out.data;
    e = wp_files_read_all(&g_tap.folder, DIR, "big.log", &out, &ok);
    vec_check(e == WP_ERR_OK && ok && buf_is_pattern(&out, 200000), NULL, "MEM-7",
              "read into a big buffer");
    vec_check(out.cap == cap && out.data == mem, NULL, "MEM-7", "the memory of `out` was not kept");
    /* The second read needs no memory at all. */
    wp_buf_fail_after(0);
    e = wp_files_read_all(&g_tap.folder, DIR, "big.log", &out, &ok);
    wp_buf_fail_after(-1);
    vec_check(e == WP_ERR_OK && ok && buf_is_pattern(&out, 200000), NULL, "MEM-7",
              "a read into a buffer that is big enough allocated (gave %d)", (int)e);
    /* The empty file replaces the content and keeps the memory. */
    e = wp_files_read_all(&g_tap.folder, DIR, "empty.log", &out, &ok);
    vec_check(e == WP_ERR_OK && ok && out.len == 0 && out.cap == cap, NULL, "MEM-7",
              "empty file after a big one");
    wp_buf_free(&out);
}

/* 1.10: an empty file is still read once (of 0 bytes), so one that cannot be read
   is found out; a log reserves its own size only, not its size on top of `out`. */
static void check_read_empty_and_reserve(void)
{
    /* The read of an empty file: one call of 0 bytes, ok. */
    reset();
    put("e.log", NULL, 0);
    wp_buf out;
    junk_buf(&out);
    bool ok = false;
    wp_err e = wp_files_read_all(&g_tap.folder, DIR, "e.log", &out, &ok);
    vec_check(e == WP_ERR_OK && ok && out.len == 0 && g_tap.nreads == 1 && g_tap.reads[0].len == 0,
              NULL, "1.10", "empty file: %zu read calls, ok %d", g_tap.nreads, (int)ok);
    wp_buf_free(&out);
    /* ... and when that read fails the file cannot be read. */
    reset();
    put("e.log", NULL, 0);
    g_tap.fail_at = 1; /* the size is call 0, the read call 1 */
    junk_buf(&out);
    ok = true;
    e = wp_files_read_all(&g_tap.folder, DIR, "e.log", &out, &ok);
    vec_check(e == WP_ERR_OK && !ok && out.len == 0, NULL, "1.10",
              "empty file whose read fails: error %d, ok %d", (int)e, (int)ok);
    wp_buf_free(&out);

    /* A log reserves its own size: a buffer holding 100000 bytes does not grow for another
       file of 100000. */
    reset();
    uint8_t *data = pattern(100000);
    put("f.log", data, 100000);
    wp_buf_init(&out);
    if (wp_buf_append(&out, data, 100000) != WP_ERR_OK)
        vec_die("out of memory");
    const size_t cap = out.cap;
    e = wp_files_read_all(&g_tap.folder, DIR, "f.log", &out, &ok);
    vec_check(e == WP_ERR_OK && ok && buf_is_pattern(&out, 100000) && out.cap == cap, NULL, "MEM-7",
              "a second log reserved on top of the first (cap %zu, was %zu)", out.cap, cap);
    wp_buf_free(&out);
    /* Out of memory leaves `out` as it was. */
    junk_buf(&out);
    wp_buf_fail_after(0);
    e = wp_files_read_all(&g_tap.folder, DIR, "f.log", &out, &ok);
    wp_buf_fail_after(-1);
    vec_check(e == WP_ERR_NO_MEMORY && out.len == 4 && memcmp(out.data, "junk", 4) == 0, NULL,
              "MEM-1", "out of memory changed `out` (error %d, %zu bytes)", (int)e, out.len);
    wp_buf_free(&out);
    free(data);
}

static void check_read_failures(void)
{
    uint8_t *data = pattern(200000);
    /* A missing file, a file that cannot be opened, one that cannot be read, and a read that
       fails in the third piece. */
    for (int how = 0; how < 4; how++) {
        reset();
        put("f.log", data, 200000);
        const char *name = "f.log";
        if (how == 0)
            name = "missing.log";
        else if (how == 1)
            wp_fake_file_at(dir(), "f.log")->unopenable = true;
        else if (how == 2)
            wp_fake_file_at(dir(), "f.log")->unreadable = true;
        else {
            wp_fake_file *f = wp_fake_file_at(dir(), "f.log");
            f->has_unreadable_from = true;
            f->unreadable_from = 140000;
        }
        wp_buf out;
        junk_buf(&out);
        bool ok = true;
        wp_err e = wp_files_read_all(&g_tap.folder, DIR, name, &out, &ok);
        vec_check(e == WP_ERR_OK && !ok && out.len == 0, NULL, "1.7",
                  "failing read (case %d): error %d, ok %d, %zu bytes", how, (int)e, (int)ok,
                  out.len);
        wp_buf_free(&out);
    }
    /* Any one of the host calls failing: the size, then each read. */
    for (long k = 0; k < 5; k++) {
        reset();
        put("f.log", data, 200000);
        g_tap.fail_at = k;
        wp_buf out;
        junk_buf(&out);
        bool ok = true;
        wp_err e = wp_files_read_all(&g_tap.folder, DIR, "f.log", &out, &ok);
        vec_check(e == WP_ERR_OK && !ok && out.len == 0, NULL, "1.7",
                  "call %ld failing: error %d, ok %d, %zu bytes", k, (int)e, (int)ok, out.len);
        wp_buf_free(&out);
    }
    /* The folder away. */
    reset();
    put("f.log", data, 200000);
    dir()->available = false;
    wp_buf out;
    junk_buf(&out);
    bool ok = true;
    wp_err e = wp_files_read_all(&g_tap.folder, DIR, "f.log", &out, &ok);
    vec_check(e == WP_ERR_OK && !ok && out.len == 0, NULL, "1.7", "folder away");
    wp_buf_free(&out);
    free(data);
}

/* The file shrinks (or grows) between its size and its reads. */
static void check_read_changes(void)
{
    static const size_t to[] = {0, 1, 70000, PIECE, PIECE + 1, 2 * PIECE, 199999, 300000};
    for (size_t s = 0; s < sizeof to / sizeof to[0]; s++) {
        reset();
        uint8_t *data = pattern(200000);
        put("f.log", data, 200000);
        free(data);
        g_tap.change_after_size = true;
        g_tap.change_to = to[s];
        wp_buf out;
        junk_buf(&out);
        bool ok = false;
        wp_err e = wp_files_read_all(&g_tap.folder, DIR, "f.log", &out, &ok);
        /* A shorter file ends there; a longer one is read up to the size taken. */
        size_t want = to[s] < 200000 ? to[s] : 200000;
        vec_check(e == WP_ERR_OK && ok, NULL, "1.7", "file changed to %zu: error %d, ok %d", to[s],
                  (int)e, (int)ok);
        vec_check(buf_is_pattern(&out, want), NULL, "1.7",
                  "file changed to %zu: %zu bytes, want %zu", to[s], out.len, want);
        wp_buf_free(&out);
    }
    /* A size that is more than the file has, as when the file shrank before the first read. */
    reset();
    uint8_t *data = pattern(5000);
    put("f.log", data, 5000);
    free(data);
    g_tap.override_size = true;
    g_tap.size_override = 6000;
    wp_buf out;
    wp_buf_init(&out);
    bool ok = false;
    wp_err e = wp_files_read_all(&g_tap.folder, DIR, "f.log", &out, &ok);
    vec_check(e == WP_ERR_OK && ok && buf_is_pattern(&out, 5000), NULL, "1.7",
              "size larger than the file: %zu bytes", out.len);
    wp_buf_free(&out);
}

/* A host that reports more bytes than it was asked for breaks its contract (waypoint.h: "up to
   `len`"): the read fails, with nothing kept.  A host that reports none for a file that has a size
   (it shrank) leaves a repair with nothing to repair. */
static void check_read_lies(void)
{
    static const size_t sizes[] = {0, 1, 5000, PIECE + 1};
    for (size_t i = 0; i < sizeof sizes / sizeof *sizes; i++) {
        reset();
        uint8_t *data = pattern(sizes[i]);
        put("f.log", data, sizes[i]);
        free(data);
        g_tap.got_lies = 1;
        wp_buf out;
        junk_buf(&out);
        bool ok = true;
        wp_err e = wp_files_read_all(&g_tap.folder, DIR, "f.log", &out, &ok);
        vec_check(e == WP_ERR_OK && !ok && out.len == 0, NULL, "1.7",
                  "a read of %zu bytes that reported too many: error %d, ok %d, %zu bytes",
                  sizes[i], (int)e, (int)ok, out.len);
        wp_buf_free(&out);
    }
    /* repair: the file has a size but the read gives no byte */
    reset();
    put_str("r.log", "abc");
    g_tap.got_lies = 2;
    vec_check(wp_files_repair(&g_tap.folder, DIR, "r.log") && file_is("r.log", "abc"), NULL, "1.8",
              "repair of a file that read as empty");
}

/* MEM-4: a size no buffer can hold is out of memory, not a cast. */
static void check_read_huge(void)
{
    reset();
    uint8_t *data = pattern(1000);
    put("f.log", data, 1000);
    free(data);
    g_tap.override_size = true;
    wp_buf out;
    wp_buf_init(&out);
    bool ok = false;
    if (sizeof(size_t) < sizeof(uint64_t)) {
        g_tap.size_override = (uint64_t)SIZE_MAX + 1 + 1000;
        wp_err e = wp_files_read_all(&g_tap.folder, DIR, "f.log", &out, &ok);
        vec_check(e == WP_ERR_NO_MEMORY, NULL, "MEM-4", "a size over SIZE_MAX gave %d", (int)e);
    } else {
        /* Every size fits size_t here; a size nobody can allocate is out of memory, or the core
           reads what there is. */
        g_tap.size_override = UINT64_MAX / 2;
        wp_err e = wp_files_read_all(&g_tap.folder, DIR, "f.log", &out, &ok);
        vec_check(e == WP_ERR_NO_MEMORY || (e == WP_ERR_OK && ok && buf_is_pattern(&out, 1000)),
                  NULL, "MEM-4", "a huge size gave %d, ok %d, %zu bytes", (int)e, (int)ok, out.len);
    }
    wp_buf_free(&out);
}

/* ---- append -------------------------------------------------------------- */

static void check_append(void)
{
    /* One append call with all bytes, then one flush, also for a big write. */
    static const size_t sizes[] = {1, 100, 65536, 200000};
    for (size_t s = 0; s < sizeof sizes / sizeof sizes[0]; s++) {
        reset();
        uint8_t *data = pattern(sizes[s]);
        unsigned long appends = g_fake.calls[WP_FAKE_CALL_APPEND];
        unsigned long flushes = g_fake.calls[WP_FAKE_CALL_FLUSH];
        bool ok = wp_files_append(&g_tap.folder, DIR, "a.log", data, sizes[s]);
        vec_check(ok, NULL, "1.12", "append of %zu bytes failed", sizes[s]);
        vec_check(g_fake.calls[WP_FAKE_CALL_APPEND] - appends == 1 &&
                      g_fake.calls[WP_FAKE_CALL_FLUSH] - flushes == 1 && log_is("AF"),
                  NULL, "TIME-5", "append of %zu bytes made calls \"%s\"", sizes[s], g_tap.log);
        vec_check(g_tap.nappends == 1 && g_tap.append_len[0] == sizes[s], NULL, "TIME-5",
                  "append of %zu bytes is not one call of all its bytes", sizes[s]);
        size_t len;
        bool exists;
        const uint8_t *got = file_bytes("a.log", &len, &exists);
        vec_check(exists && len == sizes[s] && memcmp(got, data, len) == 0, NULL, "1.12",
                  "append of %zu bytes: wrong file", sizes[s]);
        /* The bytes are flushed: a power cut loses nothing. */
        wp_fake_power_cut(dir());
        got = file_bytes("a.log", &len, &exists);
        vec_check(exists && len == sizes[s], NULL, "1.12", "append of %zu bytes was not flushed",
                  sizes[s]);
        free(data);
    }
    /* After what is there. */
    reset();
    put_str("a.log", "old\n");
    vec_check(wp_files_append(&g_tap.folder, DIR, "a.log", (const uint8_t *)"new\n", 4), NULL,
              "1.12", "append to a file");
    vec_check(file_is("a.log", "old\nnew\n"), NULL, "1.12", "append goes after the content");
    /* 0 bytes: creates the file, flushes nothing, also from a NULL pointer (MEM-6). */
    reset();
    vec_check(wp_files_append(&g_tap.folder, DIR, "new.log", NULL, 0), NULL, "1.12",
              "append of 0 bytes failed");
    vec_check(file_is("new.log", "") && log_is("A") && g_fake.calls[WP_FAKE_CALL_FLUSH] == 0, NULL,
              "1.12", "append of 0 bytes: calls \"%s\"", g_tap.log);
    reset();
    put_str("a.log", "old\n");
    vec_check(wp_files_append(&g_tap.folder, DIR, "a.log", (const uint8_t *)"", 0) &&
                  file_is("a.log", "old\n") && log_is("A"),
              NULL, "1.12", "append of 0 bytes to a file");
}

static void check_append_failures(void)
{
    static const uint8_t line[] = "line\n";
    /* Each call failing through the tap; the append failing writes nothing. */
    for (long k = 0; k < 2; k++) {
        reset();
        put_str("a.log", "old\n");
        g_tap.fail_at = k;
        bool ok = wp_files_append(&g_tap.folder, DIR, "a.log", line, 5);
        vec_check(!ok, NULL, "1.12", "append with call %ld failing succeeded", k);
        vec_check(file_is("a.log", k == 0 ? "old\n" : "old\nline\n"), NULL, "1.12",
                  "append with call %ld failing: wrong file", k);
    }
    /* The faults of the fake: fail append, torn append, fail flush, read-only, folder away. */
    for (int how = 0; how < 5; how++) {
        reset();
        put_str("a.log", "old\n");
        if (how == 0)
            dir()->fail_append = 1;
        else if (how == 1) {
            dir()->has_tear_append = true;
            dir()->tear_append = 2;
        } else if (how == 2)
            dir()->fail_flush = 1;
        else if (how == 3)
            dir()->read_only = true;
        else
            dir()->available = false;
        bool ok = wp_files_append(&g_tap.folder, DIR, "a.log", line, 5);
        vec_check(!ok, NULL, "1.12", "append with fault %d succeeded", how);
    }
    /* A missing folder. */
    reset();
    vec_check(!wp_files_append(&g_tap.folder, "/missing", "a.log", line, 5), NULL, "1.12",
              "append to a missing folder");
    /* Even with no memory to allocate, an append and a repair need none (CONV-4). */
    reset();
    wp_buf_fail_after(0);
    bool ok = wp_files_append(&g_tap.folder, DIR, "a.log", line, 5);
    bool fixed = wp_files_repair(&g_tap.folder, DIR, "b.log");
    wp_buf_fail_after(-1);
    vec_check(ok && fixed, NULL, "CONV-4", "append or repair allocated memory");
}

/* ---- repair -------------------------------------------------------------- */

typedef struct repair_case {
    const char *name;
    const char *before; /* NULL: no file */
    const char *after;
    const char *calls;
} repair_case;

static void check_repair_cases(void)
{
    static const repair_case cases[] = {
        {"missing file", NULL, "", "AS"},
        {"empty file", "", "", "AS"},
        {"ends in newline", "abc\n", "abc\n", "ASR"},
        {"only a newline", "\n", "\n", "ASR"},
        {"empty last line", "abc\n\n", "abc\n\n", "ASR"},
        {"torn line", "abc", "abc\n", "ASRAF"},
        {"one byte", "a", "a\n", "ASRAF"},
        {"ends in CR", "abc\r", "abc\r\n", "ASRAF"},
        {"a lone CR", "\r", "\r\n", "ASRAF"},
        {"torn after a line", "abc\ndef", "abc\ndef\n", "ASRAF"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const repair_case *c = &cases[i];
        reset();
        if (c->before)
            put_str("r.log", c->before);
        bool ok = wp_files_repair(&g_tap.folder, DIR, "r.log");
        vec_check(ok, NULL, "1.8", "repair of %s failed", c->name);
        vec_check(file_is("r.log", c->after), NULL, "1.8", "repair of %s: wrong file", c->name);
        vec_check(log_is(c->calls), NULL, "1.8", "repair of %s made calls \"%s\", want \"%s\"",
                  c->name, g_tap.log, c->calls);
        /* The last byte is read at size - 1 (one byte), the newline is one byte. */
        if (strlen(c->calls) >= 3) {
            vec_check(g_tap.nreads == 1 && g_tap.reads[0].len == 1 &&
                          g_tap.reads[0].offset == strlen(c->before) - 1,
                      NULL, "1.8", "repair of %s reads the wrong byte", c->name);
        }
        if (strlen(c->calls) == 5) {
            vec_check(g_tap.nappends == 2 && g_tap.append_len[0] == 0 && g_tap.append_len[1] == 1,
                      NULL, "1.8", "repair of %s: appends of %zu and %zu bytes", c->name,
                      g_tap.append_len[0], g_tap.append_len[1]);
        } else {
            vec_check(g_tap.nappends == 1 && g_tap.append_len[0] == 0 &&
                          g_fake.calls[WP_FAKE_CALL_FLUSH] == 0,
                      NULL, "1.8", "repair of %s appended or flushed when it need not", c->name);
        }
        /* Again: nothing more to do, and no flush. */
        clear_log();
        ok = wp_files_repair(&g_tap.folder, DIR, "r.log");
        vec_check(ok && file_is("r.log", c->after) &&
                      (log_is("AS") || log_is("ASR")) /* an empty file reads nothing */,
                  NULL, "1.8", "second repair of %s: calls \"%s\"", c->name, g_tap.log);
    }
    /* A long file: the last byte only. */
    reset();
    uint8_t *data = pattern(200000);
    put("r.log", data, 200000);
    bool ok = wp_files_repair(&g_tap.folder, DIR, "r.log");
    size_t len;
    bool exists;
    const uint8_t *got = file_bytes("r.log", &len, &exists);
    bool newline = pat(199999) == '\n';
    vec_check(ok && exists && len == (newline ? 200000u : 200001u) &&
                  memcmp(got, data, 200000) == 0 && (newline || got[200000] == '\n'),
              NULL, "1.8", "repair of a long file");
    vec_check(g_tap.nreads == 1 && g_tap.reads[0].len == 1 && g_tap.reads[0].offset == 199999, NULL,
              "1.8", "repair of a long file reads %zu times", g_tap.nreads);
    free(data);
}

static void check_repair_failures(void)
{
    static const char *const before[] = {NULL, "", "abc\n", "abc"};
    static const size_t calls[] = {2, 2, 3, 5};
    /* Each call failing makes the repair fail (1.8). */
    for (size_t i = 0; i < 4; i++) {
        for (size_t k = 0; k < calls[i]; k++) {
            reset();
            if (before[i])
                put_str("r.log", before[i]);
            g_tap.fail_at = (long)k;
            bool ok = wp_files_repair(&g_tap.folder, DIR, "r.log");
            vec_check(!ok, NULL, "1.8", "repair of case %zu with call %zu failing succeeded", i, k);
            if (i == 3 && k < 3)
                vec_check(file_is("r.log", "abc"), NULL, "1.8",
                          "repair of case 3 with call %zu failing changed the file", k);
        }
    }
    /* The faults of the fake. */
    for (int how = 0; how < 6; how++) {
        reset();
        put_str("r.log", how == 5 ? "abc\n" : "abc");
        if (how == 0)
            dir()->fail_append = 1; /* the append of the newline */
        else if (how == 1)
            dir()->fail_flush = 1;
        else if (how == 2)
            dir()->read_only = true;
        else if (how == 3)
            dir()->available = false;
        else if (how == 4)
            wp_fake_file_at(dir(), "r.log")->unreadable = true;
        else
            wp_fake_file_at(dir(), "r.log")->unopenable = true;
        bool ok = wp_files_repair(&g_tap.folder, DIR, "r.log");
        vec_check(!ok, NULL, "1.8", "repair with fault %d succeeded", how);
    }
    /* A missing folder. */
    reset();
    vec_check(!wp_files_repair(&g_tap.folder, "/missing", "r.log"), NULL, "1.8",
              "repair in a missing folder");
}

/* ---- every allocation failing in turn (CONV-4, MEM-1) ----------------- */

static void check_list_memory(void)
{
    reset();
    fill_folder(40);
    wp_arena *arena = new_arena();
    bool failed = false;
    for (long n = 0; n < 5000; n++) {
        bool ok = false;
        const char **names = NAMES_SENTINEL;
        size_t count = 777;
        g_tap.list_calls = 0;
        wp_buf_fail_after(n);
        wp_err e = wp_files_list(&g_tap.folder, DIR, arena, &ok, &names, &count);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "CONV-4",
                  "list with allocation %ld failing gave error %d", n, (int)e);
        if (e == WP_ERR_NO_MEMORY) {
            failed = true;
            vec_check(names == NAMES_SENTINEL && count == 777 && !ok, NULL, "CONV-4",
                      "list with allocation %ld failing changed its outputs", n);
            /* The failure is returned after the host's list call ends (MEM-1). */
            vec_check(g_tap.list_calls == 1 && g_tap.list_delivered == 40, NULL, "MEM-1",
                      "list with allocation %ld failing: %ld calls, %zu names delivered", n,
                      g_tap.list_calls, g_tap.list_delivered);
            continue;
        }
        vec_check(ok && count == 40, NULL, "1.7", "list after %ld failures: ok %d, count %zu", n,
                  (int)ok, count);
        bool all = ok && count == 40;
        for (size_t i = 0; all && i < 40; i++) {
            char want[16];
            name_of(i, want);
            all = strcmp(names[i], want) == 0;
        }
        vec_check(all, NULL, "MEM-1", "list after %ld failures has wrong names", n);
        break;
    }
    vec_check(failed, NULL, "CONV-4", "a list of 40 names allocates nothing");
    wp_arena_free(arena);
}

static void check_read_memory_sweep(void)
{
    reset();
    uint8_t *data = pattern(200000);
    put("f.log", data, 200000);
    free(data);
    wp_buf out;
    wp_buf_init(&out);
    bool failed = false;
    for (long n = 0; n < 5000; n++) {
        bool ok = false;
        wp_buf_fail_after(n);
        wp_err e = wp_files_read_all(&g_tap.folder, DIR, "f.log", &out, &ok);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "CONV-4",
                  "read with allocation %ld failing gave error %d", n, (int)e);
        if (e == WP_ERR_NO_MEMORY) {
            failed = true;
            continue;
        }
        vec_check(ok && buf_is_pattern(&out, 200000), NULL, "1.7",
                  "read after %ld failures: wrong content", n);
        break;
    }
    vec_check(failed, NULL, "CONV-4", "a read of 200,000 bytes into no memory allocates nothing");
    wp_buf_free(&out);
    /* The same after a failure in a buffer that already holds something. */
    for (long n = 0; n < 3; n++) {
        wp_buf_init(&out);
        if (wp_buf_append_str(&out, "junk") != WP_ERR_OK)
            vec_die("out of memory");
        bool ok = false;
        wp_buf_fail_after(n);
        wp_err e = wp_files_read_all(&g_tap.folder, DIR, "f.log", &out, &ok);
        wp_buf_fail_after(-1);
        if (e == WP_ERR_OK)
            vec_check(ok && buf_is_pattern(&out, 200000), NULL, "1.7", "read: wrong content");
        wp_buf_free(&out);
    }
}

int main(void)
{
    check_list_sizes();
    check_list_failures();
    check_contains();
    check_read_sizes();
    check_read_memory();
    check_read_failures();
    check_read_empty_and_reserve();
    check_read_changes();
    check_read_huge();
    check_read_lies();
    check_append();
    check_append_failures();
    check_repair_cases();
    check_repair_failures();
    check_list_memory();
    check_read_memory_sweep();
    wp_fake_free(&g_fake);
    return vec_done("files");
}
