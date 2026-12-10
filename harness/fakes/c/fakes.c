/* C fakes of the four host interfaces: see fakes.h. */
#include "fakes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Small helpers --------------------------------------------------------- */

static void fake_die_oom(void)
{
    fprintf(stderr, "HARNESS ERROR: out of memory in the C fakes\n");
    exit(2);
}

static void *fake_alloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p)
        fake_die_oom();
    return p;
}

static void *fake_grow(void *p, size_t *cap, size_t need, size_t size)
{
    if (need <= *cap)
        return p;
    size_t cap2 = *cap ? *cap : 8;
    while (cap2 < need)
        cap2 *= 2;
    void *q = realloc(p, cap2 * size);
    if (!q)
        fake_die_oom();
    *cap = cap2;
    return q;
}

static char *fake_strdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = fake_alloc(n);
    memcpy(p, s, n);
    return p;
}

static uint8_t *fake_memdup(const uint8_t *data, size_t len)
{
    uint8_t *p = fake_alloc(len);
    if (len)
        memcpy(p, data, len);
    return p;
}

/* The cache file and its side files (docs/PLAN.md D-M2-5). */
static const char *const cache_suffixes[] = {"", "-wal", "-shm", "-journal"};
#define CACHE_SUFFIXES (sizeof cache_suffixes / sizeof cache_suffixes[0])

static char *fake_path(const char *base, const char *suffix, const char *more)
{
    size_t n = strlen(base) + strlen(suffix) + strlen(more) + 1;
    char *p = fake_alloc(n);
    snprintf(p, n, "%s%s%s", base, suffix, more);
    return p;
}

static bool file_exists(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return false;
    fclose(fp);
    return true;
}

static bool cache_in_memory(const wp_fake *f)
{
    return strcmp(f->cache_path, ":memory:") == 0;
}

/* Remove every cache file with this extra ending ("" or ".died").  True
   when none is left. */
static bool cache_remove(const wp_fake *f, const char *more)
{
    bool ok = true;
    for (size_t i = 0; i < CACHE_SUFFIXES; i++) {
        char *p = fake_path(f->cache_path, cache_suffixes[i], more);
        remove(p);
        if (file_exists(p))
            ok = false;
        free(p);
    }
    return ok;
}

static bool copy_file(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb");
    if (!in)
        return false;
    FILE *out = fopen(to, "wb");
    if (!out) {
        fclose(in);
        return false;
    }
    char buf[65536];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0)
        if (fwrite(buf, 1, n, out) != n)
            ok = false;
    if (ferror(in))
        ok = false;
    fclose(in);
    if (fclose(out) != 0)
        ok = false;
    return ok;
}

/* ---- Death ----------------------------------------------------------------- */

void wp_fake_die(wp_fake *f)
{
    if (f->dead)
        return;
    f->dead = true;
    f->die_at_call = -1;
    if (cache_in_memory(f))
        return;
    /* What a dead process leaves: the files as they are now.  -shm is
       rebuilt by SQLite from the WAL, so it is not kept. */
    cache_remove(f, ".died");
    for (size_t i = 0; i < CACHE_SUFFIXES; i++) {
        if (strcmp(cache_suffixes[i], "-shm") == 0)
            continue;
        char *from = fake_path(f->cache_path, cache_suffixes[i], "");
        char *to = fake_path(f->cache_path, cache_suffixes[i], ".died");
        if (file_exists(from) && !copy_file(from, to)) {
            fprintf(stderr, "HARNESS ERROR: cannot copy %s to %s\n", from, to);
            exit(2);
        }
        free(from);
        free(to);
    }
    /* A marker that a snapshot was taken, also when no cache file was. */
    char *mark = fake_path(f->cache_path, ".died-mark", "");
    FILE *fp = fopen(mark, "wb");
    if (!fp) {
        fprintf(stderr, "HARNESS ERROR: cannot write %s\n", mark);
        exit(2);
    }
    fclose(fp);
    free(mark);
}

void wp_fake_restart(wp_fake *f)
{
    if (f->dead && !cache_in_memory(f)) {
        if (!cache_remove(f, "")) {
            fprintf(stderr, "HARNESS ERROR: cannot remove the cache of the dead process "
                            "(is the core still open?)\n");
            exit(2);
        }
        for (size_t i = 0; i < CACHE_SUFFIXES; i++) {
            char *from = fake_path(f->cache_path, cache_suffixes[i], ".died");
            char *to = fake_path(f->cache_path, cache_suffixes[i], "");
            if (file_exists(from) && rename(from, to) != 0) {
                fprintf(stderr, "HARNESS ERROR: cannot rename %s\n", from);
                exit(2);
            }
            free(from);
            free(to);
        }
        char *mark = fake_path(f->cache_path, ".died-mark", "");
        remove(mark);
        free(mark);
    }
    f->dead = false;
    f->die_at_call = -1;
}

/* Every callback starts here: counts the call, and says whether it must
   fail because the app is dead (or dies at this call). */
static bool gone(wp_fake *f, int call)
{
    f->calls[call]++;
    if (f->dead)
        return true;
    if (f->die_at_call == 0) {
        wp_fake_die(f);
        return true;
    }
    if (f->die_at_call > 0)
        f->die_at_call--;
    return false;
}

/* ---- Clock ----------------------------------------------------------------- */

static int64_t floor_div(int64_t a, int64_t b)
{
    int64_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0)))
        q--;
    return q;
}

static int64_t cb_now_ms(void *ctx)
{
    wp_fake *f = ctx;
    gone(f, WP_FAKE_CALL_NOW); /* a clock cannot fail; a dead app reads nothing */
    return f->now_ms;
}

/* Days since 1970-01-01 to a civil date (H. Hinnant's days_from_civil, inverted). */
static void civil(int64_t z, int *y, int *m, int *d)
{
    z += 719468;
    int64_t era = floor_div(z, 146097);
    int64_t doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t yy = yoe + era * 400;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp = (5 * doy + 2) / 153;
    int64_t dd = doy - (153 * mp + 2) / 5 + 1;
    int64_t mm = mp < 10 ? mp + 3 : mp - 9;
    if (mm <= 2)
        yy++;
    if (yy > 1000000)
        yy = 1000000;
    if (yy < -1000000)
        yy = -1000000;
    *y = (int)yy;
    *m = (int)mm;
    *d = (int)dd;
}

static void cb_local_date(void *ctx, int *year, int *month, int *day)
{
    wp_fake *f = ctx;
    gone(f, WP_FAKE_CALL_DATE);
    int64_t local = f->now_ms;
    int64_t offset = (int64_t)f->utc_offset_min * 60000;
    /* FakeClock.local_day; saturate rather than overflow. */
    if (offset > 0 && local > INT64_MAX - offset)
        local = INT64_MAX;
    else if (offset < 0 && local < INT64_MIN - offset)
        local = INT64_MIN;
    else
        local += offset;
    civil(floor_div(local, 86400000), year, month, day);
}

/* FakeClock.today_start: the time local midnight of the local date was.
   Not counted with gone(): a clock cannot fail, and the die-at-call
   counts of the other interfaces stay as they were. */
static int64_t cb_today_start_ms(void *ctx)
{
    wp_fake *f = ctx;
    int64_t offset = (int64_t)f->utc_offset_min * 60000;
    int64_t local = f->now_ms;
    if (offset > 0 && local > INT64_MAX - offset)
        local = INT64_MAX;
    else if (offset < 0 && local < INT64_MIN - offset)
        local = INT64_MIN;
    else
        local += offset;
    int64_t day = floor_div(local, 86400000);
    if (day > INT64_MAX / 86400000 || day < INT64_MIN / 86400000)
        return day > 0 ? INT64_MAX : INT64_MIN;
    int64_t start = day * 86400000;
    if (offset > 0 && start < INT64_MIN + offset)
        return INT64_MIN;
    if (offset < 0 && start > INT64_MAX + offset)
        return INT64_MAX;
    return start - offset;
}

/* ---- Random ---------------------------------------------------------------- */

static uint64_t splitmix64(uint64_t *state)
{
    uint64_t z = (*state += 0x9e3779b97f4a7c15u);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9u;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebu;
    return z ^ (z >> 31);
}

static void cb_bytes(void *ctx, uint8_t *out, size_t len)
{
    wp_fake *f = ctx;
    if (gone(f, WP_FAKE_CALL_BYTES)) {
        if (len)
            memset(out, 0, len);
        return;
    }
    if (f->forced_count > 0) {
        wp_fake_bytes first = f->forced[0];
        if (first.len != len) {
            fprintf(stderr, "HARNESS ERROR: forced bytes have the wrong length (%zu, asked %zu)\n",
                    first.len, len);
            exit(2);
        }
        if (len)
            memcpy(out, first.data, len);
        free(first.data);
        memmove(f->forced, f->forced + 1, (f->forced_count - 1) * sizeof f->forced[0]);
        f->forced_count--;
        return;
    }
    for (size_t i = 0; i < len; i += 8) {
        uint64_t r = splitmix64(&f->seed_state);
        for (size_t k = 0; k < 8 && i + k < len; k++)
            out[i + k] = (uint8_t)(r >> (8 * k));
    }
}

void wp_fake_force(wp_fake *f, const uint8_t *data, size_t len)
{
    size_t cap = f->forced_count;
    f->forced = fake_grow(f->forced, &cap, f->forced_count + 1, sizeof f->forced[0]);
    f->forced[f->forced_count].data = fake_memdup(data, len);
    f->forced[f->forced_count].len = len;
    f->forced_count++;
}

/* ---- Private storage ------------------------------------------------------- */

static wp_fake_value *value_find(const wp_fake *f, const char *key)
{
    for (size_t i = 0; i < f->value_count; i++)
        if (strcmp(f->values[i].key, key) == 0)
            return &f->values[i];
    return NULL;
}

void wp_fake_put(wp_fake *f, const char *key, const uint8_t *data, size_t len)
{
    wp_fake_value *v = value_find(f, key);
    if (!v) {
        size_t cap = f->value_count;
        f->values = fake_grow(f->values, &cap, f->value_count + 1, sizeof f->values[0]);
        v = &f->values[f->value_count++];
        v->key = fake_strdup(key);
    } else {
        free(v->data);
    }
    v->data = fake_memdup(data, len);
    v->len = len;
}

const uint8_t *wp_fake_get(const wp_fake *f, const char *key, size_t *len)
{
    const wp_fake_value *v = value_find(f, key);
    *len = v ? v->len : 0;
    return v ? v->data : NULL;
}

static bool cb_get(void *ctx, const char *key, uint8_t *out, size_t cap, size_t *len)
{
    wp_fake *f = ctx;
    if (gone(f, WP_FAKE_CALL_GET))
        return false;
    if (f->fail_get > 0) {
        f->fail_get--;
        return false;
    }
    size_t n;
    const uint8_t *data = wp_fake_get(f, key, &n);
    *len = n;
    if (n > cap)
        return false;
    if (n)
        memcpy(out, data, n);
    return true;
}

static bool cb_put(void *ctx, const char *key, const uint8_t *data, size_t len)
{
    wp_fake *f = ctx;
    if (gone(f, WP_FAKE_CALL_PUT))
        return false;
    if (f->fail_put > 0) {
        f->fail_put--;
        return false;
    }
    wp_fake_put(f, key, data, len);
    return true;
}

static bool cb_take_lock(void *ctx)
{
    wp_fake *f = ctx;
    if (gone(f, WP_FAKE_CALL_TAKE_LOCK))
        return false;
    if (f->locked)
        return false;
    f->locked = true;
    return true;
}

static bool cb_delete_cache(void *ctx)
{
    wp_fake *f = ctx;
    if (gone(f, WP_FAKE_CALL_DELETE_CACHE))
        return false;
    if (f->fail_delete_cache)
        return false;
    if (cache_in_memory(f))
        return true;
    return cache_remove(f, "");
}

void wp_fake_cache_junk(wp_fake *f)
{
    if (cache_in_memory(f))
        return;
    cache_remove(f, "");
    FILE *fp = fopen(f->cache_path, "wb");
    static const char junk[] = "this is not an SQLite database, it is junk bytes\n";
    if (!fp || fwrite(junk, 1, sizeof junk - 1, fp) != sizeof junk - 1) {
        fprintf(stderr, "HARNESS ERROR: cannot write %s\n", f->cache_path);
        exit(2);
    }
    fclose(fp);
}

void wp_fake_cache_delete(wp_fake *f)
{
    if (!cache_in_memory(f))
        cache_remove(f, "");
}

bool wp_fake_cache_exists(const wp_fake *f)
{
    return !cache_in_memory(f) && file_exists(f->cache_path);
}

/* ---- Disk and folders ------------------------------------------------------ */

wp_fake_folder *wp_fake_folder_find(const wp_fake *f, const char *path)
{
    for (size_t i = 0; i < f->folder_count; i++)
        if (strcmp(f->folders[i]->path, path) == 0)
            return f->folders[i];
    return NULL;
}

wp_fake_folder *wp_fake_mkdir(wp_fake *f, const char *path)
{
    wp_fake_folder *d = wp_fake_folder_find(f, path);
    if (d)
        return d;
    size_t cap = f->folder_count;
    f->folders = fake_grow(f->folders, &cap, f->folder_count + 1, sizeof f->folders[0]);
    d = fake_alloc(sizeof *d);
    f->folders[f->folder_count++] = d;
    memset(d, 0, sizeof *d);
    d->path = fake_strdup(path);
    d->available = true;
    return d;
}

wp_fake_file *wp_fake_file_find(const wp_fake_folder *d, const char *name)
{
    for (size_t i = 0; i < d->count; i++)
        if (strcmp(d->files[i]->name, name) == 0)
            return d->files[i];
    return NULL;
}

wp_fake_file *wp_fake_file_at(wp_fake_folder *d, const char *name)
{
    wp_fake_file *file = wp_fake_file_find(d, name);
    if (file)
        return file;
    d->files = fake_grow(d->files, &d->cap, d->count + 1, sizeof d->files[0]);
    /* Keep them sorted by the bytes of the name: list() gives that order. */
    size_t at = 0;
    while (at < d->count && strcmp(d->files[at]->name, name) < 0)
        at++;
    memmove(d->files + at + 1, d->files + at, (d->count - at) * sizeof d->files[0]);
    d->count++;
    file = fake_alloc(sizeof *file);
    d->files[at] = file;
    memset(file, 0, sizeof *file);
    file->name = fake_strdup(name);
    return file;
}

static void file_set(wp_fake_file *file, const uint8_t *data, size_t len)
{
    file->exists = true;
    file->data = fake_grow(file->data, &file->cap, len, 1);
    if (len)
        memcpy(file->data, data, len);
    file->len = len;
}

static void file_write(wp_fake_file *file, const uint8_t *data, size_t len)
{
    if (len == 0)
        return;
    if (!file->has_unflushed) {
        file->has_unflushed = true;
        file->unflushed_from = file->len;
    }
    file->data = fake_grow(file->data, &file->cap, file->len + len, 1);
    memcpy(file->data + file->len, data, len);
    file->len += len;
}

void wp_fake_deliver(wp_fake_folder *d, const char *name, const uint8_t *data, size_t len)
{
    wp_fake_file *file = wp_fake_file_at(d, name);
    file_set(file, data, len);
    file->has_unflushed = false;
    file->has_excused = false;
}

void wp_fake_remove(wp_fake_folder *d, const char *name)
{
    wp_fake_file *file = wp_fake_file_find(d, name);
    if (!file)
        return;
    file->exists = false;
    file->len = 0;
    file->has_unflushed = false;
    file->has_excused = false;
}

void wp_fake_damage(wp_fake_folder *d, const char *name, size_t offset, uint8_t byte)
{
    wp_fake_file *file = wp_fake_file_find(d, name);
    if (!file || !file->exists || offset >= file->len) {
        fprintf(stderr, "HARNESS ERROR: damage of %s at %zu: no such byte\n", name, offset);
        exit(2);
    }
    file->data[offset] = byte;
}

void wp_fake_power_cut(wp_fake_folder *d)
{
    for (size_t i = 0; i < d->count; i++) {
        wp_fake_file *file = d->files[i];
        if (file->exists && file->has_unflushed && file->unflushed_from < file->len)
            file->len = file->unflushed_from;
        file->has_unflushed = false;
        file->has_excused = false;
    }
}

const uint8_t *wp_fake_not_flushed(const wp_fake_folder *d, const char *name, size_t *len)
{
    const wp_fake_file *file = wp_fake_file_find(d, name);
    *len = 0;
    if (!file || !file->has_unflushed)
        return NULL;
    size_t from = file->unflushed_from;
    if (file->has_excused && file->excused > from)
        from = file->excused;
    if (!file->exists || from >= file->len)
        return NULL;
    *len = file->len - from;
    return file->data + from;
}

void wp_fake_clear_faults(wp_fake_folder *d)
{
    d->available = true;
    d->read_only = false;
    d->fail_append = 0;
    d->fail_flush = 0;
    d->has_tear_append = false;
    d->has_die_in_append = false;
    d->die_after_flush = false;
    for (size_t i = 0; i < d->count; i++) {
        d->files[i]->unreadable = false;
        d->files[i]->has_unreadable_from = false;
        d->files[i]->unopenable = false;
    }
}

/* A folder the app can use for a call on `name` (NULL: none), or NULL
   when the call fails: no such folder, unavailable, or the file cannot be
   opened. */
static wp_fake_folder *usable(wp_fake *f, const char *path, const char *name)
{
    wp_fake_folder *d = wp_fake_folder_find(f, path);
    if (!d || !d->available)
        return NULL;
    if (name) {
        const wp_fake_file *file = wp_fake_file_find(d, name);
        if (file && file->unopenable)
            return NULL;
    }
    return d;
}

static bool cb_list(void *ctx, const char *folder, void (*each)(void *arg, const char *name),
                    void *arg)
{
    wp_fake *f = ctx;
    if (gone(f, WP_FAKE_CALL_LIST))
        return false;
    wp_fake_folder *d = usable(f, folder, NULL);
    if (!d)
        return false;
    /* Names first: the callback must not see the folder change under it. */
    size_t n = 0;
    char **names = fake_alloc(d->count * sizeof *names);
    for (size_t i = 0; i < d->count; i++)
        if (d->files[i]->exists)
            names[n++] = fake_strdup(d->files[i]->name);
    for (size_t i = 0; i < n; i++) {
        each(arg, names[i]);
        free(names[i]);
    }
    free(names);
    return true;
}

static bool cb_create(void *ctx, const char *folder)
{
    wp_fake *f = ctx;
    if (gone(f, WP_FAKE_CALL_CREATE))
        return false;
    /* waypoint.h: true when it exists afterwards, also when it existed
       before.  FakeDisk.create is called only for a missing folder, so
       its fault is a failure to create one. */
    if (wp_fake_folder_find(f, folder))
        return true;
    if (f->fail_create)
        return false;
    wp_fake_mkdir(f, folder);
    return true;
}

static bool cb_can_write(void *ctx, const char *folder)
{
    wp_fake *f = ctx;
    if (gone(f, WP_FAKE_CALL_CAN_WRITE))
        return false;
    wp_fake_folder *d = usable(f, folder, NULL);
    return d && !d->read_only;
}

static bool cb_size(void *ctx, const char *folder, const char *name, uint64_t *size)
{
    wp_fake *f = ctx;
    if (gone(f, WP_FAKE_CALL_SIZE))
        return false;
    wp_fake_folder *d = usable(f, folder, name);
    if (!d)
        return false;
    const wp_fake_file *file = wp_fake_file_find(d, name);
    if (!file || !file->exists)
        return false;
    *size = file->len;
    return true;
}

static bool cb_read(void *ctx, const char *folder, const char *name, uint64_t offset, uint8_t *out,
                    size_t len, size_t *got)
{
    wp_fake *f = ctx;
    if (gone(f, WP_FAKE_CALL_READ))
        return false;
    wp_fake_folder *d = usable(f, folder, name);
    if (!d)
        return false;
    const wp_fake_file *file = wp_fake_file_find(d, name);
    if (!file || !file->exists || file->unreadable)
        return false;
    size_t n = 0;
    if (offset < file->len) {
        size_t left = file->len - (size_t)offset;
        n = len < left ? len : left;
    }
    /* unreadable_from: a read that would return a byte at or after it
       fails (FakeFolder asks for exactly the bytes it returns). */
    if (file->has_unreadable_from && n > 0 && offset + n > file->unreadable_from)
        return false;
    if (n)
        memcpy(out, file->data + offset, n);
    *got = n;
    return true;
}

static bool cb_append(void *ctx, const char *folder, const char *name, const uint8_t *data,
                      size_t len)
{
    wp_fake *f = ctx;
    if (gone(f, WP_FAKE_CALL_APPEND))
        return false;
    wp_fake_folder *d = usable(f, folder, name);
    if (!d || d->read_only)
        return false;
    /* FakeFolder.create, then FakeFolder.append. */
    wp_fake_file *file = wp_fake_file_at(d, name);
    if (!file->exists)
        file_set(file, NULL, 0);
    if (len == 0)
        return true;
    if (d->fail_append > 0) {
        d->fail_append--;
        return false;
    }
    if (d->has_tear_append) {
        d->has_tear_append = false;
        file_write(file, data, d->tear_append < len ? d->tear_append : len);
        file->has_excused = true;
        file->excused = file->len;
        return false;
    }
    if (d->has_die_in_append) {
        d->has_die_in_append = false;
        long k = d->die_in_append;
        size_t n;
        if (k >= 0)
            n = (size_t)k < len ? (size_t)k : len;
        else
            n = (size_t)(-k) < len ? len - (size_t)(-k) : 0;
        file_write(file, data, n);
        file->has_excused = true;
        file->excused = file->len;
        wp_fake_die(f);
        return false;
    }
    file_write(file, data, len);
    return true;
}

static bool cb_flush(void *ctx, const char *folder, const char *name)
{
    wp_fake *f = ctx;
    if (gone(f, WP_FAKE_CALL_FLUSH))
        return false;
    wp_fake_folder *d = usable(f, folder, name);
    if (!d)
        return false;
    wp_fake_file *file = wp_fake_file_find(d, name);
    if (!file || !file->exists)
        return false;
    if (d->fail_flush > 0) {
        d->fail_flush--;
        file->has_excused = true;
        file->excused = file->len;
        return false;
    }
    file->has_flushed = true;
    file->flushed = file->len;
    file->has_unflushed = false;
    file->has_excused = false;
    if (d->die_after_flush) {
        d->die_after_flush = false;
        wp_fake_die(f);
        return false; /* the app never sees this call return */
    }
    return true;
}

/* ---- The device ------------------------------------------------------------ */

void wp_fake_init(wp_fake *f, const char *cache_path, uint64_t seed)
{
    memset(f, 0, sizeof *f);
    f->now_ms = INT64_C(1800000000000);
    f->seed_state = seed;
    f->default_folder = fake_strdup("/private/logs");
    f->cache_path = fake_strdup(cache_path);
    f->die_at_call = -1;
    if (!cache_in_memory(f)) {
        cache_remove(f, "");
        cache_remove(f, ".died");
        char *mark = fake_path(f->cache_path, ".died-mark", "");
        remove(mark);
        free(mark);
    }

    wp_host *h = &f->host;
    h->clock.ctx = f;
    h->clock.now_ms = cb_now_ms;
    h->clock.local_date = cb_local_date;
    h->clock.today_start_ms = cb_today_start_ms;
    h->random.ctx = f;
    h->random.bytes = cb_bytes;
    h->folder.ctx = f;
    h->folder.list = cb_list;
    h->folder.create = cb_create;
    h->folder.can_write = cb_can_write;
    h->folder.size = cb_size;
    h->folder.read = cb_read;
    h->folder.append = cb_append;
    h->folder.flush = cb_flush;
    h->private_storage.ctx = f;
    h->private_storage.get = cb_get;
    h->private_storage.put = cb_put;
    h->private_storage.take_lock = cb_take_lock;
    h->private_storage.delete_cache = cb_delete_cache;
    h->private_storage.default_folder = f->default_folder;
    h->private_storage.cache_path = f->cache_path;
}

const wp_host *wp_fake_host(wp_fake *f)
{
    return &f->host;
}

void wp_fake_free(wp_fake *f)
{
    for (size_t i = 0; i < f->forced_count; i++)
        free(f->forced[i].data);
    free(f->forced);
    for (size_t i = 0; i < f->value_count; i++) {
        free(f->values[i].key);
        free(f->values[i].data);
    }
    free(f->values);
    for (size_t i = 0; i < f->folder_count; i++) {
        wp_fake_folder *d = f->folders[i];
        for (size_t k = 0; k < d->count; k++) {
            free(d->files[k]->name);
            free(d->files[k]->data);
            free(d->files[k]);
        }
        free(d->files);
        free(d->path);
        free(d);
    }
    free(f->folders);
    free(f->default_folder);
    free(f->cache_path);
    memset(f, 0, sizeof *f);
}
