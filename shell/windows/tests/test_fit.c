/* fit.h at every window width from 0 to 3000 DIPs: the rules it states
   hold, nothing lies outside the window, docked panels never cover the
   main column, and widening the window never takes a day column away. */
#include "check.h"
#include "fit.h"

#include <stdbool.h>

static bool inside(wpw_rect r, float w)
{
    return r.w >= 0 && r.x >= 0 && r.x + r.w <= w + 0.01f;
}

static void sweep(bool sidebar, bool drawer, bool pane, int days)
{
    int last_days = 0;
    wpw_side last_side = WPW_SIDE_HIDDEN, last_pane = WPW_SIDE_HIDDEN;
    for (int iw = 0; iw <= 3000; iw++) {
        float w = (float)iw;
        wpw_fit_want want = {w, 700, sidebar, drawer, pane, days};
        wpw_fit f = wpw_fit_compute(&want, WPW_TOPBAR_H);
        CHECK(inside(f.main, w) && inside(f.sidebar, w) && inside(f.pane, w));
        CHECK(f.days >= 1 && f.days <= days);
        if (f.sidebar_mode == last_side && f.pane_mode == last_pane) {
            CHECK(f.days >= last_days); /* wider never shows fewer */
        }
        last_days = f.days;
        last_side = f.sidebar_mode;
        last_pane = f.pane_mode;
        if (w >= WPW_MIN_CLIENT_W) {
            /* Rule 1. */
            CHECK(f.main.w >= WPW_COL_MIN_W + 2 * WPW_PAD);
            CHECK(f.col_w >= WPW_COL_MIN_W - 0.01f);
            float end = f.col_x + f.days * f.col_w + (f.days - 1) * WPW_COL_GAP;
            CHECK(f.col_x >= f.main.x + WPW_PAD - 0.01f);
            CHECK(end <= f.main.x + f.main.w - WPW_PAD + 0.01f);
        }
        if (f.sidebar_mode == WPW_SIDE_DOCKED) {
            CHECK(f.main.x >= f.sidebar.x + f.sidebar.w);
            CHECK(sidebar && !want.drawer);
        }
        if (f.pane_mode == WPW_SIDE_DOCKED) {
            CHECK(f.main.x + f.main.w <= f.pane.x + 0.01f);
        }
        CHECK(pane == (f.pane_mode != WPW_SIDE_HIDDEN));
        /* Rule 2: the sidebar gives way before the pane does. */
        if (f.sidebar_mode == WPW_SIDE_DOCKED && f.pane_mode == WPW_SIDE_OVERLAY) {
            CHECK(w - WPW_PANE_W < WPW_COL_MIN_W + 2 * WPW_PAD); /* not even alone */
        }
        /* Rule 3: wanted and room → docked; wanted, no room, drawer → over. */
        if (sidebar && f.sidebar_fits) {
            CHECK(f.sidebar_mode == WPW_SIDE_DOCKED);
        }
        if (drawer && !f.sidebar_fits) {
            CHECK(f.sidebar_mode == WPW_SIDE_OVERLAY);
        }
        if (days == 1 && f.main.w > WPW_DAY_MAX_W + 2 * WPW_PAD) {
            CHECK(f.col_w == WPW_DAY_MAX_W); /* the Day view's one column */
        }
    }
}

int main(void)
{
    for (int s = 0; s < 2; s++) {
        for (int d = 0; d < 2; d++) {
            for (int p = 0; p < 2; p++) {
                sweep(s, d, p, 1);
                sweep(s, d, p, 3);
            }
        }
    }

    /* The design's own windows: 3 days at 1280 and 1600 with the sidebar. */
    wpw_fit_want want = {1280, 1020, true, false, false, 3};
    wpw_fit f = wpw_fit_compute(&want, WPW_TOPBAR_H);
    CHECK(f.sidebar_mode == WPW_SIDE_DOCKED && f.days == 3 && f.main.x == WPW_SIDEBAR_W);
    want = (wpw_fit_want){1280, 1020, true, false, true, 1}; /* Day, focus pane */
    f = wpw_fit_compute(&want, WPW_TOPBAR_H);
    CHECK(f.sidebar_mode == WPW_SIDE_DOCKED && f.pane_mode == WPW_SIDE_DOCKED);
    CHECK(f.pane.x == 1280 - WPW_PANE_W && f.pane.y == WPW_TOPBAR_H);
    /* Narrower: 3 days drops to 2, then 1, before the sidebar goes. */
    want = (wpw_fit_want){900, 800, true, false, false, 3};
    f = wpw_fit_compute(&want, WPW_TOPBAR_H);
    CHECK(f.sidebar_mode == WPW_SIDE_DOCKED && f.days == 2);
    want.w = 700;
    f = wpw_fit_compute(&want, WPW_TOPBAR_H);
    CHECK(f.sidebar_mode == WPW_SIDE_DOCKED && f.days == 1);
    want.w = 660; /* a column fits beside it, the top bar does not */
    f = wpw_fit_compute(&want, WPW_TOPBAR_H);
    CHECK(f.sidebar_mode == WPW_SIDE_HIDDEN && f.days == 2);
    want.w = 500;
    f = wpw_fit_compute(&want, WPW_TOPBAR_H);
    CHECK(f.sidebar_mode == WPW_SIDE_HIDDEN && f.days == 1 && f.main.w == 500);

    /* The sidebar button at each width. */
    want = (wpw_fit_want){1280, 800, true, false, false, 3};
    wpw_fit_toggle_sidebar(&want);
    CHECK(!want.sidebar && !want.drawer); /* docked → off */
    wpw_fit_toggle_sidebar(&want);
    CHECK(want.sidebar && !want.drawer); /* off → docked */
    want.w = 500;
    f = wpw_fit_compute(&want, WPW_TOPBAR_H);
    CHECK(f.sidebar_mode == WPW_SIDE_HIDDEN);
    wpw_fit_toggle_sidebar(&want);
    f = wpw_fit_compute(&want, WPW_TOPBAR_H);
    CHECK(f.sidebar_mode == WPW_SIDE_OVERLAY && f.sidebar.w == WPW_SIDEBAR_W);
    wpw_fit_toggle_sidebar(&want);
    f = wpw_fit_compute(&want, WPW_TOPBAR_H);
    CHECK(f.sidebar_mode == WPW_SIDE_HIDDEN && want.sidebar); /* drawer closed, still wanted */
    /* An open drawer docks when the window grows, and stays closed after. */
    wpw_fit_toggle_sidebar(&want);
    want.w = 1280;
    f = wpw_fit_compute(&want, WPW_TOPBAR_H);
    CHECK(f.sidebar_mode == WPW_SIDE_DOCKED && !want.drawer);
    want.w = 500;
    f = wpw_fit_compute(&want, WPW_TOPBAR_H);
    CHECK(f.sidebar_mode == WPW_SIDE_HIDDEN);
    /* Off, and no room: the button opens the drawer. */
    want = (wpw_fit_want){400, 800, false, false, false, 1};
    wpw_fit_toggle_sidebar(&want);
    f = wpw_fit_compute(&want, WPW_TOPBAR_H);
    CHECK(f.sidebar_mode == WPW_SIDE_OVERLAY);
    /* Narrower than the sidebar itself: the drawer fills the window. */
    want.w = 250;
    f = wpw_fit_compute(&want, WPW_TOPBAR_H);
    CHECK(f.sidebar.w == 250);
    CHECK_DONE();
}
