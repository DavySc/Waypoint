/* startup.h: how long the app takes from its start to its first frame (docs/PERF.md).
   The times, in ms, of four points: the process was created (the loader's work is in the
   first span), wWinMain began, the first screen came from the core, and the first frame
   with it was drawn.  At the first frame one line goes to DIR\startup.log, DIR being the
   app-private folder; the file keeps about the last 64 KiB of lines. */
#ifndef WPW_STARTUP_H
#define WPW_STARTUP_H

#include <stdbool.h>
#include <stddef.h>
#include <wchar.h>

typedef enum { WPW_START_MAIN, WPW_START_SCREEN, WPW_START_FRAME } wpw_start_point;

/* Notes the time of `point`; the first call for each point counts.  At WPW_START_FRAME
   (after WPW_START_SCREEN) it writes the line once, to `dir`\startup.log when dir is not
   NULL, and copies it to `line` (cap wide chars) when line is not NULL; it returns true
   then and false at every other call. */
bool wpw_startup_mark(wpw_start_point point, const wchar_t *dir, const char *release, wchar_t *line,
                      size_t cap);

#endif
