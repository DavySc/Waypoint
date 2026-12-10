/*
 * --install and --uninstall.  Waypoint ships as a zip; --install puts the
 * running exe at a stable path, %LOCALAPPDATA%\Programs\Waypoint\Waypoint.exe,
 * outside the data directory %LOCALAPPDATA%\Waypoint, and makes a Start
 * Menu and a Startup shortcut to it, with the app's AppUserModelID so a
 * pinned taskbar button keeps working.  Running --install from a newer zip
 * updates: a running exe cannot be overwritten but can be renamed, so the
 * old one becomes Waypoint.old.exe, deleted at the next start.  The
 * updater (updater.c) swaps its download in the same way.
 * --uninstall removes the shortcuts and the exe and never touches the
 * app-private directory, which holds the user's data (SPEC 1.1).
 */
#define COBJMACROS
#include "desk.h"

#include <objbase.h>
#include <propidl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define PATH_CAP 1024

/* PKEY_AppUserModel_ID, spelled out: MinGW and MSVC differ in what links it. */
static const PROPERTYKEY aumid_key = {
    {0x9F4C2855, 0x9F79, 0x4B39, {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}}, 5};

typedef struct paths {
    wchar_t dir[PATH_CAP];     /* ...\Programs\Waypoint */
    wchar_t exe[PATH_CAP];     /* ...\Programs\Waypoint\Waypoint.exe */
    wchar_t old[PATH_CAP];     /* ...\Programs\Waypoint\Waypoint.old.exe */
    wchar_t menu[PATH_CAP];    /* Start Menu\Programs\Waypoint.lnk */
    wchar_t startup[PATH_CAP]; /* Startup\Waypoint.lnk */
    wchar_t log[PATH_CAP];     /* --install-root only: DIR\install.log */
} paths;

static bool known(const KNOWNFOLDERID *id, wchar_t *out)
{
    PWSTR p = NULL;
    if (FAILED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, NULL, &p))) {
        return false;
    }
    bool ok = wcslen(p) + 1 < PATH_CAP;
    if (ok) {
        wcscpy(out, p);
    }
    CoTaskMemFree(p);
    return ok;
}

static bool fill(wchar_t *out, const wchar_t *base, const wchar_t *tail)
{
    int n = swprintf(out, PATH_CAP, L"%ls\\%ls", base, tail);
    return n > 0 && n < PATH_CAP;
}

static bool get_paths(const wchar_t *root, paths *p)
{
    wchar_t programs[PATH_CAP], menu[PATH_CAP], startup[PATH_CAP];
    memset(p, 0, sizeof *p);
    if (root != NULL) {
        bool ok = fill(programs, root, L"Programs") && fill(menu, root, L"StartMenu") &&
                  fill(startup, root, L"Startup") && fill(p->log, root, L"install.log");
        if (!ok) {
            return false;
        }
        CreateDirectoryW(root, NULL);
        CreateDirectoryW(programs, NULL);
        CreateDirectoryW(menu, NULL);
        CreateDirectoryW(startup, NULL);
    } else if (!known(&FOLDERID_UserProgramFiles, programs) || !known(&FOLDERID_Programs, menu) ||
               !known(&FOLDERID_Startup, startup)) {
        return false;
    }
    return fill(p->dir, programs, L"Waypoint") && fill(p->exe, p->dir, L"Waypoint.exe") &&
           fill(p->old, p->dir, L"Waypoint.old.exe") && fill(p->menu, menu, L"Waypoint.lnk") &&
           fill(p->startup, startup, L"Waypoint.lnk");
}

static bool self_path(wchar_t *out)
{
    DWORD n = GetModuleFileNameW(NULL, out, PATH_CAP);
    return n > 0 && n < PATH_CAP;
}

static bool same_file(const wchar_t *a, const wchar_t *b)
{
    wchar_t fa[PATH_CAP], fb[PATH_CAP];
    DWORD na = GetFullPathNameW(a, PATH_CAP, fa, NULL);
    DWORD nb = GetFullPathNameW(b, PATH_CAP, fb, NULL);
    return na > 0 && na < PATH_CAP && nb > 0 && nb < PATH_CAP &&
           CompareStringOrdinal(fa, -1, fb, -1, TRUE) == CSTR_EQUAL;
}

/* The report: a message box, or under --install-root a log line. */
static int report(const paths *p, bool ok, const wchar_t *text)
{
    if (p->log[0] != L'\0') {
        FILE *f = _wfopen(p->log, L"a, ccs=UTF-8");
        if (f != NULL) {
            fwprintf(f, L"%ls: %ls\n", ok ? L"ok" : L"failed", text);
            fclose(f);
        }
    } else {
        MessageBoxW(NULL, text, L"Waypoint", MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
    }
    return ok ? 0 : 1;
}

static int failed(const paths *p, const wchar_t *what, const wchar_t *path)
{
    wchar_t text[3 * PATH_CAP];
    swprintf(text, sizeof text / sizeof text[0], L"%ls:\n%ls\n(error %lu)", what, path,
             (unsigned long)GetLastError());
    return report(p, false, text);
}

/* A shortcut at `lnk` to `exe`, with the app's id. */
static bool make_link(const wchar_t *lnk, const wchar_t *exe, const wchar_t *dir)
{
    IShellLinkW *sl = NULL;
    IPropertyStore *ps = NULL;
    IPersistFile *pf = NULL;
    bool ok = false;
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW,
                                (void **)&sl))) {
        return false;
    }
    IShellLinkW_SetPath(sl, exe);
    IShellLinkW_SetWorkingDirectory(sl, dir);
    IShellLinkW_SetIconLocation(sl, exe, 0);
    IShellLinkW_SetDescription(sl, L"Waypoint");
    bool id = false;
    if (SUCCEEDED(IShellLinkW_QueryInterface(sl, &IID_IPropertyStore, (void **)&ps))) {
        PROPVARIANT pv;
        PropVariantInit(&pv);
        size_t n = (wcslen(WPW_AUMID) + 1) * sizeof(wchar_t);
        pv.pwszVal = CoTaskMemAlloc(n);
        if (pv.pwszVal != NULL) {
            pv.vt = VT_LPWSTR;
            memcpy(pv.pwszVal, WPW_AUMID, n);
            id = SUCCEEDED(IPropertyStore_SetValue(ps, &aumid_key, &pv)) &&
                 SUCCEEDED(IPropertyStore_Commit(ps));
            PropVariantClear(&pv);
        }
        IPropertyStore_Release(ps);
    }
    if (id && SUCCEEDED(IShellLinkW_QueryInterface(sl, &IID_IPersistFile, (void **)&pf))) {
        ok = SUCCEEDED(IPersistFile_Save(pf, lnk, TRUE));
        IPersistFile_Release(pf);
    }
    IShellLinkW_Release(sl);
    if (ok) {
        SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSH, lnk, NULL);
    }
    return ok;
}

bool wpw_install_replace(const wchar_t *target, const wchar_t *old, const wchar_t *source,
                         bool move)
{
    bool renamed = false;
    if (GetFileAttributesW(target) != INVALID_FILE_ATTRIBUTES) {
        DeleteFileW(old); /* a leftover of an earlier update; may still run */
        if (!MoveFileExW(target, old, MOVEFILE_REPLACE_EXISTING)) {
            return false;
        }
        renamed = true;
    }
    bool ok = move ? MoveFileExW(source, target, MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH)
                   : CopyFileW(source, target, FALSE);
    if (!ok && renamed) {
        MoveFileExW(old, target, 0); /* put the old one back */
    }
    return ok;
}

/* Puts this exe at p->exe, also while an older copy runs from there. */
static bool put_exe(const wchar_t *self, const paths *p, bool *updated)
{
    *updated = false;
    if (same_file(self, p->exe)) {
        return true; /* --install from the installed copy: only the shortcuts */
    }
    *updated = GetFileAttributesW(p->exe) != INVALID_FILE_ATTRIBUTES;
    return wpw_install_replace(p->exe, p->old, self, false);
}

int wpw_install(const wchar_t *root)
{
    paths p;
    wchar_t self[PATH_CAP];
    if (!get_paths(root, &p) || !self_path(self)) {
        memset(&p, 0, sizeof p);
        return report(&p, false, L"Cannot find the folders to install into.");
    }
    if (!CreateDirectoryW(p.dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
        return failed(&p, L"Cannot create the folder", p.dir);
    }
    bool updated = false;
    if (!put_exe(self, &p, &updated)) {
        return failed(&p, L"Cannot copy Waypoint to", p.exe);
    }
    if (!make_link(p.menu, p.exe, p.dir)) {
        return failed(&p, L"Cannot make the Start Menu shortcut", p.menu);
    }
    if (!make_link(p.startup, p.exe, p.dir)) {
        return failed(&p, L"Cannot make the Startup shortcut", p.startup);
    }
    wchar_t text[5 * PATH_CAP];
    swprintf(
        text, sizeof text / sizeof text[0],
        L"Waypoint is installed%ls.\n\nProgram: %ls\nStart Menu: %ls\nStarts at sign-in: %ls%ls",
        updated ? L" (updated)" : L"", p.exe, p.menu, p.startup,
        updated ? L"\n\nIf Waypoint is open, close it and start it again to use the new version."
                : L"");
    return report(&p, true, text);
}

static bool remove_file(const wchar_t *path)
{
    return DeleteFileW(path) || GetLastError() == ERROR_FILE_NOT_FOUND ||
           GetLastError() == ERROR_PATH_NOT_FOUND;
}

int wpw_uninstall(const wchar_t *root)
{
    paths p;
    wchar_t self[PATH_CAP];
    if (!get_paths(root, &p) || !self_path(self)) {
        memset(&p, 0, sizeof p);
        return report(&p, false, L"Cannot find the folders Waypoint was installed into.");
    }
    if (!remove_file(p.startup)) {
        return failed(&p, L"Cannot remove the Startup shortcut", p.startup);
    }
    if (!remove_file(p.menu)) {
        return failed(&p, L"Cannot remove the Start Menu shortcut", p.menu);
    }
    remove_file(p.old);
    const wchar_t *left = L"";
    if (same_file(self, p.exe)) {
        /* This process runs from there: it can only rename itself. */
        if (!MoveFileExW(p.exe, p.old, MOVEFILE_REPLACE_EXISTING)) {
            return failed(&p, L"Cannot remove", p.exe);
        }
        left = p.old;
    } else if (!remove_file(p.exe)) {
        return failed(&p, L"Cannot remove Waypoint (close it first)", p.exe);
    }
    RemoveDirectoryW(p.dir); /* only when empty */
    wchar_t data[PATH_CAP] = L"";
    wpw_private_dir(NULL, data, PATH_CAP);
    wchar_t text[4 * PATH_CAP];
    swprintf(text, sizeof text / sizeof text[0],
             L"Waypoint is uninstalled.%ls%ls\n\nYour data was not touched. It stays in:\n%ls\n"
             L"and in the folder chosen in Settings.",
             left[0] != L'\0' ? L"\n\nYou can delete this file once Waypoint is closed:\n" : L"",
             left, root != NULL ? root : data);
    return report(&p, true, text);
}

bool wpw_install_old_beside(const wchar_t *exe, wchar_t *out)
{
    const wchar_t *slash = wcsrchr(exe, L'\\');
    if (slash == NULL) {
        return false;
    }
    int n = swprintf(out, PATH_CAP, L"%.*ls\\Waypoint.old.exe", (int)(slash - exe), exe);
    return n > 0 && n < PATH_CAP;
}

void wpw_install_cleanup(void)
{
    wchar_t self[PATH_CAP], old[PATH_CAP];
    if (self_path(self) && wpw_install_old_beside(self, old)) {
        DeleteFileW(old); /* fails while the old one still runs: next time */
    }
}
