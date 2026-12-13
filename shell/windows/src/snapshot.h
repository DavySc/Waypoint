/*
 * A screen the UI thread can keep.  The core's wp_screen and every text in
 * it stay valid only until the next call on the core (waypoint.h), and the
 * core thread makes the next call while the UI thread still draws.  So the
 * core thread copies each screen, with all it points to, into one block
 * that the UI thread then owns (STYLE.md CONV-12, ARCH-3 item 2).
 */
#ifndef WPW_SNAPSHOT_H
#define WPW_SNAPSHOT_H

#include "waypoint.h"

typedef struct wpw_snapshot {
    /* The sequence number of the last action the core applied before
       this screen (bridge.h).  The UI thread compares it with the last it
       sent to know whether input had to wait (waypoint.h, wp_field_changed). */
    uint64_t seq;
    /* WP_OK while the core runs.  Otherwise the app must end
       (WP_EXIT_*); `exit_message` is then the text to show first, or
       NULL, and `screen` is all zero. */
    wp_status status;
    const char *exit_message;
    wp_screen screen;
    /* The folder the core last listed (the shared folder, 1.1): the UI
       thread watches it for changes (1.8).  NULL when not known. */
    const char *watch_folder;
    /* 12.1: the sequence number of the last WPW_ACT_EXPORT the core
       thread carried out (0: none yet), and whether its file was written
       whole.  Every later screen carries the same two. */
    uint64_t export_seq;
    bool export_ok;
} wpw_snapshot;

/* A copy of `screen` in one allocation, or NULL when memory ran out. */
wpw_snapshot *wpw_snapshot_copy(const wp_screen *screen, uint64_t seq);
/* The same, with `watch_folder` (copied into the block; may be NULL). */
wpw_snapshot *wpw_snapshot_copy_watch(const wp_screen *screen, uint64_t seq,
                                      const char *watch_folder);
/* A snapshot that says the app must end with `status`. */
wpw_snapshot *wpw_snapshot_exit(wp_status status, const char *message, uint64_t seq);
/* Accepts NULL. */
void wpw_snapshot_free(wpw_snapshot *snapshot);

#endif
