/*
 * Drag and drop on the desktop, with no Windows in it (tested on Linux,
 * tests/test_drag.c).
 *
 * spec/SPEC.md 3.6: a task is put somewhere "by dragging the card onto a
 * target, wherever the design canvas shows the card and the target on one
 * screen" (a part of a day shown, or the To-do list), "where it is dropped
 * at a position": before a card of the target, or at its end.  So a drop
 * also orders tasks by hand inside a part or a To-do group; the core
 * decides what the position means (tasks with a start time keep the
 * order by start, a drop never changes the priority).  A drop posts
 * WPW_ACT_DROP_ON_DAY or WPW_ACT_DROP_ON_TODO with the card it lands
 * before; Undo is whatever the core offers for it (7, U3).  3.8: a step
 * of the task view moves to "before step s" or "at the end"
 * (WPW_ACT_MOVE_STEP).
 *
 * ui.c lists the sources and drops while it lays out a screen
 * (wpw_layout.sources, .drops); main.c feeds the mouse in here.  A press
 * on a source does not click at once: the click happens at the release if
 * the mouse did not move past the drag distance, so a card still opens
 * its task view with one click.
 */
#ifndef WPW_DRAG_H
#define WPW_DRAG_H

#include "ui.h"

/* How far, in DIPs, the mouse moves with the button down before a press
   becomes a drag, when the system gives no distance. */
#define WPW_DRAG_DISTANCE 4.0f

/* The button went down at (x, y).  True when that is on a source and no
   other control of it is there (a tick or a note wins), so the drag waits
   for the mouse; false: click at once, as without drag and drop. */
bool wpw_drag_press(wpw_drag *d, const wpw_layout *l, float x, float y);

/* The mouse moved to (x, y) with the button down.  True when the screen
   must be drawn again: the drag began (the caller captures the mouse) or
   goes on.  `distance` in DIPs, per axis. */
bool wpw_drag_move(wpw_drag *d, float x, float y, float distance);

/* What the release means. */
typedef enum wpw_drag_end {
    WPW_DRAG_END_NONE = 0, /* no press was waiting */
    WPW_DRAG_END_CLICK,    /* never dragged: click at the press point */
    WPW_DRAG_END_DROP,     /* post l->drop_action */
    WPW_DRAG_END_CANCEL,   /* dragged, but onto no place that changes anything */
} wpw_drag_end;

/* The button went up; `l` is laid out with the drag as it is now.  The
   drag ends either way. */
wpw_drag_end wpw_drag_release(wpw_drag *d, const wpw_layout *l);

/* Esc, a lost capture, a dragged item gone from the screen. */
void wpw_drag_cancel(wpw_drag *d);

/* Called by wpw_layout_build at its end, and by main.c on every move of a
   drag instead of a whole layout: drops the overlay of the last call,
   finds the drop under the cursor (drop_ok, drop_action, drag_lost) and
   draws the highlight, the gap of the source and the ghost on top. */
void wpw_drag_overlay(wpw_layout *l, const wpw_drag *d);

#endif
