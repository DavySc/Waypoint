/*
 * Icons as SVG path data on a 24 x 24 grid, stroked 2 wide with round
 * caps and joins (design/canvas/Desktop.dc.html, its <symbol>s).  The
 * names of spec 10.6 first; then the shell's own marks.  Those of 10.6
 * that the canvas does not draw (home, mail, phone, shop, book, health,
 * people, and task) are drawn here in the same style until the design
 * tokens file holds them (spec/STACK.md).
 *
 * wpw_svg_path parses the subset these use: M L H V C A Z, absolute and
 * relative, with numbers as SVG writes them ("1.5-1.2", ".6").
 */
#ifndef WPW_ICONS_H
#define WPW_ICONS_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The path data of `name`, or that of "task" for a name it does not know
   (spec 10.6: any other value is shown as `task`). */
const char *wpw_icon_path(const char *name);

typedef struct wpw_path_sink {
    void *ctx;
    void (*move)(void *ctx, float x, float y);
    void (*line)(void *ctx, float x, float y);
    void (*cubic)(void *ctx, float x1, float y1, float x2, float y2, float x, float y);
    /* An SVG arc from the current point to (x, y). */
    void (*arc)(void *ctx, float rx, float ry, float rotation, bool large, bool sweep, float x,
                float y);
    void (*close)(void *ctx);
} wpw_path_sink;

/* Parses `d` into absolute segments.  False at the first thing it does
   not understand (the segments before it were given). */
bool wpw_svg_path(const char *d, const wpw_path_sink *sink);

#ifdef __cplusplus
}
#endif

#endif
