/*
 * What fits in the window: from its size and what the user asked to see,
 * which panels are shown, where, and how many day columns.  The design
 * (design/canvas/Desktop.dc.html) is drawn at 1280 and 1600 DIPs wide and
 * says nothing about narrower windows; these rules fill that gap so the
 * app stays a usable to-do list and planner at any size:
 *
 *   1. One main column of at least WPW_COL_MIN_W (plus padding) always shows.
 *   2. The right-hand pane (a task, or the panel's offers) is what the user
 *      is doing now: it stays beside the main column while one column fits
 *      beside it, and the To-do sidebar docks only if it fits beside both,
 *      so the sidebar gives way first.  A pane that does not fit beside
 *      even one column lies over the main column instead.
 *   3. The To-do sidebar stays docked while it fits.  When it does not, it
 *      is hidden, and its button opens it over the main column (a drawer)
 *      instead of turning it off.
 *   4. 3 days shows as many of its days as fit, at least one: 3, 2, 1.
 *
 * Pure arithmetic, no Windows: tested on Linux (tests/test_fit.c).
 */
#ifndef WPW_FIT_H
#define WPW_FIT_H

#include "ui.h"

#include <stdbool.h>

typedef struct wpw_fit_want {
    float w, h;   /* the window's client area, in DIPs */
    bool sidebar; /* the user wants the To-do sidebar docked */
    bool drawer;  /* the user opened it over the main column */
    bool pane;    /* there is a pane to show (a task, or offers) */
    int days;     /* day columns wanted: 1 (Day), 3 (3 days) */
} wpw_fit_want;

typedef enum wpw_side {
    WPW_SIDE_HIDDEN = 0,
    WPW_SIDE_DOCKED,  /* beside the main column, on the left */
    WPW_SIDE_OVERLAY, /* over the main column (drawn last, on top) */
} wpw_side;

typedef struct wpw_fit {
    wpw_side sidebar_mode;
    wpw_side pane_mode;
    wpw_rect sidebar; /* below the top bar; w = 0 when hidden */
    wpw_rect main;    /* the main column, the top bar's width included */
    wpw_rect pane;
    int days;          /* day columns shown, 1..want.days */
    float col_w;       /* width of each, inside main's padding */
    float col_x;       /* left edge of the first */
    bool sidebar_fits; /* docking the sidebar now would keep rule 1 */
} wpw_fit;

/* `top`: height above the panels (the top bar).  Clears want->drawer
   when the sidebar docks, so that it does not spring open over the main
   column when the window narrows again. */
wpw_fit wpw_fit_compute(wpw_fit_want *want, float top);

/* The sidebar button: docked turns it off; hidden for lack of room opens
   or closes the drawer; off turns it on (docked, or the drawer when it
   does not fit).  Changes `want`; lay out again after. */
void wpw_fit_toggle_sidebar(wpw_fit_want *want);

/* The smallest client area, in DIPs, at which rule 1 and the top bar hold. */
enum { WPW_MIN_CLIENT_W = WPW_COL_MIN_W + 2 * WPW_PAD + 60, WPW_MIN_CLIENT_H = 400 };

#endif
