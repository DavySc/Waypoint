/*
 * The four interfaces of waypoint.h on POSIX files (Android's bionic, and
 * Linux for the checks).  The Android shell's counterpart of
 * shell/windows/src/host_win.c.
 *
 * App-private storage is one directory (`dir`, the app's files directory on
 * Android): each key of waypoint.h is a file of that name, written whole
 * through a temporary file and a rename, the lock is a file `lock` held
 * with flock(), and the cache is `cache.sqlite3`.  The default folder of
 * 1.1 is `<dir>/logs` unless the caller names another.
 *
 * Every function is called on the core thread only (STYLE.md CONV-12).
 */
#ifndef WPA_HOST_POSIX_H
#define WPA_HOST_POSIX_H

#include "waypoint.h"

typedef struct wpa_host wpa_host;

/* Fills `host` with the interfaces; NULL when memory ran out or a path is
   too long.  `default_folder` NULL means `<dir>/logs`.  The texts are
   copied. */
wpa_host *wpa_host_init(wp_host *host, const char *dir, const char *default_folder);
/* Releases the lock.  Accepts NULL. */
void wpa_host_free(wpa_host *h);

/* Milliseconds from now until the local date next changes (for the core
   thread, shell/windows/src/core_thread.h). */
int64_t wpa_host_ms_to_next_date(void *ctx);

/* The folder to watch for changes (1.8): the one the core last listed
   whole, or NULL before the first list.  For the core thread's
   `watch_folder` (shell/windows/src/core_thread.h); valid until the next
   call on the host. */
const char *wpa_host_watch_folder(void *ctx);
/* 12.1: `len` bytes into the file `where`, made or replaced whole (a
   temporary file beside it, then a rename); true when all were written.
   For the core thread's `write_file`. */
bool wpa_host_write_file(void *ctx, const char *where, const char *data, size_t len);

#endif
