/*
 * The updater: finds a newer build among the GitHub releases, downloads
 * and checks it, and swaps it in for the running exe.
 *
 *   wpw_update_spawn    the app starts `Waypoint.exe --update-fetch DIR` at
 *                       start and once a day; its network calls block, so
 *                       they run in that process of their own (ARCH-4),
 *                       not on a thread (ARCH-3).  The event loop waits
 *                       for it to end.
 *   wpw_update_fetch    that process: lists the releases (update.h picks
 *                       one), downloads Waypoint.exe and Waypoint.exe.sha256
 *                       over HTTPS, and keeps the exe only when its SHA-256
 *                       matches both the published file and GitHub's digest
 *                       of the asset, its size is the listed one, and it
 *                       answers --probe.  Then DIR\next.exe and, written
 *                       last, DIR\next.txt ("<tag> <sha256>").
 *   wpw_update_apply    at the next start, or on Restart once the window
 *                       closed and the core is closed: checks next.exe
 *                       against next.txt again and swaps it in as --install
 *                       does (install.c).  The user's data is in another
 *                       folder and is never touched.
 *
 * Not signed yet (STYLE.md: code signing is still open): the checks catch
 * a damaged or partial download and a wrong file, not a release made by
 * someone with write access to the repository.
 *
 * DIR is the app-private directory's "update" folder.  The process logs
 * its last run in DIR\update.log.
 */
#include "desk.h"
#include "update.h"

#include <bcrypt.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <winhttp.h>

#define PATH_CAP 1024
#define SUM_MAX 256
#define NOTE_MAX 256
#define PROBE_MS 15000

typedef struct files {
    wchar_t part[PATH_CAP]; /* next.exe.part: the download in progress */
    wchar_t exe[PATH_CAP];  /* next.exe: downloaded and checked */
    wchar_t note[PATH_CAP]; /* next.txt: "<tag> <sha256>", written last */
    wchar_t tmp[PATH_CAP];  /* next.txt.tmp */
    wchar_t log[PATH_CAP];  /* update.log */
} files;

static bool get_files(const wchar_t *dir, files *f)
{
    const wchar_t *names[5] = {L"next.exe.part", L"next.exe", L"next.txt", L"next.txt.tmp",
                               L"update.log"};
    wchar_t *out[5] = {f->part, f->exe, f->note, f->tmp, f->log};
    for (int i = 0; i < 5; i++) {
        int n = swprintf(out[i], PATH_CAP, L"%ls\\%ls", dir, names[i]);
        if (n <= 0 || n >= PATH_CAP) {
            return false;
        }
    }
    return true;
}

static FILE *log_file;

static void say(const char *format, ...)
{
    if (log_file == NULL) {
        return;
    }
    SYSTEMTIME t;
    GetSystemTime(&t);
    fprintf(log_file, "%04u-%02u-%02u %02u:%02u:%02uZ ", t.wYear, t.wMonth, t.wDay, t.wHour,
            t.wMinute, t.wSecond);
    va_list ap;
    va_start(ap, format);
    vfprintf(log_file, format, ap);
    va_end(ap);
    fputc('\n', log_file);
    fflush(log_file);
}

/* ---- SHA-256 (CNG) -------------------------------------------------------- */

typedef struct hasher {
    BCRYPT_ALG_HANDLE alg;
    BCRYPT_HASH_HANDLE hash;
} hasher;

static bool hash_open(hasher *h)
{
    memset(h, 0, sizeof *h);
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&h->alg, BCRYPT_SHA256_ALGORITHM, NULL, 0))) {
        return false;
    }
    return BCRYPT_SUCCESS(BCryptCreateHash(h->alg, &h->hash, NULL, 0, NULL, 0, 0));
}

static bool hash_add(hasher *h, const uint8_t *data, DWORD n)
{
    return n == 0 || BCRYPT_SUCCESS(BCryptHashData(h->hash, (PUCHAR)(uintptr_t)data, n, 0));
}

/* Finishes into hex and closes; also closes after a failure (hex unset). */
static bool hash_close(hasher *h, char hex[WPW_UPDATE_HEX_CAP])
{
    uint8_t sum[32];
    bool ok = h->hash != NULL && hex != NULL &&
              BCRYPT_SUCCESS(BCryptFinishHash(h->hash, sum, sizeof sum, 0));
    if (h->hash != NULL) {
        BCryptDestroyHash(h->hash);
    }
    if (h->alg != NULL) {
        BCryptCloseAlgorithmProvider(h->alg, 0);
    }
    if (ok) {
        wpw_update_hex(sum, hex);
    }
    return ok;
}

static bool hash_file(const wchar_t *path, char hex[WPW_UPDATE_HEX_CAP])
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                           FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    hasher h;
    bool ok = hash_open(&h);
    static uint8_t buf[64 * 1024];
    for (DWORD n = 0; ok;) {
        ok = ReadFile(f, buf, sizeof buf, &n, NULL) != 0;
        if (!ok || n == 0) {
            break;
        }
        ok = hash_add(&h, buf, n);
    }
    CloseHandle(f);
    return hash_close(&h, ok ? hex : NULL) && ok;
}

/* ---- Small files ------------------------------------------------------- */

/* The whole file, at most cap - 1 bytes; false when larger or unreadable. */
static bool read_small(const wchar_t *path, uint8_t *buf, size_t cap, size_t *len)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD n = 0;
    bool ok = ReadFile(f, buf, (DWORD)cap, &n, NULL) != 0 && n < cap;
    CloseHandle(f);
    *len = n;
    return ok;
}

/* Writes tmp, then renames it over path: a reader sees all or nothing. */
static bool write_whole(const wchar_t *tmp, const wchar_t *path, const char *text)
{
    HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD n = 0, len = (DWORD)strlen(text);
    bool ok = WriteFile(f, text, len, &n, NULL) != 0 && n == len && FlushFileBuffers(f) != 0;
    CloseHandle(f);
    return ok && MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

static void discard(const files *f)
{
    DeleteFileW(f->note); /* first: without it the rest is never used */
    DeleteFileW(f->exe);
    DeleteFileW(f->part);
}

/* ---- HTTPS ------------------------------------------------------------- */

typedef struct sink {
    uint8_t *mem; /* the body in memory (cap bytes), or */
    HANDLE file;  /* into a file */
    hasher *hash; /* and/or hashed */
    size_t len, cap;
} sink;

static bool sink_add(sink *s, const uint8_t *data, DWORD n)
{
    if (n > s->cap - s->len) {
        say("refused: the download is larger than %zu bytes", s->cap);
        return false;
    }
    if (s->mem != NULL) {
        memcpy(s->mem + s->len, data, n);
    }
    DWORD written = 0;
    if (s->file != NULL && (!WriteFile(s->file, data, n, &written, NULL) || written != n)) {
        say("cannot write the download (error %lu)", (unsigned long)GetLastError());
        return false;
    }
    if (s->hash != NULL && !hash_add(s->hash, data, n)) {
        return false;
    }
    s->len += n;
    return true;
}

/* GET url (https only) into s.  Redirects are followed (a release asset
   is served from another GitHub host); the certificate is checked by
   WinHTTP. */
static bool get(const char *url, bool api, sink *s)
{
    wchar_t wurl[WPW_UPDATE_URL_CAP], host[256], path[WPW_UPDATE_URL_CAP];
    size_t n = strlen(url);
    if (n >= WPW_UPDATE_URL_CAP) {
        return false;
    }
    for (size_t i = 0; i <= n; i++) {
        wurl[i] = (wchar_t)(unsigned char)url[i]; /* URLs here are ASCII (update.c) */
    }
    URL_COMPONENTS uc;
    memset(&uc, 0, sizeof uc);
    uc.dwStructSize = sizeof uc;
    uc.lpszHostName = host;
    uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = WPW_UPDATE_URL_CAP;
    if (!WinHttpCrackUrl(wurl, 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) {
        say("not an https URL: %s", url);
        return false;
    }
    /* The automatic proxy (Windows 8.1 and later), else the default. */
    HINTERNET session = WinHttpOpen(L"Waypoint-updater", 4 /* AUTOMATIC_PROXY */,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session == NULL) {
        session = WinHttpOpen(L"Waypoint-updater", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                              WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    HINTERNET connect = NULL, request = NULL;
    bool ok = false;
    DWORD status = 0, size = sizeof status;
    if (session == NULL) {
        goto done;
    }
    WinHttpSetTimeouts(session, 15000, 15000, 15000, 60000);
    connect = WinHttpConnect(session, host, uc.nPort, 0);
    request = connect != NULL
                  ? WinHttpOpenRequest(connect, L"GET", path, NULL, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                  : NULL;
    const wchar_t *headers = api ? L"Accept: application/vnd.github+json\r\n"
                                   L"X-GitHub-Api-Version: 2022-11-28\r\n"
                                 : L"Accept: application/octet-stream\r\n";
    if (request == NULL || !WinHttpSendRequest(request, headers, (DWORD)-1L, NULL, 0, 0, 0) ||
        !WinHttpReceiveResponse(request, NULL) ||
        !WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                             WINHTTP_NO_HEADER_INDEX)) {
        say("cannot fetch %s (error %lu)", url, (unsigned long)GetLastError());
        goto done;
    }
    if (status != 200) {
        say("%s: HTTP %lu", url, (unsigned long)status);
        goto done;
    }
    static uint8_t buf[64 * 1024];
    for (;;) {
        DWORD got = 0;
        if (!WinHttpReadData(request, buf, sizeof buf, &got)) {
            say("%s: cut off (error %lu)", url, (unsigned long)GetLastError());
            goto done;
        }
        if (got == 0) {
            break;
        }
        if (!sink_add(s, buf, got)) {
            goto done;
        }
    }
    ok = true;
done:
    if (request != NULL) {
        WinHttpCloseHandle(request);
    }
    if (connect != NULL) {
        WinHttpCloseHandle(connect);
    }
    if (session != NULL) {
        WinHttpCloseHandle(session);
    }
    return ok;
}

/* ---- Processes ------------------------------------------------------------ */

static bool self_path(wchar_t *out)
{
    DWORD n = GetModuleFileNameW(NULL, out, PATH_CAP);
    return n > 0 && n < PATH_CAP;
}

static HANDLE start(const wchar_t *exe, const wchar_t *args, DWORD flags)
{
    wchar_t line[3 * PATH_CAP];
    int n = swprintf(line, sizeof line / sizeof line[0], L"\"%ls\"%ls%ls", exe,
                     args[0] != L'\0' ? L" " : L"", args);
    if (n <= 0 || n >= (int)(sizeof line / sizeof line[0])) {
        return NULL;
    }
    STARTUPINFOW si;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof pi);
    /* No handles are inherited (MEM-5). */
    if (!CreateProcessW(exe, line, NULL, NULL, FALSE, flags, NULL, NULL, &si, &pi)) {
        return NULL;
    }
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

/* The downloaded exe starts and answers --probe. */
static bool probe(const wchar_t *exe)
{
    HANDLE p = start(exe, L"--probe", CREATE_NO_WINDOW);
    if (p == NULL) {
        say("the download does not start (error %lu)", (unsigned long)GetLastError());
        return false;
    }
    DWORD code = 0;
    bool ended = WaitForSingleObject(p, PROBE_MS) == WAIT_OBJECT_0;
    if (!ended) {
        TerminateProcess(p, 1);
    }
    bool ok = ended && GetExitCodeProcess(p, &code) && code == WPW_PROBE_EXIT;
    CloseHandle(p);
    if (!ok) {
        say("the download does not answer --probe (exit %lu)", (unsigned long)code);
    }
    return ok;
}

HANDLE wpw_update_spawn(const wchar_t *dir, const char *own)
{
    wchar_t self[PATH_CAP], args[2 * PATH_CAP], tag[WPW_UPDATE_TAG_CAP];
    if (!self_path(self) || !wpw_update_tag_valid(own)) {
        return NULL;
    }
    for (size_t i = 0; i < WPW_UPDATE_TAG_CAP; i++) {
        tag[i] = (wchar_t)(unsigned char)own[i]; /* a valid tag is ASCII */
        if (own[i] == '\0') {
            break;
        }
    }
    int n =
        swprintf(args, sizeof args / sizeof args[0], L"--update-fetch \"%ls\" --as %ls", dir, tag);
    if (n <= 0 || n >= (int)(sizeof args / sizeof args[0])) {
        return NULL;
    }
    return start(self, args, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS);
}

bool wpw_update_launch(const wchar_t *exe, const wchar_t *args)
{
    HANDLE p = start(exe, args, 0);
    if (p != NULL) {
        CloseHandle(p);
    }
    return p != NULL;
}

/* ---- The check (its own process) ------------------------------------------ */

/* True when DIR already holds `tag`, checked. */
static bool already(const files *f, const char *tag)
{
    uint8_t text[NOTE_MAX];
    size_t len = 0;
    char t[WPW_UPDATE_TAG_CAP], hex[WPW_UPDATE_HEX_CAP], got[WPW_UPDATE_HEX_CAP];
    return read_small(f->note, text, sizeof text, &len) &&
           wpw_update_note_parse(text, len, t, hex) && strcmp(t, tag) == 0 &&
           hash_file(f->exe, got) && strcmp(got, hex) == 0;
}

static int fetch(const files *f, const char *own)
{
    static uint8_t list[WPW_UPDATE_LIST_MAX];
    sink s = {list, NULL, NULL, 0, sizeof list};
    if (!get(WPW_UPDATE_LIST_URL, true, &s)) {
        return WPW_UPDATE_EXIT_FAILED;
    }
    wpw_release r;
    wpw_pick pick = wpw_update_pick(list, s.len, own, &r);
    if (pick == WPW_PICK_BAD) {
        say("the list of releases cannot be read (%zu bytes)", s.len);
        return WPW_UPDATE_EXIT_FAILED;
    }
    if (pick == WPW_PICK_NONE) {
        say("%s is the newest build", own);
        return WPW_UPDATE_EXIT_NONE;
    }
    if (already(f, r.tag)) {
        say("%s was downloaded before", r.tag);
        return WPW_UPDATE_EXIT_READY;
    }
    discard(f);
    say("downloading %s (%lld bytes)", r.tag, (long long)r.size);

    uint8_t sum_text[SUM_MAX];
    char sum[WPW_UPDATE_HEX_CAP], got[WPW_UPDATE_HEX_CAP];
    sink ss = {sum_text, NULL, NULL, 0, sizeof sum_text};
    if (!get(r.sum_url, false, &ss)) {
        return WPW_UPDATE_EXIT_FAILED;
    }
    if (!wpw_update_sum_parse(sum_text, ss.len, sum) || strcmp(sum, r.digest) != 0) {
        say("refused: %s does not match GitHub's SHA-256 %s", WPW_UPDATE_SUM, r.digest);
        return WPW_UPDATE_EXIT_FAILED;
    }

    HANDLE file = CreateFileW(f->part, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        say("cannot create next.exe.part (error %lu)", (unsigned long)GetLastError());
        return WPW_UPDATE_EXIT_FAILED;
    }
    hasher h;
    bool ok = hash_open(&h);
    sink es = {NULL, file, &h, 0, (size_t)r.size};
    ok = ok && get(r.exe_url, false, &es) && FlushFileBuffers(file);
    CloseHandle(file);
    ok = hash_close(&h, ok ? got : NULL) && ok;
    if (!ok || es.len != (size_t)r.size || strcmp(got, sum) != 0) {
        say("refused: the download (%zu of %lld bytes, SHA-256 %s) is not %s", es.len,
            (long long)r.size, ok ? got : "-", sum);
        DeleteFileW(f->part);
        return WPW_UPDATE_EXIT_FAILED;
    }
    if (!MoveFileExW(f->part, f->exe, MOVEFILE_REPLACE_EXISTING) || !probe(f->exe)) {
        discard(f);
        return WPW_UPDATE_EXIT_FAILED;
    }
    char note[NOTE_MAX];
    snprintf(note, sizeof note, "%s %s\n", r.tag, sum);
    if (!write_whole(f->tmp, f->note, note)) {
        say("cannot write next.txt (error %lu)", (unsigned long)GetLastError());
        discard(f);
        return WPW_UPDATE_EXIT_FAILED;
    }
    say("%s is ready", r.tag);
    return WPW_UPDATE_EXIT_READY;
}

int wpw_update_fetch(const wchar_t *dir, const char *own)
{
    files f;
    if (dir[0] == L'\0' || !wpw_update_tag_valid(own) || !get_files(dir, &f)) {
        return WPW_UPDATE_EXIT_FAILED;
    }
    CreateDirectoryW(dir, NULL);
    log_file = _wfopen(f.log, L"w");
    say("check from %s", own);
    int code = fetch(&f, own);
    if (log_file != NULL) {
        fclose(log_file);
        log_file = NULL;
    }
    return code;
}

/* ---- The swap ------------------------------------------------------------- */

bool wpw_update_apply(const wchar_t *dir, const char *own, wchar_t *exe)
{
    files f;
    uint8_t text[NOTE_MAX];
    size_t len = 0;
    char tag[WPW_UPDATE_TAG_CAP], hex[WPW_UPDATE_HEX_CAP], got[WPW_UPDATE_HEX_CAP];
    if (dir[0] == L'\0' || !wpw_update_tag_valid(own) || !get_files(dir, &f) ||
        !read_small(f.note, text, sizeof text, &len)) {
        return false; /* nothing downloaded */
    }
    if (!wpw_update_note_parse(text, len, tag, hex) || !wpw_update_newer(own, tag) ||
        !hash_file(f.exe, got) || strcmp(got, hex) != 0) {
        discard(&f);
        return false;
    }
    wchar_t old[PATH_CAP];
    if (!self_path(exe) || !wpw_install_old_beside(exe, old) ||
        !wpw_install_replace(exe, old, f.exe, true)) {
        return false; /* kept for the next start */
    }
    DeleteFileW(f.note);
    return true;
}
