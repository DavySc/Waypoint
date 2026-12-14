/*
 * The core thread (STYLE.md CONV-12): the only thread that calls the core.
 * It opens the core, applies the actions of the bridge one at a time, runs
 * the timed calls of waypoint.h (30 seconds after a read pass, the
 * screen's next_change, a change of the local date), and after each
 * round puts a copy of the screen in the bridge.  It calls nothing of the
 * UI; the UI calls nothing of it but wpw_core_thread_start and _join
 * (ARCH-3 item 5, tools/thread_check.py).
 */
#ifndef WPW_CORE_THREAD_H
#define WPW_CORE_THREAD_H

#include "bridge.h"
#include "plat_thread.h"
#include "waypoint.h"

typedef struct wpw_core_thread {
    /* Given by the caller before start; the host is used only on the
       core thread from then on. */
    wp_host host;
    wpw_bridge *bridge;
    /* Milliseconds from now until the local date next changes. */
    int64_t (*ms_to_next_date)(void *ctx);
    /* The folder the host last listed, for the UI's watch (1.8): read on
       the core thread before each screen.  May be NULL, and may return NULL. */
    const char *(*watch_folder)(void *ctx);
    /* 12.1: writes `len` bytes to the file `where` (as WPW_ACT_EXPORT
       carries it), replacing it; true when all were written.  May be NULL:
       every export then fails. */
    bool (*write_file)(void *ctx, const char *where, const char *data, size_t len);
    /* 1.15: the device's name as the system gives it (WTF-8, NUL ended),
       given to the core after each wp_open; empty: none is given. */
    char device_name[256];
    void *ctx;
    wpw_thread thread;
} wpw_core_thread;

bool wpw_core_thread_start(wpw_core_thread *t);
/* After posting WPW_ACT_QUIT: waits until the thread closed the core and
   ended. */
void wpw_core_thread_join(wpw_core_thread *t);

/* The call of waypoint.h that `action` stands for.  Exposed for tests. */
wp_status wpw_core_apply(wp_core *core, const wpw_action *action);

#endif
