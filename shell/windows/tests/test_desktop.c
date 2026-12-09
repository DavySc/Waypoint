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
 * --install, an update while the installed copy runs, and --uninstall. */
#define COBJMACROS
#ifndef UNICODE
#define UNICODE
#endif
#include "check.h"
#include "desk.h"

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

    wchar_t d[6][CAP];
    const wchar_t *names[] = {L"watch", L"instance", L"other", L"flash", L"place", L"install"};
    for (int i = 0; i < 6; i++) {
        path(d[i], tmp, names[i]);
        CreateDirectoryW(d[i], NULL); /* --data DIR must exist, as --smoke DIR */
    }
    test_watch(d[0]);
    test_instance(d[1], d[2]);
    test_no_flash(d[3]);
    test_placement(d[4]);
    test_install(d[5], d[0]);

    CoUninitialize();
    CHECK_DONE();
}
