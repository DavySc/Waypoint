/* startup.c: see startup.h. */
#include "startup.h"

#include <stdio.h>
#include <windows.h>

enum { WPW_MARKS = 3, LOG_CAP = 64 * 1024 };

static LARGE_INTEGER at[WPW_MARKS];
static bool seen[WPW_MARKS];
static double created_ms = -1.0; /* the process's creation, ms before WPW_START_MAIN */
static bool written;

static double ms_between(LARGE_INTEGER a, LARGE_INTEGER b)
{
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return (double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)f.QuadPart;
}

/* How long ago the process was created, by the system clock (100 ns units). */
static double since_created(void)
{
    FILETIME created, exited, kernel, user, now;
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
        return -1.0;
    }
    GetSystemTimePreciseAsFileTime(&now);
    unsigned long long c =
        ((unsigned long long)created.dwHighDateTime << 32) | created.dwLowDateTime;
    unsigned long long n = ((unsigned long long)now.dwHighDateTime << 32) | now.dwLowDateTime;
    return n >= c ? (double)(n - c) / 10000.0 : -1.0;
}

static void append(const wchar_t *dir, const wchar_t *line)
{
    wchar_t path[MAX_PATH + 32], old[MAX_PATH + 32];
    swprintf(path, sizeof path / sizeof path[0], L"%ls\\startup.log", dir);
    swprintf(old, sizeof old / sizeof old[0], L"%ls\\startup.old.log", dir);
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (GetFileAttributesExW(path, GetFileExInfoStandard, &a) &&
        (a.nFileSizeHigh != 0 || a.nFileSizeLow > LOG_CAP)) {
        MoveFileExW(path, old, MOVEFILE_REPLACE_EXISTING);
    }
    FILE *f = _wfopen(path, L"a");
    if (f != NULL) {
        char utf8[512];
        int n = WideCharToMultiByte(CP_UTF8, 0, line, -1, utf8, (int)sizeof utf8, NULL, NULL);
        if (n > 0) {
            fputs(utf8, f);
        }
        fclose(f);
    }
}

bool wpw_startup_mark(wpw_start_point point, const wchar_t *dir, const char *release, wchar_t *line,
                      size_t cap)
{
    if ((int)point < 0 || (int)point >= WPW_MARKS || seen[point]) {
        return false;
    }
    seen[point] = true;
    QueryPerformanceCounter(&at[point]);
    if (point == WPW_START_MAIN) {
        created_ms = since_created();
    }
    if (point != WPW_START_FRAME || !seen[WPW_START_MAIN] || !seen[WPW_START_SCREEN] || written) {
        return false;
    }
    written = true;
    SYSTEMTIME t;
    GetSystemTime(&t);
    double screen = ms_between(at[WPW_START_MAIN], at[WPW_START_SCREEN]);
    double frame = ms_between(at[WPW_START_SCREEN], at[WPW_START_FRAME]);
    double total = (created_ms >= 0.0 ? created_ms : 0.0) + screen + frame;
    wchar_t tag[64] = L"dev";
    if (release != NULL && release[0] != '\0' &&
        MultiByteToWideChar(CP_UTF8, 0, release, -1, tag, 64) == 0) {
        wcscpy_s(tag, 64, L"?");
    }
    wchar_t text[256];
    swprintf(text, sizeof text / sizeof text[0],
             L"%04u-%02u-%02uT%02u:%02u:%02uZ %ls loader %.1f ms, to first screen %.1f ms, "
             L"to first frame %.1f ms, total %.1f ms\n",
             t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, tag, created_ms, screen,
             frame, total);
    if (dir != NULL && dir[0] != L'\0') {
        append(dir, text);
    }
    if (line != NULL && cap > 0) {
        swprintf(line, cap, L"%ls", text);
    }
    return true;
}
