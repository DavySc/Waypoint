#include "desk.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

/* Replaced whole or not at all: a temp file, then a rename. */
static bool write_replace(const wchar_t *path, const char *data, DWORD len)
{
    wchar_t tmp[MAX_PATH + 8];
    if (wcslen(path) + 5 >= MAX_PATH + 8) {
        return false;
    }
    swprintf(tmp, MAX_PATH + 8, L"%ls.new", path);
    HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD wrote = 0;
    bool ok = WriteFile(f, data, len, &wrote, NULL) && wrote == len && FlushFileBuffers(f);
    CloseHandle(f);
    ok = ok && MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) {
        DeleteFileW(tmp);
    }
    return ok;
}

/* At most cap bytes; a longer file counts as damaged. */
static bool read_small(const wchar_t *path, char *out, DWORD cap, DWORD *len)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER size;
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart <= (LONGLONG)cap;
    *len = 0;
    ok = ok && ReadFile(f, out, (DWORD)size.QuadPart, len, NULL) && *len == (DWORD)size.QuadPart;
    CloseHandle(f);
    return ok;
}

void wpw_placement_save(HWND hwnd, const wchar_t *path)
{
    WINDOWPLACEMENT wp;
    memset(&wp, 0, sizeof wp);
    wp.length = sizeof wp;
    if (path == NULL || !GetWindowPlacement(hwnd, &wp)) {
        return;
    }
    const RECT *r = &wp.rcNormalPosition;
    char line[96];
    int max = wp.showCmd == SW_SHOWMAXIMIZED ||
              (wp.showCmd == SW_SHOWMINIMIZED && (wp.flags & WPF_RESTORETOMAXIMIZED));
    int n = snprintf(line, sizeof line, "%ld %ld %ld %ld %d\n", (long)r->left, (long)r->top,
                     (long)(r->right - r->left), (long)(r->bottom - r->top), max);
    if (n > 0 && (size_t)n < sizeof line) {
        write_replace(path, line, (DWORD)n);
    }
}

bool wpw_placement_load(HWND hwnd, const wchar_t *path, int min_w, int min_h, int *show)
{
    char buf[96];
    DWORD len = 0;
    if (path == NULL || !read_small(path, buf, sizeof buf - 1, &len)) {
        return false;
    }
    buf[len] = '\0';
    long x, y, w, h;
    int max;
    char end;
    if (sscanf(buf, "%ld %ld %ld %ld %d%c", &x, &y, &w, &h, &max, &end) != 6 || end != '\n') {
        return false;
    }
    /* MEM-4: numbers from a file are untrusted. */
    if (w < 1 || h < 1 || w > 100000 || h > 100000 || x < -100000 || x > 100000 || y < -100000 ||
        y > 100000 || (max != 0 && max != 1)) {
        return false;
    }
    if (w < min_w) {
        w = min_w;
    }
    if (h < min_h) {
        h = min_h;
    }
    RECT r = {x, y, x + w, y + h};
    /* Workspace and screen coordinates differ by the taskbar at most: a
       monitor that shows the rectangle in either still exists. */
    if (MonitorFromRect(&r, MONITOR_DEFAULTTONULL) == NULL) {
        return false;
    }
    WINDOWPLACEMENT wp;
    memset(&wp, 0, sizeof wp);
    wp.length = sizeof wp;
    if (!GetWindowPlacement(hwnd, &wp)) {
        return false;
    }
    wp.rcNormalPosition = r;
    wp.showCmd = SW_HIDE; /* shown when the first screen arrives */
    wp.flags = 0;
    if (!SetWindowPlacement(hwnd, &wp)) {
        return false;
    }
    *show = max ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
    return true;
}
