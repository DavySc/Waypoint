#include "host_win.h"

#include "wtf8.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <bcrypt.h>
#include <shlobj.h>
#include <stdlib.h>
#include <string.h>

struct wpw_host_win {
    wchar_t dir[MAX_PATH]; /* %LOCALAPPDATA%\Waypoint */
    char default_folder[4 * MAX_PATH];
    char last_listed[4 * MAX_PATH]; /* the folder of the last good list (1.8 watch) */
    char cache_path[4 * MAX_PATH];
    HANDLE lock;
};

/* ---- Text ---------------------------------------------------------------- */

/* UTF-8 to a new UTF-16 string; NULL on failure. */
static wchar_t *wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) {
        return NULL;
    }
    wchar_t *w = malloc((size_t)n * sizeof *w);
    if (w != NULL && MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) != n) {
        free(w);
        w = NULL;
    }
    return w;
}

/* `folder` + "\" + `name` as UTF-16; NULL on failure. */
static wchar_t *join(const char *folder, const char *name)
{
    size_t a = strlen(folder), b = name != NULL ? strlen(name) : 0;
    char *s = malloc(a + b + 2);
    if (s == NULL) {
        return NULL;
    }
    memcpy(s, folder, a);
    size_t at = a;
    if (name != NULL) {
        if (a > 0 && folder[a - 1] != '\\' && folder[a - 1] != '/') {
            s[at++] = '\\';
        }
        memcpy(s + at, name, b);
        at += b;
    }
    s[at] = '\0';
    wchar_t *w = wide(s);
    free(s);
    return w;
}

static bool utf8_into(const wchar_t *w, char *out, size_t cap)
{
    size_t n = wcslen(w);
    size_t len = wpw_wtf8_from_utf16((const uint16_t *)w, n, NULL);
    if (len + 1 > cap) {
        return false;
    }
    wpw_wtf8_from_utf16((const uint16_t *)w, n, out);
    out[len] = '\0';
    return true;
}

/* ---- Clock and random ----------------------------------------------------- */

static int64_t now_ms(void *ctx)
{
    (void)ctx;
    FILETIME ft;
    GetSystemTimePreciseAsFileTime(&ft);
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    /* 100 ns since 1601 to ms since 1970. */
    return (int64_t)(u.QuadPart / 10000) - 11644473600000LL;
}

static void local_date(void *ctx, int *year, int *month, int *day)
{
    (void)ctx;
    SYSTEMTIME t;
    GetLocalTime(&t);
    *year = t.wYear;
    *month = t.wMonth;
    *day = t.wDay;
}

/* The start of today (0.1): local midnight of today, as UTC ms. */
static int64_t today_start_ms(void *ctx)
{
    (void)ctx;
    SYSTEMTIME local;
    GetLocalTime(&local);
    local.wHour = 0;
    local.wMinute = 0;
    local.wSecond = 0;
    local.wMilliseconds = 0;
    SYSTEMTIME utc;
    FILETIME ft;
    if (!TzSpecificLocalTimeToSystemTime(NULL, &local, &utc) || !SystemTimeToFileTime(&utc, &ft)) {
        return 0; /* the core replaces out-of-range readings (0.1) */
    }
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return (int64_t)(u.QuadPart / 10000) - 11644473600000LL;
}

int64_t wpw_host_win_ms_to_next_date(void *ctx)
{
    (void)ctx;
    SYSTEMTIME t;
    GetLocalTime(&t);
    int64_t into = ((int64_t)t.wHour * 3600 + t.wMinute * 60 + t.wSecond) * 1000 + t.wMilliseconds;
    /* A minute's slack each way is harmless: the core thread compares the
       date itself when it wakes. */
    int64_t left = 86400000 - into;
    return left > 0 ? left : 0;
}

static void random_bytes(void *ctx, uint8_t *out, size_t len)
{
    (void)ctx;
    while (len > 0) {
        ULONG n = len > 0x10000000 ? 0x10000000 : (ULONG)len;
        if (!BCRYPT_SUCCESS(BCryptGenRandom(NULL, out, n, BCRYPT_USE_SYSTEM_PREFERRED_RNG))) {
            /* The system generator does not fail on supported Windows; an
               id from no randomness would collide, so stop here. */
            abort();
        }
        out += n;
        len -= n;
    }
}

/* ---- Folder (1.1) ---------------------------------------------------------- */

/* The folder of the last list that worked.  Every read pass lists the
   shared folder (1.8), so after one it is that folder; 3.10's check of a
   new folder lists it too, and a restart onto it follows. */
static void remember_listed(wpw_host_win *h, const char *folder, bool ok)
{
    size_t n = strlen(folder);
    if (ok && n < sizeof h->last_listed) {
        memcpy(h->last_listed, folder, n + 1);
    }
}

const char *wpw_host_win_watch_folder(void *ctx)
{
    const wpw_host_win *h = ctx;
    return h->last_listed[0] != '\0' ? h->last_listed : NULL;
}

bool wpw_host_win_write_file(void *ctx, const char *where, const char *data, size_t len)
{
    (void)ctx;
    wchar_t *w = join(where, NULL);
    if (w == NULL) {
        return false;
    }
    HANDLE h = CreateFileW(w, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    free(w);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    bool ok = true;
    while (ok && len > 0) {
        DWORD part = len > 0x40000000u ? 0x40000000u : (DWORD)len;
        DWORD wrote = 0;
        ok = WriteFile(h, data, part, &wrote, NULL) && wrote == part;
        data += part;
        len -= part;
    }
    ok = ok && FlushFileBuffers(h);
    return CloseHandle(h) && ok;
}

static bool folder_list(void *ctx, const char *folder, void (*each)(void *arg, const char *name),
                        void *arg)
{
    wpw_host_win *host = ctx;
    wchar_t *pattern = join(folder, "*");
    if (pattern == NULL) {
        return false;
    }
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileExW(pattern, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, 0);
    free(pattern);
    if (h == INVALID_HANDLE_VALUE) {
        bool empty = GetLastError() == ERROR_FILE_NOT_FOUND;
        remember_listed(host, folder, empty);
        return empty;
    }
    bool ok = true;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            continue;
        }
        char name[4 * MAX_PATH];
        if (utf8_into(fd.cFileName, name, sizeof name)) {
            each(arg, name);
        }
    } while (FindNextFileW(h, &fd));
    if (GetLastError() != ERROR_NO_MORE_FILES) {
        ok = false;
    }
    FindClose(h);
    remember_listed(host, folder, ok);
    return ok;
}

static bool is_dir(const wchar_t *w)
{
    DWORD a = GetFileAttributesW(w);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static bool folder_create(void *ctx, const char *folder)
{
    (void)ctx;
    wchar_t *w = join(folder, NULL);
    if (w == NULL) {
        return false;
    }
    bool ok = CreateDirectoryW(w, NULL) || is_dir(w);
    free(w);
    return ok;
}

static bool folder_can_write(void *ctx, const char *folder)
{
    (void)ctx;
    wchar_t *w = join(folder, ".waypoint-write-test");
    if (w == NULL) {
        return false;
    }
    HANDLE h = CreateFileW(w, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    free(w);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD wrote = 0;
    bool ok = WriteFile(h, "x", 1, &wrote, NULL) && wrote == 1;
    CloseHandle(h);
    return ok;
}

static HANDLE open_file(const char *folder, const char *name, DWORD access, DWORD disposition)
{
    wchar_t *w = join(folder, name);
    if (w == NULL) {
        return INVALID_HANDLE_VALUE;
    }
    /* Others may read, write and rename while Waypoint has a log open:
       the sync tool does. */
    HANDLE h = CreateFileW(w, access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           disposition, FILE_ATTRIBUTE_NORMAL, NULL);
    free(w);
    return h;
}

static bool folder_size(void *ctx, const char *folder, const char *name, uint64_t *size)
{
    (void)ctx;
    wchar_t *w = join(folder, name);
    if (w == NULL) {
        return false;
    }
    WIN32_FILE_ATTRIBUTE_DATA a;
    bool ok = GetFileAttributesExW(w, GetFileExInfoStandard, &a);
    free(w);
    if (ok) {
        *size = ((uint64_t)a.nFileSizeHigh << 32) | a.nFileSizeLow;
    }
    return ok;
}

static bool folder_read(void *ctx, const char *folder, const char *name, uint64_t offset,
                        uint8_t *out, size_t len, size_t *got)
{
    (void)ctx;
    HANDLE h = open_file(folder, name, GENERIC_READ, OPEN_EXISTING);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER at;
    at.QuadPart = (LONGLONG)offset;
    bool ok = SetFilePointerEx(h, at, NULL, FILE_BEGIN) != 0;
    size_t total = 0;
    while (ok && total < len) {
        DWORD want = len - total > 0x40000000 ? 0x40000000 : (DWORD)(len - total);
        DWORD n = 0;
        ok = ReadFile(h, out + total, want, &n, NULL) != 0;
        if (!ok || n == 0) {
            break; /* the end of the file */
        }
        total += n;
    }
    CloseHandle(h);
    if (ok) {
        *got = total;
    }
    return ok;
}

static bool folder_append(void *ctx, const char *folder, const char *name, const uint8_t *data,
                          size_t len)
{
    (void)ctx;
    if (len > 0xFFFFFFFFu) {
        return false; /* one write call (1.12 step 5) cannot take more */
    }
    HANDLE h = open_file(folder, name, FILE_APPEND_DATA, OPEN_ALWAYS);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD wrote = 0;
    bool ok = len == 0 || (WriteFile(h, data, (DWORD)len, &wrote, NULL) && wrote == len);
    CloseHandle(h);
    return ok;
}

static bool folder_flush(void *ctx, const char *folder, const char *name)
{
    (void)ctx;
    HANDLE h = open_file(folder, name, GENERIC_WRITE, OPEN_EXISTING);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    bool ok = FlushFileBuffers(h) != 0;
    CloseHandle(h);
    return ok;
}

/* ---- App-private storage (1.2) ------------------------------------------- */

static bool key_path(const wpw_host_win *h, const char *key, wchar_t *out, size_t cap)
{
    wchar_t *k = wide(key);
    if (k == NULL) {
        return false;
    }
    bool ok = wcslen(h->dir) + 1 + wcslen(k) + 5 < cap;
    if (ok) {
        wcscpy(out, h->dir);
        wcscat(out, L"\\");
        wcscat(out, k);
    }
    free(k);
    return ok;
}

static bool private_get(void *ctx, const char *key, uint8_t *out, size_t cap, size_t *len)
{
    const wpw_host_win *h = ctx;
    wchar_t p[MAX_PATH + 32];
    if (!key_path(h, key, p, sizeof p / sizeof p[0])) {
        return false;
    }
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND) {
            *len = 0; /* never put */
            return true;
        }
        return false;
    }
    LARGE_INTEGER size;
    bool ok = GetFileSizeEx(f, &size) != 0 && size.QuadPart < 0x10000000;
    if (ok && (size_t)size.QuadPart > cap) {
        *len = (size_t)size.QuadPart; /* too small: the core asks again */
        CloseHandle(f);
        return false;
    }
    DWORD n = 0;
    if (ok && size.QuadPart > 0) {
        ok = ReadFile(f, out, (DWORD)size.QuadPart, &n, NULL) && n == (DWORD)size.QuadPart;
    }
    CloseHandle(f);
    if (ok) {
        *len = n;
    }
    return ok;
}

static bool private_put(void *ctx, const char *key, const uint8_t *data, size_t len)
{
    const wpw_host_win *h = ctx;
    wchar_t p[MAX_PATH + 32], tmp[MAX_PATH + 40];
    if (!key_path(h, key, p, sizeof p / sizeof p[0]) || len > 0x10000000) {
        return false;
    }
    wcscpy(tmp, p);
    wcscat(tmp, L".new");
    HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD wrote = 0;
    bool ok = (len == 0 || (WriteFile(f, data, (DWORD)len, &wrote, NULL) && wrote == len)) &&
              FlushFileBuffers(f);
    CloseHandle(f);
    /* Replaced whole or not at all. */
    ok = ok && MoveFileExW(tmp, p, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) {
        DeleteFileW(tmp);
    }
    return ok;
}

static bool private_take_lock(void *ctx)
{
    wpw_host_win *h = ctx;
    if (h->lock != INVALID_HANDLE_VALUE) {
        return true;
    }
    wchar_t p[MAX_PATH + 32];
    if (!key_path(h, "lock", p, sizeof p / sizeof p[0])) {
        return false;
    }
    /* No sharing: a second process cannot open it while this one runs,
       and Windows closes it when the process ends, however it ends. */
    h->lock = CreateFileW(p, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL, NULL);
    return h->lock != INVALID_HANDLE_VALUE;
}

static bool delete_file(const wpw_host_win *h, const char *name)
{
    wchar_t p[MAX_PATH + 32];
    if (!key_path(h, name, p, sizeof p / sizeof p[0])) {
        return false;
    }
    return DeleteFileW(p) || GetLastError() == ERROR_FILE_NOT_FOUND;
}

/* The cache and SQLite's files beside it (waypoint.h). */
static bool private_delete_cache(void *ctx)
{
    const wpw_host_win *h = ctx;
    bool side = delete_file(h, "cache.sqlite3-wal");
    side = delete_file(h, "cache.sqlite3-shm") && side;
    side = delete_file(h, "cache.sqlite3-journal") && side;
    return delete_file(h, "cache.sqlite3") && side;
}

/* ---- Setup ------------------------------------------------------------- */

wpw_host_win *wpw_host_win_init(wp_host *host, const wchar_t *root)
{
    wpw_host_win *h = calloc(1, sizeof *h);
    if (h == NULL) {
        return NULL;
    }
    h->lock = INVALID_HANDLE_VALUE;
    PWSTR base = NULL;
    if (root == NULL &&
        FAILED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, KF_FLAG_CREATE, NULL, &base))) {
        free(h);
        return NULL;
    }
    const wchar_t *top = root != NULL ? root : base;
    bool ok = wcslen(top) + 32 < MAX_PATH;
    if (ok) {
        wcscpy(h->dir, top);
        wcscat(h->dir, L"\\Waypoint");
    }
    CoTaskMemFree(base);
    ok = ok && (CreateDirectoryW(h->dir, NULL) || is_dir(h->dir));
    ok = ok && utf8_into(h->dir, h->default_folder, sizeof h->default_folder - 8);
    if (ok) {
        strcpy(h->cache_path, h->default_folder);
        strcat(h->default_folder, "\\logs");
        strcat(h->cache_path, "\\cache.sqlite3");
    }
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

void wpw_host_win_free(wpw_host_win *h)
{
    if (h == NULL) {
        return;
    }
    if (h->lock != INVALID_HANDLE_VALUE) {
        CloseHandle(h->lock);
    }
    free(h);
}
