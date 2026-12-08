/*
 * Drawing a layout (ui.h) with Direct2D and DirectWrite (spec/STACK.md).
 * render.cpp is the shell's one C++ file: the Windows SDK declares
 * Direct2D and DirectWrite for C++ only, so this file is the glue and
 * holds no logic of its own; everything it draws is decided in ui.c.
 * UI thread only.
 */
#ifndef WPW_RENDER_H
#define WPW_RENDER_H

#include "ui.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct wpw_render wpw_render;

/* Factories and fonts.  `fonts` are font files in memory (the bundled
   Figtree and Fraunces); when they cannot be used the system's fonts are
   used instead.  NULL when Direct2D or DirectWrite is missing. */
wpw_render *wpw_render_new(const void *const *fonts, const size_t *sizes, size_t count);
void wpw_render_free(wpw_render *r);

/* The font families in use, for the smoke test's log. */
void wpw_render_fonts(wpw_render *r, wchar_t *out, size_t cap);

/* Text measurement for ui.c, in DIPs. */
wpw_measure wpw_render_measure(wpw_render *r);

/* Draws `l` into the window's client area at `dpi` (96 = 100 %).  False
   when the device was lost and the frame must be drawn again. */
bool wpw_render_window(wpw_render *r, HWND hwnd, const wpw_layout *l, float dpi, bool dark);
/* Drops the window's render target after a resize, so the next frame
   makes it at the new size. */
void wpw_render_resize(wpw_render *r, UINT width, UINT height);

/* Draws `l` (laid out for `width` x `height` DIPs) at `scale` into a PNG
   file: the smoke test's screenshots.  Software rendering, no window. */
bool wpw_render_png(wpw_render *r, const wpw_layout *l, float width, float height, float scale,
                    bool dark, const wchar_t *path);

#ifdef __cplusplus
}
#endif

#endif
