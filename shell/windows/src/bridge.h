/*
 * The two queues between the UI thread and the core thread (STYLE.md
 * CONV-12; the ARCH-3 contract is in shell/windows/README.md, and the
 * model of these queues in shell/windows/model/ShellQueues.tla).
 *
 * - Actions: the UI thread posts, the core thread takes, first in first
 *   out.  Each posted action gets the next sequence number, from 1.
 * - Screens: the core thread puts its newest snapshot; the UI thread
 *   takes it.  A screen not yet taken is replaced by a newer one, since
 *   only the newest is drawn.  After putting, the core thread calls
 *   `wake_ui`, which must only post a message to the UI's event loop
 *   (ARCH-3 item 4).
 *
 * These are the only functions both threads call, and the only code that
 * takes a lock (ARCH-3 item 3).
 */
#ifndef WPW_BRIDGE_H
#define WPW_BRIDGE_H

#include "action.h"
#include "snapshot.h"

typedef struct wpw_bridge wpw_bridge;

wpw_bridge *wpw_bridge_new(void (*wake_ui)(void *ctx), void *ctx);
/* Frees what is left in both queues.  Only after the core thread ended. */
void wpw_bridge_free(wpw_bridge *bridge);

/* UI thread.  Moves `*action` (and its texts) into the queue and returns
   its sequence number, or 0 when memory ran out (the texts are then
   freed).  `*action` is zeroed either way. */
uint64_t wpw_bridge_post(wpw_bridge *bridge, wpw_action *action);
/* UI thread.  The newest screen, or NULL when none came since the last
   take.  The caller owns it. */
wpw_snapshot *wpw_bridge_take_screen(wpw_bridge *bridge);

/* Core thread.  Waits until an action is queued, or `timeout_ms` passed
   (< 0: no limit).  True with the oldest action moved to `*out` and its
   number in `*seq`; false on timeout. */
bool wpw_bridge_next(wpw_bridge *bridge, int64_t timeout_ms, wpw_action *out, uint64_t *seq);
/* Core thread.  Takes ownership of `snapshot` (NULL: nothing). */
void wpw_bridge_put_screen(wpw_bridge *bridge, wpw_snapshot *snapshot);

#endif
