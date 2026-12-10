/*
 * What a desktop app does around its window (UI thread only, Windows only):
 *
 *   watch.c      wait for changes in the shared folder (SPEC 1.8)
 *   instance.c   a second launch brings the running window forward (1.13)
 *   placement.c  the window's place and size, kept between runs (1.2)
 *   install.c    --install / --uninstall: Start Menu, Startup, updates
 *   updater.c    finds, downloads, checks and swaps in a newer build
 *
 * None of it calls the core or the core thread (tools/thread_check.py).
 */
#ifndef WPW_DESK_H
#define WPW_DESK_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>

#include <stdbool.h>
#include <stdint.h>

/* The window class (main.c registers it; a second process looks for it). */
#define WPW_WINDOW_CLASS L"WaypointWindow"
/* The taskbar groups and pins by this id, not by the exe's path. */
#define WPW_AUMID L"DavySc.Waypoint"

/* Test hooks, answered by the window procedure (tests/test_desktop.c). */
#define WPW_MSG_TEST_PASSES (WM_APP + 2)  /* folder-change passes posted so far */
#define WPW_MSG_TEST_RESTART (WM_APP + 3) /* as a click on the update toast's Restart */

/* ---- watch.c ------------------------------------------------------------- */

typedef struct wpw_watch {
    HANDLE handle;   /* a change notification, or NULL */
    wchar_t *folder; /* the folder it watches (or failed to), or NULL */
} wpw_watch;

/* Watches `folder_utf8` (WTF-8), unless it already watches that folder
   (compared case-insensitively, WIN-6).  NULL keeps what it has.  When
   the folder cannot be watched, handle stays NULL: the 30-second pass
   still runs (1.8). */
void wpw_watch_arm(wpw_watch *w, const char *folder_utf8);
/* After the handle was signalled: asks for the next change.  When that
   fails the watch is dropped, and the next screen arms it again. */
void wpw_watch_next(wpw_watch *w);
void wpw_watch_free(wpw_watch *w);

/* ---- instance.c ---------------------------------------------------------- */

/* App-private storage: ROOT\Waypoint, or %LOCALAPPDATA%\Waypoint when
   root is NULL (as host_win.c).  False when it does not fit. */
bool wpw_private_dir(const wchar_t *root, wchar_t *out, size_t cap);
/* FNV-1a over the app-private directory, case-folded (WIN-6). */
uint64_t wpw_instance_key(const wchar_t *private_dir);
/* True: this process goes on, and holds *mutex for its whole life.
   False: another process of this install runs; its window was brought
   forward (SPEC 1.13). */
bool wpw_instance_first(uint64_t key, HANDLE *mutex);
/* The first process marks its window, so that a second one finds it. */
void wpw_instance_mark(HWND hwnd, uint64_t key);

/* ---- placement.c --------------------------------------------------------- */

/* Writes "x y w h maximized\n" (the normal rectangle, workspace
   coordinates) to `path`, replacing it whole. */
void wpw_placement_save(HWND hwnd, const wchar_t *path);
/* Puts the saved place on the hidden window.  *show gets SW_SHOWNORMAL or
   SW_SHOWMAXIMIZED.  False (the default place stays) when there is none,
   it is damaged, or no monitor shows it.  A size below min_w x min_h
   (pixels, the window's minimum) is raised to it. */
bool wpw_placement_load(HWND hwnd, const wchar_t *path, int min_w, int min_h, int *show);

/* ---- install.c ----------------------------------------------------------- */

/* --install or --uninstall.  `root` is NULL for the real folders, or the
   hidden --install-root DIR of the tests: then DIR\Programs (the exe),
   DIR\StartMenu and DIR\Startup, and a report in DIR\install.log instead
   of a message box.  Returns the exit code. */
int wpw_install(const wchar_t *root);
int wpw_uninstall(const wchar_t *root);
/* At start: deletes the Waypoint.old.exe an update left beside this exe. */
void wpw_install_cleanup(void);
/* Puts `source` at `target` (moved, or copied), also while `target` runs:
   a running exe cannot be overwritten but can be renamed, so it becomes
   `old` first, and comes back when the new one cannot be put there. */
bool wpw_install_replace(const wchar_t *target, const wchar_t *old, const wchar_t *source,
                         bool move);
/* `exe`'s folder\Waypoint.old.exe into out (1024 wide characters). */
bool wpw_install_old_beside(const wchar_t *exe, wchar_t *out);

/* ---- updater.c ----------------------------------------------------------- */

/* Exit codes of `Waypoint.exe --probe` (a downloaded exe starts) and of
   the update check, `Waypoint.exe --update-fetch DIR --as TAG`. */
#define WPW_PROBE_EXIT 0x5750        /* "WP" */
#define WPW_UPDATE_EXIT_NONE 0x574E  /* nothing newer */
#define WPW_UPDATE_EXIT_READY 0x5752 /* DIR holds a newer build, checked */
#define WPW_UPDATE_EXIT_FAILED 1     /* see DIR\update.log */

/* The update check, in a process of its own (ARCH-4: its network calls
   block).  `own` is the running build's release tag.  Returns the exit
   code. */
int wpw_update_fetch(const wchar_t *dir, const char *own);
/* Starts that process; its handle, or NULL. */
HANDLE wpw_update_spawn(const wchar_t *dir, const char *own);
/* When DIR holds a checked build newer than `own`: puts it in place of the
   running exe, whose path goes to `exe` (1024 wide characters), and true.
   A download that is not newer or no longer matches its SHA-256 is
   deleted. */
bool wpw_update_apply(const wchar_t *dir, const char *own, wchar_t *exe);
/* Starts `exe` with `args` (may be empty), as the user started this one. */
bool wpw_update_launch(const wchar_t *exe, const wchar_t *args);

#endif
