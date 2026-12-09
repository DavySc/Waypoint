#include "desk.h"

#include <stdlib.h>

static wchar_t *to_wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = n > 0 ? malloc((size_t)n * sizeof *w) : NULL;
    if (w != NULL && MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) != n) {
        free(w);
        w = NULL;
    }
    return w;
}

static void drop(wpw_watch *w)
{
    if (w->handle != NULL) {
        FindCloseChangeNotification(w->handle);
        w->handle = NULL;
    }
}

void wpw_watch_arm(wpw_watch *w, const char *folder_utf8)
{
    if (folder_utf8 == NULL) {
        return;
    }
    wchar_t *f = to_wide(folder_utf8);
    if (f == NULL) {
        return;
    }
    if (w->folder != NULL && CompareStringOrdinal(w->folder, -1, f, -1, TRUE) == CSTR_EQUAL) {
        free(f);
        return; /* the same folder; a dropped watch is armed again below */
    }
    drop(w);
    free(w->folder);
    w->folder = f;
    HANDLE h = FindFirstChangeNotificationW(f, FALSE,
                                            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE |
                                                FILE_NOTIFY_CHANGE_LAST_WRITE);
    w->handle = h != INVALID_HANDLE_VALUE ? h : NULL;
}

void wpw_watch_next(wpw_watch *w)
{
    if (w->handle != NULL && !FindNextChangeNotification(w->handle)) {
        drop(w);
        free(w->folder);
        w->folder = NULL; /* so that the next screen arms it again */
    }
}

void wpw_watch_free(wpw_watch *w)
{
    drop(w);
    free(w->folder);
    w->folder = NULL;
}
