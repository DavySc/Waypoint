/*
 * The perf bench (docs/PERF.md): the core on the large folder of gen.py,
 * through the public API only, on real files (a POSIX host below), timed.
 *
 *   bench GEN_DIR WORK_DIR [--runs N] [--out FILE.json]
 *
 * GEN_DIR is what gen.py wrote (folder/, extra.log, folder.json).  WORK_DIR
 * is emptied and used for the copies the bench changes: the folder, the
 * cache.  The passes, each run N times (STYLE.md PERF-3: median and range):
 *
 *   cold        an empty cache: wp_open (repair + the read pass that builds the
 *               cache from every line), then the first screen
 *   warm        a built cache, nothing new: wp_open + the first screen
 *   edit        a tick (or untick) of a card of today + the screen after it
 *   new100      100 new lines of another device: wp_folder_changed + screen
 *   days14      wp_set_day_count(14) + the screen (from 1 day)
 *   next14      wp_show_next_day with 14 days shown + the screen
 *   todo        wp_show_view(To-do) + the screen
 *
 * Each pass runs in a child process of its own, so `rss_kb` (peak resident
 * memory, getrusage) is that pass's.  `io_ms` is the part of the time spent
 * inside the host's folder calls (reads, appends, fsync), so the core's own
 * share is ms - io_ms.  The clock is fixed at folder.json's "now" (and moves
 * 1 ms per call), so every run sees the same day.
 *
 * Exit status 0 when every pass ran; the budgets are judged by budget.py.
 */
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "waypoint.h"

#define MAX_RUNS 64

static void die(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "bench: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    exit(2);
}

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e3 + (double)ts.tv_nsec / 1e6;
}

/* ---- The host: real files, private storage in memory -------------------- */

typedef struct host {
    int64_t now;       /* the fixed clock */
    char install[17];
    char folder[1024];
    char default_folder[1024];
    char cache[1024];
    char snooze[256];
    size_t snooze_len;
    double io_ms; /* time inside folder calls */
} host;

static char *path_of(char *buf, size_t cap, const char *folder, const char *name)
{
    int n = snprintf(buf, cap, "%s/%s", folder, name);
    if (n < 0 || (size_t)n >= cap)
        die("path too long");
    return buf;
}

static int64_t clock_now(void *ctx)
{
    host *h = ctx;
    return h->now++;
}

static void clock_date(void *ctx, int *y, int *m, int *d)
{
    host *h = ctx;
    time_t t = (time_t)(h->now / 1000);
    struct tm tm;
    gmtime_r(&t, &tm);
    *y = tm.tm_year + 1900;
    *m = tm.tm_mon + 1;
    *d = tm.tm_mday;
}

static int64_t clock_today(void *ctx)
{
    host *h = ctx;
    return h->now - h->now % 86400000;
}

static void random_bytes(void *ctx, uint8_t *out, size_t len)
{
    (void)ctx;
    static uint64_t x = 0x9e3779b97f4a7c15u;
    for (size_t i = 0; i < len; i++) {
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        out[i] = (uint8_t)x;
    }
}

static bool f_list(void *ctx, const char *folder, void (*each)(void *, const char *), void *arg)
{
    host *h = ctx;
    double t = now_ms();
    DIR *d = opendir(folder);
    if (!d)
        return false;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        char p[2048];
        struct stat st;
        if (stat(path_of(p, sizeof p, folder, e->d_name), &st) == 0 && S_ISREG(st.st_mode))
            each(arg, e->d_name);
    }
    closedir(d);
    h->io_ms += now_ms() - t;
    return true;
}

static bool f_create(void *ctx, const char *folder)
{
    (void)ctx;
    return mkdir(folder, 0777) == 0 || errno == EEXIST;
}

static bool f_can_write(void *ctx, const char *folder)
{
    (void)ctx;
    return access(folder, W_OK) == 0;
}

static bool f_size(void *ctx, const char *folder, const char *name, uint64_t *size)
{
    host *h = ctx;
    double t = now_ms();
    char p[2048];
    struct stat st;
    bool ok = stat(path_of(p, sizeof p, folder, name), &st) == 0;
    if (ok)
        *size = (uint64_t)st.st_size;
    h->io_ms += now_ms() - t;
    return ok;
}

static bool f_read(void *ctx, const char *folder, const char *name, uint64_t offset, uint8_t *out,
                   size_t len, size_t *got)
{
    host *h = ctx;
    double t = now_ms();
    char p[2048];
    int fd = open(path_of(p, sizeof p, folder, name), O_RDONLY);
    bool ok = fd >= 0;
    size_t n = 0;
    while (ok && n < len) {
        ssize_t r = pread(fd, out + n, len - n, (off_t)(offset + n));
        if (r < 0)
            ok = false;
        else if (r == 0)
            break;
        else
            n += (size_t)r;
    }
    if (fd >= 0)
        close(fd);
    *got = n;
    h->io_ms += now_ms() - t;
    return ok;
}

static bool f_append(void *ctx, const char *folder, const char *name, const uint8_t *data,
                     size_t len)
{
    host *h = ctx;
    double t = now_ms();
    char p[2048];
    int fd = open(path_of(p, sizeof p, folder, name), O_WRONLY | O_APPEND | O_CREAT, 0666);
    bool ok = fd >= 0 && (len == 0 || write(fd, data, len) == (ssize_t)len);
    if (fd >= 0)
        close(fd);
    h->io_ms += now_ms() - t;
    return ok;
}

static bool f_flush(void *ctx, const char *folder, const char *name)
{
    host *h = ctx;
    double t = now_ms();
    char p[2048];
    int fd = open(path_of(p, sizeof p, folder, name), O_WRONLY);
    bool ok = fd >= 0 && fsync(fd) == 0;
    if (fd >= 0)
        close(fd);
    h->io_ms += now_ms() - t;
    return ok;
}

static bool p_get(void *ctx, const char *key, uint8_t *out, size_t cap, size_t *len)
{
    host *h = ctx;
    const char *v = "";
    size_t n = 0;
    if (strcmp(key, WP_KEY_INSTALL_ID) == 0)
        v = h->install, n = 16;
    else if (strcmp(key, WP_KEY_FOLDER) == 0)
        v = h->folder, n = strlen(h->folder);
    else if (strcmp(key, WP_KEY_SNOOZE) == 0)
        v = h->snooze, n = h->snooze_len;
    *len = n;
    if (n > cap)
        return false;
    memcpy(out, v, n);
    return true;
}

static bool p_put(void *ctx, const char *key, const uint8_t *data, size_t len)
{
    host *h = ctx;
    if (strcmp(key, WP_KEY_INSTALL_ID) == 0 && len == 16)
        memcpy(h->install, data, 16);
    else if (strcmp(key, WP_KEY_FOLDER) == 0 && len < sizeof h->folder)
        memcpy(h->folder, data, len), h->folder[len] = 0;
    else if (strcmp(key, WP_KEY_SNOOZE) == 0 && len < sizeof h->snooze)
        memcpy(h->snooze, data, len), h->snooze_len = len;
    else
        return false;
    return true;
}

static bool p_lock(void *ctx)
{
    (void)ctx;
    return true;
}

static void unlink_cache(const char *cache)
{
    static const char *const side[] = {"", "-wal", "-shm", "-journal"};
    for (size_t i = 0; i < 4; i++) {
        char p[2048];
        snprintf(p, sizeof p, "%s%s", cache, side[i]);
        unlink(p);
    }
}

static bool p_delete_cache(void *ctx)
{
    host *h = ctx;
    unlink_cache(h->cache);
    return access(h->cache, F_OK) != 0;
}

static wp_host make_host(host *h)
{
    wp_host w;
    memset(&w, 0, sizeof w);
    w.clock = (wp_clock){h, clock_now, clock_date, clock_today};
    w.random = (wp_random){h, random_bytes};
    w.folder = (wp_folder){h, f_list, f_create, f_can_write, f_size, f_read, f_append, f_flush};
    w.private_storage = (wp_private){h, p_get, p_put, p_lock, p_delete_cache, h->default_folder,
                                     h->cache};
    return w;
}

/* ---- Files -------------------------------------------------------------- */

static void copy_file(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb");
    if (!in)
        die("cannot read %s", from);
    FILE *out = fopen(to, "wb");
    if (!out)
        die("cannot write %s", to);
    char buf[1 << 16];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0)
        if (fwrite(buf, 1, n, out) != n)
            die("cannot write %s", to);
    fclose(in);
    if (fclose(out) != 0)
        die("cannot write %s", to);
}

static void append_file(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb");
    FILE *out = fopen(to, "ab");
    if (!in || !out)
        die("cannot append %s to %s", from, to);
    char buf[1 << 16];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0)
        if (fwrite(buf, 1, n, out) != n)
            die("cannot append to %s", to);
    fclose(in);
    if (fclose(out) != 0)
        die("cannot append to %s", to);
}

static void copy_folder(const char *from, const char *to)
{
    mkdir(to, 0777);
    DIR *d = opendir(to);
    struct dirent *e;
    char a[2048], b[2048];
    while (d && (e = readdir(d)) != NULL)
        if (e->d_name[0] != '.')
            unlink(path_of(a, sizeof a, to, e->d_name));
    if (d)
        closedir(d);
    d = opendir(from);
    if (!d)
        die("cannot list %s", from);
    while ((e = readdir(d)) != NULL)
        if (e->d_name[0] != '.')
            copy_file(path_of(a, sizeof a, from, e->d_name), path_of(b, sizeof b, to, e->d_name));
    closedir(d);
}

static void copy_cache(const char *from, const char *to)
{
    static const char *const side[] = {"", "-wal", "-shm"};
    unlink_cache(to);
    for (size_t i = 0; i < 3; i++) {
        char a[2048], b[2048];
        snprintf(a, sizeof a, "%s%s", from, side[i]);
        snprintf(b, sizeof b, "%s%s", to, side[i]);
        if (access(a, F_OK) == 0)
            copy_file(a, b);
    }
}

static char *read_all(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        die("cannot read %s", path);
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *s = malloc((size_t)n + 1);
    if (!s || fread(s, 1, (size_t)n, f) != (size_t)n)
        die("cannot read %s", path);
    s[n] = 0;
    fclose(f);
    return s;
}

/* A string or integer member of folder.json (flat, written by gen.py). */
static const char *json_member(const char *json, const char *name)
{
    char key[64];
    snprintf(key, sizeof key, "\"%s\":", name);
    const char *p = strstr(json, key);
    if (!p)
        die("folder.json has no %s", name);
    p += strlen(key);
    while (*p == ' ')
        p++;
    return p;
}

/* ---- Passes ------------------------------------------------------------- */

typedef struct setup {
    const char *gen;  /* GEN_DIR */
    const char *work; /* WORK_DIR */
    char folder[1024];
    char cache[1024];
    char warm_cache[1024]; /* a built cache, copied before passes that change it */
    char extra[1024];
    char other_log[1024]; /* the log the 100 lines go to */
    char other_log_saved[1024];
    char install[17];
    int64_t now;
} setup;

typedef struct sample {
    double ms;
    double io_ms;
} sample;

static void init_host(host *h, const setup *s)
{
    memset(h, 0, sizeof *h);
    h->now = s->now;
    memcpy(h->install, s->install, 17);
    snprintf(h->folder, sizeof h->folder, "%s", s->folder);
    snprintf(h->default_folder, sizeof h->default_folder, "%s/logs", s->work);
    snprintf(h->cache, sizeof h->cache, "%s", s->cache);
}

static wp_core *open_core(host *h)
{
    wp_host w = make_host(h);
    wp_core *core = NULL;
    wp_status st = wp_open(&w, &core);
    if (st != WP_OK || !core)
        die("wp_open gave status %d", (int)st);
    return core;
}

static const wp_screen *screen(wp_core *core)
{
    const wp_screen *sc = wp_screen_now(core);
    if (!sc)
        die("wp_screen_now gave NULL");
    return sc;
}

static void check(wp_status st, const char *what)
{
    if (st != WP_OK)
        die("%s gave status %d", what, (int)st);
}

/* A card of today that the bench ticks and unticks: the first card of the
   first part that has one. */
static wp_id card_of_today(const wp_screen *sc)
{
    for (size_t p = 0; p < WP_PART_COUNT; p++)
        if (sc->day_count > 0 && sc->days[0].parts[p].card_count > 0)
            return sc->days[0].parts[p].cards[0].task;
    die("today shows no card: the folder has no task on today");
    return (wp_id){{0}};
}

static bool ticked(const wp_screen *sc, wp_id task)
{
    for (size_t p = 0; p < WP_PART_COUNT; p++)
        for (size_t i = 0; i < sc->days[0].parts[p].card_count; i++)
            if (strcmp(sc->days[0].parts[p].cards[i].task.text, task.text) == 0)
                return sc->days[0].parts[p].cards[i].ticked;
    die("the card left today");
    return false;
}

static size_t cards_shown(const wp_screen *sc)
{
    size_t n = 0;
    for (size_t d = 0; d < sc->day_count; d++)
        for (size_t p = 0; p < WP_PART_COUNT; p++)
            n += sc->days[d].parts[p].card_count;
    for (size_t g = 0; g < sc->group_count; g++)
        n += sc->groups[g].card_count;
    return n;
}

/* Runs one pass `runs` times; fills samples. */
static void run_pass(const char *name, const setup *s, int runs, sample *out)
{
    host h;
    if (strcmp(name, "cold") == 0) {
        for (int r = 0; r < runs; r++) {
            init_host(&h, s);
            unlink_cache(s->cache);
            double t = now_ms();
            wp_core *core = open_core(&h);
            screen(core);
            out[r] = (sample){now_ms() - t, h.io_ms};
            wp_close(core);
        }
        return;
    }
    if (strcmp(name, "warm") == 0) {
        for (int r = 0; r < runs; r++) {
            init_host(&h, s);
            copy_cache(s->warm_cache, s->cache);
            double t = now_ms();
            wp_core *core = open_core(&h);
            screen(core);
            out[r] = (sample){now_ms() - t, h.io_ms};
            wp_close(core);
        }
        return;
    }
    if (strcmp(name, "new100") == 0) {
        for (int r = 0; r < runs; r++) {
            init_host(&h, s);
            copy_cache(s->warm_cache, s->cache);
            copy_file(s->other_log_saved, s->other_log);
            wp_core *core = open_core(&h);
            screen(core);
            append_file(s->extra, s->other_log);
            h.io_ms = 0;
            double t = now_ms();
            check(wp_folder_changed(core), "wp_folder_changed");
            screen(core);
            out[r] = (sample){now_ms() - t, h.io_ms};
            wp_close(core);
        }
        copy_file(s->other_log_saved, s->other_log);
        return;
    }
    /* The passes on one open core. */
    init_host(&h, s);
    copy_cache(s->warm_cache, s->cache);
    wp_core *core = open_core(&h);
    const wp_screen *sc = screen(core);
    if (strcmp(name, "edit") == 0) {
        wp_id task = card_of_today(sc);
        for (int r = 0; r < runs; r++) {
            bool was = ticked(sc, task);
            h.io_ms = 0;
            double t = now_ms();
            check(was ? wp_untick(core, task) : wp_tick(core, task), "wp_tick");
            sc = screen(core);
            out[r] = (sample){now_ms() - t, h.io_ms};
            if (ticked(sc, task) == was)
                die("the tick did not change the card");
        }
    } else if (strcmp(name, "days14") == 0) {
        for (int r = 0; r < runs; r++) {
            check(wp_set_day_count(core, 1), "wp_set_day_count");
            screen(core);
            h.io_ms = 0;
            double t = now_ms();
            check(wp_set_day_count(core, 14), "wp_set_day_count");
            sc = screen(core);
            out[r] = (sample){now_ms() - t, h.io_ms};
            if (sc->day_count != 14)
                die("14 days asked, %zu shown", sc->day_count);
        }
    } else if (strcmp(name, "next14") == 0) {
        check(wp_set_day_count(core, 14), "wp_set_day_count");
        screen(core);
        for (int r = 0; r < runs; r++) {
            h.io_ms = 0;
            double t = now_ms();
            check(r % 2 ? wp_show_previous_day(core) : wp_show_next_day(core), "wp_show_next_day");
            screen(core);
            out[r] = (sample){now_ms() - t, h.io_ms};
        }
    } else if (strcmp(name, "todo") == 0) {
        for (int r = 0; r < runs; r++) {
            check(wp_show_view(core, WP_VIEW_DAY), "wp_show_view");
            screen(core);
            h.io_ms = 0;
            double t = now_ms();
            check(wp_show_view(core, WP_VIEW_TODO), "wp_show_view");
            screen(core);
            out[r] = (sample){now_ms() - t, h.io_ms};
        }
    } else {
        die("no pass %s", name);
    }
    wp_close(core);
}

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static double median(double *v, int n)
{
    qsort(v, (size_t)n, sizeof *v, cmp_double);
    return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}

/* The pass in a child process; its samples and peak memory come back
   through a pipe. */
static void pass(FILE *json, bool *first, const char *name, const setup *s, int runs)
{
    int fds[2];
    if (pipe(fds) != 0)
        die("pipe");
    fflush(NULL);
    pid_t pid = fork();
    if (pid < 0)
        die("fork");
    if (pid == 0) {
        close(fds[0]);
        sample out[MAX_RUNS];
        run_pass(name, s, runs, out);
        struct rusage ru;
        getrusage(RUSAGE_SELF, &ru);
        long rss = ru.ru_maxrss;
        if (write(fds[1], out, sizeof out[0] * (size_t)runs) < 0 ||
            write(fds[1], &rss, sizeof rss) < 0)
            _exit(2);
        _exit(0);
    }
    close(fds[1]);
    sample out[MAX_RUNS];
    long rss = 0;
    size_t want = sizeof out[0] * (size_t)runs, got = 0;
    while (got < want) {
        ssize_t r = read(fds[0], (char *)out + got, want - got);
        if (r <= 0)
            break;
        got += (size_t)r;
    }
    if (got == want && read(fds[0], &rss, sizeof rss) != (ssize_t)sizeof rss)
        got = 0;
    close(fds[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    if (got != want || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
        die("pass %s failed", name);
    double ms[MAX_RUNS], io[MAX_RUNS], lo = 1e300, hi = 0;
    for (int r = 0; r < runs; r++) {
        ms[r] = out[r].ms;
        io[r] = out[r].io_ms;
        lo = ms[r] < lo ? ms[r] : lo;
        hi = ms[r] > hi ? ms[r] : hi;
    }
    fprintf(json, "%s\n  \"%s\": {\"runs\": %d, \"ms\": [", *first ? "" : ",", name, runs);
    for (int r = 0; r < runs; r++)
        fprintf(json, "%s%.3f", r ? ", " : "", out[r].ms);
    double med = median(ms, runs), med_io = median(io, runs);
    fprintf(json, "], \"median_ms\": %.3f, \"min_ms\": %.3f, \"max_ms\": %.3f, "
                  "\"median_io_ms\": %.3f, \"rss_kb\": %ld}",
            med, lo, hi, med_io, rss);
    *first = false;
    fprintf(stderr, "%-7s median %9.2f ms (%.2f..%.2f, io %.2f)  rss %ld kB\n", name, med, lo,
            hi, med_io, rss);
}

int main(int argc, char **argv)
{
    if (argc < 3)
        die("usage: bench GEN_DIR WORK_DIR [--runs N] [--cold-runs N] [--out FILE] [--only PASS]");
    setup s;
    memset(&s, 0, sizeof s);
    s.gen = argv[1];
    s.work = argv[2];
    int runs = 7, cold_runs = 3;
    const char *out_path = NULL, *only = NULL;
    bool reuse = false; /* --reuse 1: keep WORK_DIR's folder and built cache (profiling) */
    for (int i = 3; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--runs") == 0)
            runs = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "--cold-runs") == 0)
            cold_runs = atoi(argv[i + 1]);
        else if (strcmp(argv[i], "--out") == 0)
            out_path = argv[i + 1];
        else if (strcmp(argv[i], "--only") == 0)
            only = argv[i + 1];
        else if (strcmp(argv[i], "--reuse") == 0)
            reuse = atoi(argv[i + 1]) != 0;
        else
            die("unknown option %s", argv[i]);
    }
    if (runs < 1 || runs > MAX_RUNS || cold_runs < 1 || cold_runs > MAX_RUNS)
        die("runs must be 1..%d", MAX_RUNS);

    char p[2048];
    char *meta = read_all(path_of(p, sizeof p, s.gen, "folder.json"));
    const char *v = json_member(meta, "install");
    if (*v != '"' || strlen(v) < 18)
        die("folder.json: bad install");
    memcpy(s.install, v + 1, 16);
    s.now = strtoll(json_member(meta, "now_ms"), NULL, 10);
    free(meta);

    mkdir(s.work, 0777);
    snprintf(s.folder, sizeof s.folder, "%s/folder", s.work);
    snprintf(s.cache, sizeof s.cache, "%s/cache.db", s.work);
    snprintf(s.warm_cache, sizeof s.warm_cache, "%s/warm.db", s.work);
    snprintf(s.extra, sizeof s.extra, "%s/extra.log", s.gen);
    snprintf(s.other_log_saved, sizeof s.other_log_saved, "%s/other.log", s.work);
    /* The 100 lines are device B's: the second device of gen.py. */
    snprintf(s.other_log, sizeof s.other_log, "%s/b2c3d4e5f6071829.log", s.folder);
    if (reuse && access(s.warm_cache, F_OK) != 0)
        reuse = false;
    if (!reuse) {
        copy_folder(path_of(p, sizeof p, s.gen, "folder"), s.folder);
        copy_file(s.other_log, s.other_log_saved);
    }

    /* The built cache every later pass starts from (untimed). */
    if (!reuse) {
        host h;
        init_host(&h, &s);
        unlink_cache(s.cache);
        double t = now_ms();
        wp_core *core = open_core(&h);
        const wp_screen *sc = screen(core);
        fprintf(stderr, "built the cache in %.0f ms; today shows %zu cards (with To-do)\n",
                now_ms() - t, cards_shown(sc));
        wp_close(core);
        copy_cache(s.cache, s.warm_cache);
    }

    FILE *json = out_path ? fopen(out_path, "w") : stdout;
    if (!json)
        die("cannot write %s", out_path);
    fprintf(json, "{");
    bool first = true;
    static const char *const passes[] = {"warm", "edit", "days14", "next14", "todo", "new100", "cold"};
    for (size_t i = 0; i < sizeof passes / sizeof passes[0]; i++)
        if (!only || strcmp(only, passes[i]) == 0)
            pass(json, &first, passes[i], &s, strcmp(passes[i], "cold") == 0 ? cold_runs : runs);
    fprintf(json, "\n}\n");
    if (json != stdout)
        fclose(json);
    return 0;
}
