#include "desk.h"

#include <shlobj.h>
#include <stdio.h>
#include <wchar.h>

#define PROP_LO L"waypoint.install.lo"
#define PROP_HI L"waypoint.install.hi"

bool wpw_private_dir(const wchar_t *root, wchar_t *out, size_t cap)
{
    PWSTR base = NULL;
    if (root == NULL &&
        FAILED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, KF_FLAG_CREATE, NULL, &base))) {
        return false;
    }
    const wchar_t *top = root != NULL ? root : base;
    bool ok = wcslen(top) + 10 < cap;
    if (ok) {
        swprintf(out, cap, L"%ls\\Waypoint", top);
    }
    CoTaskMemFree(base);
    return ok;
}

uint64_t wpw_instance_key(const wchar_t *private_dir)
{
    uint64_t h = 1469598103934665603ULL;
    for (const wchar_t *p = private_dir; *p != L'\0'; p++) {
        wchar_t c = (wchar_t)(uintptr_t)CharLowerW((LPWSTR)(uintptr_t)*p);
        h = (h ^ (uint64_t)c) * 1099511628211ULL;
    }
    return h;
}

void wpw_instance_mark(HWND hwnd, uint64_t key)
{
    SetPropW(hwnd, PROP_LO, (HANDLE)(uintptr_t)(uint32_t)key);
    SetPropW(hwnd, PROP_HI, (HANDLE)(uintptr_t)(uint32_t)(key >> 32));
}

typedef struct find_ctx {
    uint64_t key;
    HWND found;
} find_ctx;

static BOOL CALLBACK find_window(HWND hwnd, LPARAM lp)
{
    find_ctx *f = (find_ctx *)lp;
    wchar_t cls[64];
    if (GetClassNameW(hwnd, cls, 64) == 0 || wcscmp(cls, WPW_WINDOW_CLASS) != 0) {
        return TRUE;
    }
    uint64_t k = (uint64_t)(uint32_t)(uintptr_t)GetPropW(hwnd, PROP_LO) |
                 (uint64_t)(uint32_t)(uintptr_t)GetPropW(hwnd, PROP_HI) << 32;
    if (k != f->key) {
        return TRUE;
    }
    f->found = hwnd;
    return FALSE;
}

bool wpw_instance_first(uint64_t key, HANDLE *mutex)
{
    wchar_t name[64];
    swprintf(name, 64, L"Local\\Waypoint-%016llx", (unsigned long long)key);
    HANDLE m = CreateMutexW(NULL, FALSE, name);
    if (m == NULL || GetLastError() != ERROR_ALREADY_EXISTS) {
        /* NULL: no fast path; the lock file of 1.13 still decides. */
        *mutex = m;
        return true;
    }
    CloseHandle(m);
    *mutex = NULL;
    find_ctx f = {key, NULL};
    /* The other process may still be opening the core: its window comes
       with its first screen.  Before any window or event loop of ours
       exists, so ARCH-4 is not affected. */
    for (int i = 0; i < 50 && f.found == NULL; i++) {
        EnumWindows(find_window, (LPARAM)&f);
        if (f.found == NULL) {
            Sleep(100);
        }
    }
    if (f.found != NULL) {
        if (IsIconic(f.found)) {
            ShowWindow(f.found, SW_RESTORE);
        }
        SetForegroundWindow(f.found); /* allowed: the user just started this process */
    }
    return false;
}
