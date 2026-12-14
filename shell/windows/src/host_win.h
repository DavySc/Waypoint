/*
 * The four interfaces of the core (waypoint.h, HARNESS.md layer 1) on
 * Windows.  Their functions run on the core thread only; the UI thread
 * calls wpw_host_win_init before it starts that thread, and nothing after.
 *
 * App-private storage (SPEC 1.2) is %LOCALAPPDATA%\Waypoint: one file per
 * key ("install id", "folder", "snooze"), the lock file "lock" (1.13), the
 * cache "cache.sqlite3" (1.5) and the default folder "logs" (1.1).
 */
#ifndef WPW_HOST_WIN_H
#define WPW_HOST_WIN_H

#include "waypoint.h"

typedef struct wpw_host_win wpw_host_win;

/* Fills `*host`.  `root` is where the Waypoint folder goes: NULL for
   %LOCALAPPDATA% (--smoke passes its own folder, so a smoke run never
   touches the user's data).  NULL when ROOT\Waypoint cannot be made. */
wpw_host_win *wpw_host_win_init(wp_host *host, const wchar_t *root);
/* After the core thread ended: releases the lock file. */
void wpw_host_win_free(wpw_host_win *h);

/* Milliseconds until the local date changes (the core thread's timer). */
int64_t wpw_host_win_ms_to_next_date(void *ctx);
/* The folder the core last listed, or NULL (the core thread's
   watch_folder: SPEC 1.8, the UI thread watches it). */
const char *wpw_host_win_watch_folder(void *ctx);
/* 12.1: `len` bytes into the file `where` (WTF-8), made or replaced; true
   when all were written and flushed (the core thread's write_file). */
bool wpw_host_win_write_file(void *ctx, const char *where, const char *data, size_t len);

#endif
