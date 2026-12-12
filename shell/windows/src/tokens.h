/*
 * Design tokens of the Windows shell: colours, type and sizes, taken by
 * hand from design/canvas/Desktop.dc.html (its `themes` table and inline
 * styles).  spec/STACK.md wants these generated from one tokens file for
 * both shells (the "Design tokens generator" side task in docs/PLAN.md);
 * until that exists this file is the one place they live, and no other
 * file of the shell holds a literal colour or size.
 */
#ifndef WPW_TOKENS_H
#define WPW_TOKENS_H

#include <stdint.h>

typedef enum wpw_colour {
    WPW_C_BG = 0,
    WPW_C_WELL,
    WPW_C_CARD,
    WPW_C_RAISED,
    WPW_C_TEXT,
    WPW_C_MUTED,
    WPW_C_LINE,
    WPW_C_ACCENT,
    WPW_C_WARN,
    WPW_C_EDGE,
    WPW_C_ONACC,
    WPW_C_PA, /* part headings: anytime, morning, afternoon, evening */
    WPW_C_PM,
    WPW_C_PF,
    WPW_C_PE,
    WPW_C_T1B, /* icon tints: background and foreground of four families */
    WPW_C_T1F,
    WPW_C_T2B,
    WPW_C_T2F,
    WPW_C_T3B,
    WPW_C_T3F,
    WPW_C_T4B,
    WPW_C_T4F,
    WPW_C_COUNT
} wpw_colour;

/* 0xRRGGBB, light then dark (Desktop.dc.html `themes`). */
static const uint32_t WPW_THEME[2][WPW_C_COUNT] = {
    {0xf3f3f1, 0xe6e6e3, 0xffffff, 0xe9eef8, 0x1d1e22, 0x555862, 0x7b7e88, 0x3b5ea8,
     0x8a5a12, 0xe4e4e0, 0xffffff, 0xecece9, 0xfbe8e0, 0xe5e9fa, 0xeae3f8, 0xdbe5f6,
     0x2f4f94, 0xd9eadd, 0x2a6339, 0xe8dff1, 0x67428f, 0xe2e2df, 0x4d5059},
    {0x17181c, 0x101114, 0x23252b, 0x2a2d35, 0xe4e5ea, 0xb1b4c0, 0x8a8d99, 0x8eaadc,
     0xd8b27a, 0x2c2e35, 0x17181c, 0x2a2c33, 0x4b452f, 0x42354a, 0x2d3350, 0x2c3443,
     0xa9bfe6, 0x2a362e, 0xa5c9ae, 0x352f3e, 0xc6b3da, 0x303239, 0xbcbfc9},
};

typedef enum wpw_font {
    WPW_F_BODY = 0,  /* Figtree 14/20 */
    WPW_F_BODY_BOLD, /* Figtree 14/20, 600 */
    WPW_F_SMALL,     /* Figtree 13/18 */
    WPW_F_CAPS,      /* Figtree 12/20, 600, letter-spaced: part and group headings */
    WPW_F_TINY,      /* Figtree 12/16 */
    WPW_F_HEADING,   /* Fraunces 22/28 */
    WPW_F_TITLE,     /* Fraunces 30/36 */
    WPW_F_TINY_BOLD, /* Figtree 12/16, 600: the day line */
    WPW_F_COUNT
} wpw_font;

typedef struct wpw_font_spec {
    const char *family;
    float size;
    float line;
    int weight;
    float tracking; /* letter spacing, in em */
} wpw_font_spec;

static const wpw_font_spec WPW_FONTS[WPW_F_COUNT] = {
    {"Figtree", 14.0f, 20.0f, 400, 0.0f},  {"Figtree", 14.0f, 20.0f, 600, 0.0f},
    {"Figtree", 13.0f, 18.0f, 400, 0.0f},  {"Figtree", 12.0f, 20.0f, 600, 0.08f},
    {"Figtree", 12.0f, 16.0f, 400, 0.0f},  {"Fraunces", 22.0f, 28.0f, 400, 0.0f},
    {"Fraunces", 30.0f, 36.0f, 400, 0.0f}, {"Figtree", 12.0f, 16.0f, 600, 0.0f},
};

/* Sizes in device-independent pixels (Desktop.dc.html). */
enum {
    WPW_TOPBAR_H = 68,
    /* Not in the design (fit.h): a narrow window's top bar takes a second
       line, for the month and the view switch, below a window this wide
       its gaps tighten. */
    WPW_TOPBAR2_H = 50,
    WPW_NARROW_W = 520,
    WPW_PAD = 20,
    WPW_DAY_MAX_W = 480,
    WPW_PANE_W = 380,
    WPW_SIDEBAR_W = 300, /* the To-do sidebar */
    WPW_COL_GAP = 20,    /* between the day columns of 3 days */
    /* Not in the design, which is drawn at 1280 and 1600 wide: the
       narrowest a day column gets before one is dropped (fit.h).  A card
       of the 3-days board at 1280 is 300 wide; 260 still holds a title
       of two lines, its length and the tick. */
    WPW_COL_MIN_W = 260,
    /* Agenda's parts go two by two when four would be narrower. */
    WPW_AGENDA_PART_MIN_W = 200,
    WPW_BUTTON = 40,
    WPW_ICON_DOT = 30,
    WPW_TICK = 18,
    WPW_RADIUS = 14,
    WPW_PART_HEAD_H = 30,
    WPW_FIELD_H = 40,
    WPW_GAP = 12,
    /* Davy's reference (2026-12-10), not on the canvas: a step row of an
       unfolded card, and the strip with the bar and the fold control. */
    WPW_CARD_STEP_H = 40,
    WPW_FOLD_H = 30,
};

#endif
