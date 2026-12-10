/* The desktop around the window (src/desk.h), on real Windows (WIN-1):
 * runs waypoint.exe in processes of its own, with --data and
 * --install-root so that nothing of the user's is touched.  It drives only
 * the app's own windows (messages, SetWindowPos, ShowWindow), never the
 * desktop or input (no SendInput, no screenshots).
 *
 *   test_desktop PATH\waypoint.exe
 *
 * Checks: a change in the folder reaches the core within a second, and a
 * burst is one or two passes (1.8); a second launch shows nothing, exits 0
 * and brings the first window back (1.13), also when only the lock file
 * says so; another install runs beside it; the window's place and size
 * come back, and a damaged or off-screen place gives the default (1.2);
 * --install, an update while the installed copy runs, and --uninstall;
 * the updater's swap (updater.c): a downloaded build goes in at the next
 * start and on Restart, and one that is not newer or does not match its
 * SHA-256 is dropped while the app starts as it was. */
#define COBJMACROS
#ifndef UNICODE
#define UNICODE
#endif
#include "check.h"
#include "desk.h"

#include <bcrypt.h>
#include <objbase.h>
#include <propidl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define CAP 1024

static wchar_t exe[CAP];
static wchar_t tmp[CAP];

static void path(wchar_t *out, const wchar_t *a, const wchar_t *b)
{
    swprintf(out, CAP, L"%ls\\%ls", a, b);
}

static bool start(const wchar_t *program, const wchar_t *args, PROCESS_INFORMATION *pi)
{
    wchar_t line[3 * CAP];
    swprintf(line, sizeof line / sizeof line[0], L"\"%ls\" %ls", program, args);
    STARTUPINFOW si;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_SHOWNORMAL;
    memset(pi, 0, sizeof *pi);
    return CreateProcessW(program, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, pi) != 0;
}

/* The exit code, or -1 when it did not end within ms. */
static long finish(PROCESS_INFORMATION *pi, DWORD ms)
{
    DWORD code = 0;
    long r = -1;
    if (WaitForSingleObject(pi->hProcess, ms) == WAIT_OBJECT_0 &&
        GetExitCodeProcess(pi->hProcess, &code)) {
        r = (long)code;
    } else {
        TerminateProcess(pi->hProcess, 99);
        WaitForSingleObject(pi->hProcess, 5000);
    }
    CloseHandle(pi->hThread);
    CloseHandle(pi->hProcess);
    return r;
}

typedef struct find_ctx {
    DWORD pid;
    HWND found;
    bool visible_only;
} find_ctx;

static BOOL CALLBACK find_proc(HWND hwnd, LPARAM lp)
{
    find_ctx *f = (find_ctx *)lp;
    DWORD pid = 0;
    wchar_t cls[64];
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != f->pid || GetClassNameW(hwnd, cls, 64) == 0 || wcscmp(cls, WPW_WINDOW_CLASS) != 0) {
        return TRUE;
    }
    if (f->visible_only && !IsWindowVisible(hwnd)) {
        return TRUE;
    }
    f->found = hwnd;
    return FALSE;
}

static HWND window_of(DWORD pid, bool visible_only)
{
    find_ctx f = {pid, NULL, visible_only};
    EnumWindows(find_proc, (LPARAM)&f);
    return f.found;
}

/* The app's window once it is shown (its first screen came). */
static HWND wait_shown(const PROCESS_INFORMATION *pi, DWORD ms)
{
    for (DWORD t = 0; t < ms; t += 50) {
        HWND h = window_of(pi->dwProcessId, true);
        if (h != NULL) {
            return h;
        }
        if (WaitForSingleObject(pi->hProcess, 50) == WAIT_OBJECT_0) {
            DWORD code = 0;
            GetExitCodeProcess(pi->hProcess, &code);
            fprintf(stderr, "the app ended before it showed its window: exit %lu\n",
                    (unsigned long)code);
            return NULL;
        }
    }
    fprintf(stderr, "the app showed no window within %lu ms\n", (unsigned long)ms);
    return NULL;
}

/* Ends within ms; true when it never showed a window meanwhile. */
static bool ends_unseen(PROCESS_INFORMATION *pi, DWORD ms, long *code)
{
    bool seen = false;
    for (DWORD t = 0; t < ms; t += 10) {
        seen = seen || window_of(pi->dwProcessId, true) != NULL;
        if (WaitForSingleObject(pi->hProcess, 10) == WAIT_OBJECT_0) {
            break;
        }
    }
    *code = finish(pi, 0);
    return !seen;
}

static unsigned passes(HWND h)
{
    DWORD_PTR r = 0;
    if (!SendMessageTimeoutW(h, WPW_MSG_TEST_PASSES, 0, 0, SMTO_ABORTIFHUNG, 2000, &r)) {
        return 0xFFFFFFFFu;
    }
    return (unsigned)r;
}

static bool touch(const wchar_t *file)
{
    HANDLE f =
        CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD n = 0;
    WriteFile(f, "x", 1, &n, NULL);
    CloseHandle(f);
    return n == 1;
}

static bool exists(const wchar_t *p)
{
    return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
}

static bool close_app(HWND h, PROCESS_INFORMATION *pi)
{
    PostMessageW(h, WM_CLOSE, 0, 0);
    return finish(pi, 15000) == 0;
}

static RECT normal_rect(HWND h)
{
    WINDOWPLACEMENT wp;
    memset(&wp, 0, sizeof wp);
    wp.length = sizeof wp;
    GetWindowPlacement(h, &wp);
    return wp.rcNormalPosition;
}

static bool same_rect(RECT a, RECT b)
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

/* ---- 1.8: folder changes ------------------------------------------------- */

static void test_watch(const wchar_t *data)
{
    wchar_t args[CAP], logs[CAP], file[CAP];
    swprintf(args, CAP, L"--data \"%ls\"", data);
    swprintf(logs, CAP, L"%ls\\Waypoint\\logs", data);
    PROCESS_INFORMATION pi;
    CHECK(start(exe, args, &pi));
    HWND h = wait_shown(&pi, 30000);
    CHECK(h != NULL);
    if (h == NULL) {
        finish(&pi, 0);
        return;
    }
    Sleep(1500); /* the start's own writes settle */
    unsigned base = passes(h);
    path(file, logs, L"from-another-device.txt");
    CHECK(touch(file));
    DWORD took = 0;
    while (passes(h) == base && took < 1000) {
        Sleep(20);
        took += 20;
    }
    printf("watch: a change led to a read pass after %lu ms\n", (unsigned long)took);
    CHECK(passes(h) > base); /* within a second, not 30 */

    Sleep(1000);
    base = passes(h);
    for (int i = 0; i < 20; i++) {
        wchar_t name[64];
        swprintf(name, 64, L"burst-%02d.txt", i);
        path(file, logs, name);
        touch(file);
        Sleep(4);
    }
    Sleep(1500);
    unsigned burst = passes(h) - base;
    printf("watch: 20 files gave %u read passes\n", burst);
    CHECK(burst >= 1 && burst <= 2);
    CHECK(close_app(h, &pi));
}

/* ---- 1.13: one process per install ---------------------------------------- */

static void test_instance(const wchar_t *data, const wchar_t *other)
{
    wchar_t args[CAP], args2[CAP];
    swprintf(args, CAP, L"--data \"%ls\"", data);
    swprintf(args2, CAP, L"--data \"%ls\"", other);
    PROCESS_INFORMATION a, b, c;
    CHECK(start(exe, args, &a));
    HWND h = wait_shown(&a, 30000);
    CHECK(h != NULL);
    if (h == NULL) {
        finish(&a, 0);
        return;
    }
    ShowWindow(h, SW_MINIMIZE);
    CHECK(IsIconic(h));
    CHECK(start(exe, args, &b));
    long code = -1;
    CHECK(ends_unseen(&b, 5000, &code));
    CHECK(code == 0);
    CHECK(!IsIconic(h)); /* brought back */

    /* Another install runs beside it. */
    CHECK(start(exe, args2, &c));
    HWND h2 = wait_shown(&c, 30000);
    CHECK(h2 != NULL && h2 != h);
    if (h2 != NULL) {
        CHECK(close_app(h2, &c));
    } else {
        finish(&c, 0);
    }
    CHECK(close_app(h, &a));
}

/* The lock file alone says another process runs (another Windows session,
   say): the core ends it before anything was shown. */
static void test_no_flash(const wchar_t *data)
{
    wchar_t dir[CAP], lock[CAP], args[CAP];
    path(dir, data, L"Waypoint");
    CreateDirectoryW(data, NULL);
    CreateDirectoryW(dir, NULL);
    path(lock, dir, L"lock");
    HANDLE held = CreateFileW(lock, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    CHECK(held != INVALID_HANDLE_VALUE);
    swprintf(args, CAP, L"--data \"%ls\"", data);
    PROCESS_INFORMATION pi;
    CHECK(start(exe, args, &pi));
    long code = -1;
    CHECK(ends_unseen(&pi, 15000, &code));
    CHECK(code == 0);
    CloseHandle(held);
}

/* ---- 1.2: the window's place ------------------------------------------------ */

static HWND run_shown(const wchar_t *args, PROCESS_INFORMATION *pi)
{
    if (!start(exe, args, pi)) {
        return NULL;
    }
    HWND h = wait_shown(pi, 30000);
    if (h == NULL) {
        finish(pi, 0);
    }
    return h;
}

static bool write_text(const wchar_t *file, const char *text)
{
    HANDLE f =
        CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD n = 0;
    WriteFile(f, text, (DWORD)strlen(text), &n, NULL);
    CloseHandle(f);
    return n == strlen(text);
}

static void test_placement(const wchar_t *data)
{
    wchar_t args[CAP], saved[CAP];
    swprintf(args, CAP, L"--data \"%ls\"", data);
    swprintf(saved, CAP, L"%ls\\Waypoint\\window", data);
    PROCESS_INFORMATION pi;
    HWND h = run_shown(args, &pi);
    CHECK(h != NULL);
    if (h == NULL) {
        return;
    }
    RECT def = normal_rect(h);
    SetWindowPos(h, NULL, 120, 110, 1000, 760, SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(h, WM_EXITSIZEMOVE, 0, 0);
    RECT want = normal_rect(h);
    CHECK(want.left == 120 && want.right - want.left == 1000);
    CHECK(close_app(h, &pi));

    h = run_shown(args, &pi);
    CHECK(h != NULL);
    if (h == NULL) {
        return;
    }
    CHECK(same_rect(normal_rect(h), want));
    CHECK(!IsZoomed(h));
    ShowWindow(h, SW_MAXIMIZE);
    CHECK(IsZoomed(h));
    CHECK(close_app(h, &pi));

    h = run_shown(args, &pi);
    CHECK(h != NULL);
    if (h == NULL) {
        return;
    }
    CHECK(IsZoomed(h));
    ShowWindow(h, SW_RESTORE);
    CHECK(same_rect(normal_rect(h), want));
    CHECK(close_app(h, &pi));

    /* Damaged, off every monitor, or absurd: the default place. */
    const char *bad[] = {"garbage\n", "50000 50000 800 600 0\n", "0 0 999999999 600 0\n",
                         "10 10 800 600 7\n"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        CHECK(write_text(saved, bad[i]));
        h = run_shown(args, &pi);
        CHECK(h != NULL);
        if (h == NULL) {
            continue;
        }
        RECT r = normal_rect(h);
        CHECK(r.left != 50000 && r.right - r.left < 100000 && !IsZoomed(h));
        CHECK(r.right - r.left == def.right - def.left);
        CHECK(close_app(h, &pi));
    }
}

/* ---- Install ----------------------------------------------------------------- */

static const PROPERTYKEY aumid_key = {
    {0x9F4C2855, 0x9F79, 0x4B39, {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}}, 5};

/* The shortcut points at `target` and carries the app's id. */
static bool link_ok(const wchar_t *lnk, const wchar_t *target)
{
    IShellLinkW *sl = NULL;
    IPersistFile *pf = NULL;
    IPropertyStore *ps = NULL;
    bool to = false, id = false;
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW,
                                (void **)&sl))) {
        return false;
    }
    if (SUCCEEDED(IShellLinkW_QueryInterface(sl, &IID_IPersistFile, (void **)&pf))) {
        if (SUCCEEDED(IPersistFile_Load(pf, lnk, STGM_READ))) {
            wchar_t got[CAP];
            got[0] = 0;
            to = SUCCEEDED(IShellLinkW_GetPath(sl, got, CAP, NULL, 0)) &&
                 CompareStringOrdinal(got, -1, target, -1, TRUE) == CSTR_EQUAL;
            if (!to) {
                fwprintf(stderr, L"link points at %ls, not %ls\n", got, target);
            }
            if (SUCCEEDED(IShellLinkW_QueryInterface(sl, &IID_IPropertyStore, (void **)&ps))) {
                PROPVARIANT pv;
                PropVariantInit(&pv);
                id = SUCCEEDED(IPropertyStore_GetValue(ps, &aumid_key, &pv)) &&
                     pv.vt == VT_LPWSTR && wcscmp(pv.pwszVal, WPW_AUMID) == 0;
                PropVariantClear(&pv);
                IPropertyStore_Release(ps);
            }
        }
        IPersistFile_Release(pf);
    }
    IShellLinkW_Release(sl);
    if (!to || !id) {
        fwprintf(stderr, L"link %ls: target %ls, id %ls\n", lnk, to ? L"ok" : L"wrong",
                 id ? L"ok" : L"wrong");
    }
    return to && id;
}

static long run(const wchar_t *program, const wchar_t *args)
{
    PROCESS_INFORMATION pi;
    if (!start(program, args, &pi)) {
        return -2;
    }
    return finish(&pi, 30000);
}

/* A checksum of every file under dir (names, sizes, bytes). */
static uint64_t tree_hash(const wchar_t *dir, uint64_t h)
{
    wchar_t pattern[CAP];
    path(pattern, dir, L"*");
    WIN32_FIND_DATAW fd;
    HANDLE f = FindFirstFileW(pattern, &fd);
    if (f == INVALID_HANDLE_VALUE) {
        return h;
    }
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
            continue;
        }
        wchar_t p[CAP];
        path(p, dir, fd.cFileName);
        for (const wchar_t *c = fd.cFileName; *c != 0; c++) {
            h = (h ^ (uint64_t)*c) * 1099511628211ULL;
        }
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            h = tree_hash(p, h);
            continue;
        }
        HANDLE r = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                               OPEN_EXISTING, 0, NULL);
        if (r != INVALID_HANDLE_VALUE) {
            unsigned char buf[4096];
            DWORD n = 0;
            while (ReadFile(r, buf, sizeof buf, &n, NULL) && n > 0) {
                for (DWORD i = 0; i < n; i++) {
                    h = (h ^ buf[i]) * 1099511628211ULL;
                }
            }
            CloseHandle(r);
        }
    } while (FindNextFileW(f, &fd));
    FindClose(f);
    return h;
}

static void test_install(const wchar_t *base, const wchar_t *data)
{
    wchar_t root[CAP], zip1[CAP], zip2[CAP], copy1[CAP], copy2[CAP], args[CAP];
    wchar_t installed[CAP], old[CAP], menu[CAP], startup[CAP], data_args[CAP], private_dir[CAP];
    path(root, base, L"root");
    path(zip1, base, L"zip1");
    path(zip2, base, L"zip2");
    CreateDirectoryW(base, NULL);
    CreateDirectoryW(zip1, NULL);
    CreateDirectoryW(zip2, NULL);
    path(copy1, zip1, L"waypoint.exe");
    path(copy2, zip2, L"waypoint.exe");
    CHECK(CopyFileW(exe, copy1, FALSE));
    CHECK(CopyFileW(exe, copy2, FALSE));
    swprintf(installed, CAP, L"%ls\\Programs\\Waypoint\\Waypoint.exe", root);
    swprintf(old, CAP, L"%ls\\Programs\\Waypoint\\Waypoint.old.exe", root);
    swprintf(menu, CAP, L"%ls\\StartMenu\\Waypoint.lnk", root);
    swprintf(startup, CAP, L"%ls\\Startup\\Waypoint.lnk", root);
    swprintf(args, CAP, L"--install --install-root \"%ls\"", root);

    CHECK(run(copy1, args) == 0);
    CHECK(exists(installed));
    CHECK(link_ok(menu, installed));
    CHECK(link_ok(startup, installed));

    /* An update while the installed copy runs. */
    swprintf(data_args, CAP, L"--data \"%ls\"", data);
    PROCESS_INFORMATION pi;
    HWND h = run_shown(data_args, &pi);
    if (h != NULL) {
        CHECK(close_app(h, &pi)); /* the data folder now has a run behind it */
    }
    CHECK(start(installed, data_args, &pi));
    h = wait_shown(&pi, 30000);
    CHECK(h != NULL);
    CHECK(run(copy2, args) == 0);
    CHECK(exists(old) && exists(installed));
    CHECK(WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT); /* unharmed */
    CHECK(link_ok(startup, installed));
    if (h != NULL) {
        CHECK(close_app(h, &pi));
    } else {
        finish(&pi, 0);
    }
    /* The next start of the installed copy deletes the old one. */
    CHECK(start(installed, data_args, &pi));
    h = wait_shown(&pi, 30000);
    CHECK(h != NULL);
    CHECK(!exists(old));
    if (h != NULL) {
        CHECK(close_app(h, &pi));
    } else {
        finish(&pi, 0);
    }

    /* Uninstall: the shortcuts and the exe go; the data stays as it was. */
    path(private_dir, data, L"Waypoint");
    uint64_t before = tree_hash(private_dir, 1469598103934665603ULL);
    swprintf(args, CAP, L"--uninstall --install-root \"%ls\"", root);
    CHECK(run(copy1, args) == 0);
    CHECK(!exists(installed) && !exists(menu) && !exists(startup));
    CHECK(tree_hash(private_dir, 1469598103934665603ULL) == before);
}

/* ---- The updater's swap -------------------------------------------------- */

#define OLD_TAG L"windows-20000101-0000-0000000"
#define NEW_TAG "windows-29991231-2359-fffffff"

static bool sha256_hex(const wchar_t *file, char hex[65])
{
    HANDLE f = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_HASH_HANDLE h = NULL;
    bool ok = BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0)) &&
              BCRYPT_SUCCESS(BCryptCreateHash(alg, &h, NULL, 0, NULL, 0, 0));
    static unsigned char buf[65536];
    DWORD n = 0;
    while (ok && ReadFile(f, buf, sizeof buf, &n, NULL) && n > 0) {
        ok = BCRYPT_SUCCESS(BCryptHashData(h, buf, n, 0));
    }
    unsigned char sum[32];
    ok = ok && BCRYPT_SUCCESS(BCryptFinishHash(h, sum, 32, 0));
    if (h != NULL) {
        BCryptDestroyHash(h);
    }
    if (alg != NULL) {
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    CloseHandle(f);
    for (int i = 0; ok && i < 32; i++) {
        snprintf(hex + 2 * i, 3, "%02x", sum[i]);
    }
    return ok;
}

/* `file` ends with `mark`. */
static bool ends_with(const wchar_t *file, const char *mark)
{
    HANDLE f = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    char got[32] = {0};
    DWORD n = 0, len = (DWORD)strlen(mark);
    LARGE_INTEGER back;
    back.QuadPart = -(LONGLONG)len;
    bool ok = SetFilePointerEx(f, back, NULL, FILE_END) && ReadFile(f, got, len, &n, NULL) &&
              n == len && memcmp(got, mark, len) == 0;
    CloseHandle(f);
    return ok;
}

/* A downloaded build in DIR: this exe with `mark` after it (a PE runs
   with bytes after its end), and next.txt naming it as `tag`, with its
   SHA-256, or a wrong one. */
static bool stage(const wchar_t *dir, const char *mark, const char *tag, bool right_sum)
{
    wchar_t next[CAP], note[CAP];
    path(next, dir, L"next.exe");
    path(note, dir, L"next.txt");
    if (!CopyFileW(exe, next, FALSE)) {
        return false;
    }
    HANDLE f = CreateFileW(next, FILE_APPEND_DATA, 0, NULL, OPEN_EXISTING, 0, NULL);
    DWORD n = 0;
    bool ok = f != INVALID_HANDLE_VALUE && WriteFile(f, mark, (DWORD)strlen(mark), &n, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        CloseHandle(f);
    }
    char hex[65], text[128];
    ok = ok && sha256_hex(next, hex);
    if (!right_sum) {
        hex[0] = hex[0] == '0' ? '1' : '0';
    }
    snprintf(text, sizeof text, "%s %s\n", tag, hex);
    return ok && write_text(note, text);
}

/* A window of the app shown by any process; its process in *p. */
static HWND wait_any_shown(HANDLE *p, DWORD ms)
{
    for (DWORD t = 0; t < ms; t += 50) {
        HWND h = FindWindowW(WPW_WINDOW_CLASS, NULL);
        if (h != NULL && IsWindowVisible(h)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(h, &pid);
            *p = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            return *p != NULL ? h : NULL;
        }
        Sleep(50);
    }
    fprintf(stderr, "no window of the app within %lu ms\n", (unsigned long)ms);
    return NULL;
}

static bool image_is(HANDLE p, const wchar_t *want)
{
    wchar_t got[CAP];
    DWORD n = CAP;
    return QueryFullProcessImageNameW(p, 0, got, &n) &&
           CompareStringOrdinal(got, -1, want, -1, TRUE) == CSTR_EQUAL;
}

static bool close_any(HWND h, HANDLE p)
{
    PostMessageW(h, WM_CLOSE, 0, 0);
    bool ok = WaitForSingleObject(p, 15000) == WAIT_OBJECT_0;
    CloseHandle(p);
    return ok;
}

static void test_update(const wchar_t *base, const wchar_t *data)
{
    wchar_t dir[CAP], app[CAP], update[CAP], next[CAP], note[CAP], args[CAP];
    path(dir, base, L"app");
    CreateDirectoryW(base, NULL);
    CreateDirectoryW(dir, NULL);
    path(app, dir, L"Waypoint.exe");
    CHECK(CopyFileW(exe, app, FALSE));
    swprintf(update, CAP, L"%ls\\Waypoint", data);
    CreateDirectoryW(update, NULL);
    swprintf(update, CAP, L"%ls\\Waypoint\\update", data);
    CreateDirectoryW(update, NULL);
    path(next, update, L"next.exe");
    path(note, update, L"next.txt");
    swprintf(args, CAP, L"--data \"%ls\" --as " OLD_TAG, data);

    /* --probe answers at once, with no window; --as takes only a tag. */
    CHECK(run(app, L"--probe") == WPW_PROBE_EXIT);
    CHECK(run(app, L"--update-fetch x --as windows-latest") == WPW_UPDATE_EXIT_FAILED);

    /* At start: the newer build goes in, and starts in place of this one,
       which shows nothing. */
    CHECK(stage(update, "WPW-NEXT-1", NEW_TAG, true));
    PROCESS_INFORMATION pi;
    long code = -1;
    CHECK(start(app, args, &pi));
    CHECK(ends_unseen(&pi, 30000, &code) && code == 0);
    HANDLE p = NULL;
    HWND h = wait_any_shown(&p, 30000);
    CHECK(h != NULL);
    CHECK(ends_with(app, "WPW-NEXT-1"));
    CHECK(!exists(next) && !exists(note));
    if (h != NULL) {
        CHECK(image_is(p, app));
        CHECK(close_any(h, p));
    }

    /* On Restart: the window closes (the core with it), the newer build
       goes in and starts. */
    h = NULL;
    CHECK(start(app, args, &pi));
    h = wait_shown(&pi, 30000);
    CHECK(h != NULL);
    CHECK(stage(update, "WPW-NEXT-2", NEW_TAG, true));
    if (h != NULL) {
        PostMessageW(h, WPW_MSG_TEST_RESTART, 0, 0);
        CHECK(finish(&pi, 15000) == 0);
        h = wait_any_shown(&p, 30000);
        CHECK(h != NULL);
        CHECK(ends_with(app, "WPW-NEXT-2"));
        CHECK(!exists(next) && !exists(note));
        if (h != NULL) {
            CHECK(image_is(p, app));
            CHECK(close_any(h, p));
        }
    } else {
        finish(&pi, 0);
    }

    /* A download that does not match its SHA-256, or is not newer, is
       dropped, and this build starts as it was. */
    const char *tags[2] = {NEW_TAG, "windows-19991231-2359-0000000"};
    for (int i = 0; i < 2; i++) {
        CHECK(stage(update, "WPW-NEXT-3", tags[i], i == 1));
        CHECK(start(app, args, &pi));
        h = wait_shown(&pi, 30000);
        CHECK(h != NULL);
        CHECK(!exists(next) && !exists(note));
        CHECK(ends_with(app, "WPW-NEXT-2"));
        if (h != NULL) {
            CHECK(close_app(h, &pi));
        } else {
            finish(&pi, 0);
        }
    }
}

int wmain(int argc, wchar_t **argv)
{
    if (argc < 2 || GetFullPathNameW(argv[1], CAP, exe, NULL) == 0) {
        fprintf(stderr, "usage: test_desktop PATH\\waypoint.exe\n");
        return 2;
    }
    /* The long form: a runner's TEMP is an 8.3 path, and shortcuts store
       the long one. */
    wchar_t t[CAP], l[CAP];
    GetTempPathW(CAP, t);
    DWORD n = GetLongPathNameW(t, l, CAP);
    swprintf(tmp, CAP, L"%lswpw-desktop-%lu", n > 0 && n < CAP ? l : t,
             (unsigned long)GetCurrentProcessId());
    CreateDirectoryW(tmp, NULL);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    wchar_t d[8][CAP];
    const wchar_t *names[] = {L"watch", L"instance", L"other",  L"flash",
                              L"place", L"install",  L"update", L"update-data"};
    for (int i = 0; i < 8; i++) {
        path(d[i], tmp, names[i]);
        CreateDirectoryW(d[i], NULL); /* --data DIR must exist, as --smoke DIR */
    }
    test_watch(d[0]);
    test_instance(d[1], d[2]);
    test_no_flash(d[3]);
    test_placement(d[4]);
    test_install(d[5], d[0]);
    test_update(d[6], d[7]);

    CoUninitialize();
    CHECK_DONE();
}
