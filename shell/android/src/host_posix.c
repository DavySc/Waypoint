#include "host_posix.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

struct wpa_host {
    char dir[PATH_MAX];
    char default_folder[PATH_MAX];
    char cache_path[PATH_MAX];
    int lock; /* -1: not taken */
    /* The folder last listed whole: the core lists only the shared folder
       (1.8) and, in 3.10, the new one, so after a list it is the folder
       to watch.  "" before the first list. */
    char last_listed[PATH_MAX];
};

/* `a` + "/" + `b` into `out`; false when it does not fit. */
static bool join(char *out, size_t cap, const char *a, const char *b)
{
    size_t n = strlen(a);
    const char *slash = n > 0 && a[n - 1] == '/' ? "" : "/";
    int w = snprintf(out, cap, "%s%s%s", a, slash, b);
    return w >= 0 && (size_t)w < cap;
}

/* ---- Clock and random ----------------------------------------------------- */

static int64_t now_ms(void *ctx)
{
    (void)ctx;
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        return 0; /* the core replaces out-of-range readings (0.1) */
    }
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void local_date(void *ctx, int *year, int *month, int *day)
{
    (void)ctx;
    time_t t = time(NULL);
    struct tm tm;
    if (localtime_r(&t, &tm) == NULL) {
        *year = 1970;
        *month = 1;
        *day = 1;
        return;
    }
    *year = tm.tm_year + 1900;
    *month = tm.tm_mon + 1;
    *day = tm.tm_mday;
}

/* The start of today (0.1): local midnight of today (mktime picks the
   first moment of the date when a clock change skips midnight). */
static int64_t today_start_ms(void *ctx)
{
    (void)ctx;
    time_t t = time(NULL);
    struct tm tm;
    if (localtime_r(&t, &tm) == NULL) {
        return 0; /* the core replaces out-of-range readings (0.1) */
    }
    tm.tm_hour = 0;
    tm.tm_min = 0;
    tm.tm_sec = 0;
    tm.tm_isdst = -1;
    time_t start = mktime(&tm);
    if (start == (time_t)-1) {
        return 0;
    }
    return (int64_t)start * 1000;
}

int64_t wpa_host_ms_to_next_date(void *ctx)
{
    (void)ctx;
    struct timespec ts;
    struct tm tm;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0 || localtime_r(&ts.tv_sec, &tm) == NULL) {
        return 60000; /* look again in a minute */
    }
    int64_t into =
        ((int64_t)tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec) * 1000 + ts.tv_nsec / 1000000;
    /* A day of 23 or 25 hours is off by an hour here; harmless, since the
       core thread compares the date itself whenever it wakes, and the
       system's date-change broadcast wakes it too. */
    int64_t left = 86400000 - into;
    return left > 0 ? left : 0;
}

static void random_bytes(void *ctx, uint8_t *out, size_t len)
{
    (void)ctx;
    /* bionic has always had it, glibc since 2.36: the kernel's generator. */
    arc4random_buf(out, len);
}

/* ---- Folder (1.1) ---------------------------------------------------------- */

static bool folder_list(void *ctx, const char *folder, void (*each)(void *arg, const char *name),
                        void *arg)
{
    wpa_host *h = ctx;
    DIR *d = opendir(folder);
    if (d == NULL) {
        return false;
    }
    char path[PATH_MAX];
    bool ok = true;
    for (;;) {
        errno = 0;
        struct dirent *e = readdir(d);
        if (e == NULL) {
            ok = errno == 0;
            break;
        }
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
            continue;
        }
        /* Files only (1.1); d_type is not filled on every file system. */
        struct stat st;
        if (!join(path, sizeof path, folder, e->d_name) || stat(path, &st) != 0 ||
            !S_ISREG(st.st_mode)) {
            continue;
        }
        each(arg, e->d_name);
    }
    closedir(d);
    size_t n = strlen(folder);
    if (ok && n < sizeof h->last_listed) {
        memcpy(h->last_listed, folder, n + 1);
    }
    return ok;
}

const char *wpa_host_watch_folder(void *ctx)
{
    const wpa_host *h = ctx;
    return h->last_listed[0] != '\0' ? h->last_listed : NULL;
}

bool wpa_host_write_file(void *ctx, const char *where, const char *data, size_t len)
{
    (void)ctx;
    char tmp[PATH_MAX];
    if (snprintf(tmp, sizeof tmp, "%s.new", where) >= (int)sizeof tmp) {
        return false;
    }
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) {
        return false;
    }
    bool ok = true;
    size_t at = 0;
    while (ok && at < len) {
        ssize_t w = write(fd, data + at, len - at);
        if (w < 0 && errno == EINTR) {
            continue;
        }
        ok = w > 0;
        at += ok ? (size_t)w : 0;
    }
    ok = ok && fsync(fd) == 0;
    close(fd);
    ok = ok && rename(tmp, where) == 0;
    if (!ok) {
        unlink(tmp);
    }
    return ok;
}

static bool folder_create(void *ctx, const char *folder)
{
    (void)ctx;
    /* Parents too, like the Windows shell's SHCreateDirectoryExW. */
    char p[PATH_MAX];
    size_t n = strlen(folder);
    if (n == 0 || n >= sizeof p) {
        return false;
    }
    memcpy(p, folder, n + 1);
    for (size_t i = 1; i <= n; i++) {
        if (p[i] == '/' || p[i] == '\0') {
            char c = p[i];
            p[i] = '\0';
            if (mkdir(p, 0770) != 0 && errno != EEXIST) {
                return false;
            }
            p[i] = c;
        }
    }
    struct stat st;
    return stat(folder, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool folder_can_write(void *ctx, const char *folder)
{
    (void)ctx;
    char p[PATH_MAX];
    if (!join(p, sizeof p, folder, ".waypoint-write-test")) {
        return false;
    }
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0660);
    if (fd < 0) {
        return false;
    }
    bool ok = write(fd, "x", 1) == 1;
    close(fd);
    unlink(p);
    return ok;
}

static bool folder_size(void *ctx, const char *folder, const char *name, uint64_t *size)
{
    (void)ctx;
    char p[PATH_MAX];
    struct stat st;
    if (!join(p, sizeof p, folder, name) || stat(p, &st) != 0) {
        return false;
    }
    *size = (uint64_t)st.st_size;
    return true;
}

static bool folder_read(void *ctx, const char *folder, const char *name, uint64_t offset,
                        uint8_t *out, size_t len, size_t *got)
{
    (void)ctx;
    char p[PATH_MAX];
    *got = 0;
    if (!join(p, sizeof p, folder, name) || offset > (uint64_t)INT64_MAX) {
        return false;
    }
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    bool ok = true;
    while (*got < len) {
        ssize_t r = pread(fd, out + *got, len - *got, (off_t)(offset + *got));
        if (r < 0) {
            if (errno == EINTR) {
                continue;
            }
            ok = false;
            break;
        }
        if (r == 0) {
            break; /* the end of the file */
        }
        *got += (size_t)r;
    }
    close(fd);
    return ok;
}

static bool folder_append(void *ctx, const char *folder, const char *name, const uint8_t *data,
                          size_t len)
{
    (void)ctx;
    char p[PATH_MAX];
    if (!join(p, sizeof p, folder, name)) {
        return false;
    }
    int fd = open(p, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0660);
    if (fd < 0) {
        return false;
    }
    bool ok = true;
    if (len > 0) {
        /* One write call (waypoint.h): a line is never written in pieces. */
        ssize_t w;
        do {
            w = write(fd, data, len);
        } while (w < 0 && errno == EINTR);
        ok = w >= 0 && (size_t)w == len;
    }
    close(fd);
    return ok;
}

static bool folder_flush(void *ctx, const char *folder, const char *name)
{
    (void)ctx;
    char p[PATH_MAX];
    if (!join(p, sizeof p, folder, name)) {
        return false;
    }
    int fd = open(p, O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    bool ok = fsync(fd) == 0;
    close(fd);
    return ok;
}

/* ---- App-private storage (1.2) --------------------------------------------- */

/* Keys are the short ASCII names of waypoint.h; anything with a slash or a
   leading dot is refused, so a key is always a file in `dir`. */
static bool key_path(const wpa_host *h, const char *key, char *out, size_t cap)
{
    if (key[0] == '\0' || key[0] == '.' || strchr(key, '/') != NULL) {
        return false;
    }
    return join(out, cap, h->dir, key);
}

static bool private_get(void *ctx, const char *key, uint8_t *out, size_t cap, size_t *len)
{
    const wpa_host *h = ctx;
    char p[PATH_MAX];
    if (!key_path(h, key, p, sizeof p)) {
        return false;
    }
    int fd = open(p, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        if (errno == ENOENT) {
            *len = 0; /* never put */
            return true;
        }
        return false;
    }
    struct stat st;
    bool ok = fstat(fd, &st) == 0;
    size_t size = ok ? (size_t)st.st_size : 0;
    *len = size;
    if (ok && size <= cap) {
        size_t at = 0;
        while (ok && at < size) {
            ssize_t r = read(fd, out + at, size - at);
            if (r < 0 && errno == EINTR) {
                continue;
            }
            ok = r > 0;
            at += ok ? (size_t)r : 0;
        }
    } else if (ok) {
        ok = false; /* does not fit: *len says what it needs */
    }
    close(fd);
    return ok;
}

static bool private_put(void *ctx, const char *key, const uint8_t *data, size_t len)
{
    const wpa_host *h = ctx;
    char p[PATH_MAX], tmp[PATH_MAX];
    if (!key_path(h, key, p, sizeof p) ||
        snprintf(tmp, sizeof tmp, "%s.new", p) >= (int)sizeof tmp) {
        return false;
    }
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) {
        return false;
    }
    bool ok = true;
    size_t at = 0;
    while (ok && at < len) {
        ssize_t w = write(fd, data + at, len - at);
        if (w < 0 && errno == EINTR) {
            continue;
        }
        ok = w > 0;
        at += ok ? (size_t)w : 0;
    }
    ok = ok && fsync(fd) == 0;
    close(fd);
    /* The rename replaces the old value whole, or not at all. */
    ok = ok && rename(tmp, p) == 0;
    if (!ok) {
        unlink(tmp);
    }
    return ok;
}

static bool private_take_lock(void *ctx)
{
    wpa_host *h = ctx;
    if (h->lock >= 0) {
        return true;
    }
    char p[PATH_MAX];
    if (!join(p, sizeof p, h->dir, "lock")) {
        return false;
    }
    int fd = open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) {
        return false;
    }
    /* The kernel releases it when the process ends, however it ends. */
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        close(fd);
        return false;
    }
    h->lock = fd;
    return true;
}

static bool private_delete_cache(void *ctx)
{
    const wpa_host *h = ctx;
    static const char *const SIDE[] = {"", "-wal", "-shm", "-journal"};
    bool ok = true;
    for (size_t i = 0; i < sizeof SIDE / sizeof SIDE[0]; i++) {
        char p[PATH_MAX];
        if (snprintf(p, sizeof p, "%s%s", h->cache_path, SIDE[i]) >= (int)sizeof p) {
            return false;
        }
        if (unlink(p) != 0 && errno != ENOENT && i == 0) {
            ok = false;
        }
    }
    struct stat st;
    return ok && stat(h->cache_path, &st) != 0 && errno == ENOENT;
}

/* ---- Setup ------------------------------------------------------------- */

wpa_host *wpa_host_init(wp_host *host, const char *dir, const char *default_folder)
{
    wpa_host *h = calloc(1, sizeof *h);
    if (h == NULL) {
        return NULL;
    }
    h->lock = -1;
    int n = snprintf(h->dir, sizeof h->dir, "%s", dir);
    bool ok = n > 0 && (size_t)n < sizeof h->dir;
    if (default_folder != NULL) {
        n = snprintf(h->default_folder, sizeof h->default_folder, "%s", default_folder);
        ok = ok && n > 0 && (size_t)n < sizeof h->default_folder;
    } else {
        ok = ok && join(h->default_folder, sizeof h->default_folder, dir, "logs");
    }
    ok = ok && join(h->cache_path, sizeof h->cache_path, dir, "cache.sqlite3");
    if (!ok) {
        free(h);
        return NULL;
    }
    memset(host, 0, sizeof *host);
    host->clock = (wp_clock){h, now_ms, local_date, today_start_ms};
    host->random = (wp_random){h, random_bytes};
    host->folder = (wp_folder){h,           folder_list, folder_create, folder_can_write,
                               folder_size, folder_read, folder_append, folder_flush};
    host->private_storage.ctx = h;
    host->private_storage.get = private_get;
    host->private_storage.put = private_put;
    host->private_storage.take_lock = private_take_lock;
    host->private_storage.delete_cache = private_delete_cache;
    host->private_storage.default_folder = h->default_folder;
    host->private_storage.cache_path = h->cache_path;
    return h;
}

void wpa_host_free(wpa_host *h)
{
    if (h == NULL) {
        return;
    }
    if (h->lock >= 0) {
        close(h->lock);
    }
    free(h);
}
