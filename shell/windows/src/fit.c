/* fit.h: what fits in the window. */
#include "fit.h"

static float main_min(void)
{
    return (float)(WPW_COL_MIN_W + 2 * WPW_PAD);
}

wpw_fit wpw_fit_compute(wpw_fit_want *want, float top)
{
    wpw_fit f = {0};
    float w = want->w > 0 ? want->w : 0;
    float h = want->h > top ? want->h - top : 0;
    bool side = want->sidebar;
    bool pane = want->pane;

    /* Rule 2: the pane docks if it fits beside one column; the sidebar
       then only if it fits beside both, so it gives way first. */
    if (pane && w - WPW_PANE_W < main_min()) {
        pane = false;
        f.pane_mode = WPW_SIDE_OVERLAY;
    } else if (pane) {
        f.pane_mode = WPW_SIDE_DOCKED;
    }
    /* Docked, the sidebar also narrows the top bar, whose first line must
       still fit beside it. */
    float beside = w - WPW_SIDEBAR_W;
    f.sidebar_fits = beside - (pane ? WPW_PANE_W : 0) >= main_min() && beside >= WPW_BAR_MIN_W;
    side = side && f.sidebar_fits;

    float left = side ? (float)WPW_SIDEBAR_W : 0;
    float right = pane ? (float)WPW_PANE_W : 0;
    f.main = (wpw_rect){left, 0, w - left - right, want->h};
    if (side) {
        f.sidebar_mode = WPW_SIDE_DOCKED;
        f.sidebar = (wpw_rect){0, top, WPW_SIDEBAR_W, h};
        want->drawer = false; /* the window grew: it docks, and stays so */
    } else if (want->drawer) {
        f.sidebar_mode = WPW_SIDE_OVERLAY;
        f.sidebar = (wpw_rect){0, top, w < WPW_SIDEBAR_W ? w : WPW_SIDEBAR_W, h};
    }
    if (f.pane_mode == WPW_SIDE_DOCKED) {
        f.pane = (wpw_rect){w - WPW_PANE_W, top, WPW_PANE_W, h};
    } else if (f.pane_mode == WPW_SIDE_OVERLAY) {
        float pw = w < WPW_PANE_W ? w : WPW_PANE_W;
        f.pane = (wpw_rect){w - pw, top, pw, h};
    }

    /* Rule 4, then the columns' width. */
    float inner = f.main.w - 2 * WPW_PAD;
    int wanted = want->days < 1 ? 1 : want->days;
    int n = (int)((inner + WPW_COL_GAP) / (WPW_COL_MIN_W + WPW_COL_GAP));
    f.days = n < 1 ? 1 : n > wanted ? wanted : n;
    f.col_w = (inner - (float)(f.days - 1) * WPW_COL_GAP) / (float)f.days;
    if (f.col_w < 0) {
        f.col_w = 0;
    }
    if (wanted == 1 && f.col_w > WPW_DAY_MAX_W) {
        f.col_w = WPW_DAY_MAX_W; /* the Day view's one column, centred */
        f.col_x = f.main.x + (f.main.w - f.col_w) / 2;
    } else {
        f.col_x = f.main.x + WPW_PAD;
    }
    return f;
}

void wpw_fit_toggle_sidebar(wpw_fit_want *want)
{
    wpw_fit f = wpw_fit_compute(want, 0);
    if (f.sidebar_mode == WPW_SIDE_DOCKED) {
        want->sidebar = false;
        want->drawer = false;
    } else if (f.sidebar_mode == WPW_SIDE_OVERLAY) {
        want->drawer = false;
    } else if (want->sidebar || !f.sidebar_fits) {
        want->sidebar = true;
        want->drawer = true; /* no room to dock: over the main column */
    } else {
        want->sidebar = true;
    }
}
