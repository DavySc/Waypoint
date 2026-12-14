/*
 * Layout of the Windows shell, with no Windows in it: from a screen of the
 * core and the window's size it makes a display list (what to draw) and a
 * list of hit areas (what a click means).  render.cpp draws the list with
 * Direct2D; main.c turns clicks into actions.  Being plain C it is tested
 * on Linux (tests/test_ui.c).
 *
 * The shell draws what the core returns and nothing more (spec/STACK.md):
 * every text below comes from the screen, except the names of controls
 * that the screen does not name (STRINGS in ui.c).
 */
#ifndef WPW_UI_H
#define WPW_UI_H

#include "action.h"
#include "tokens.h"

#include <stdbool.h>
#include <stddef.h>

typedef struct wpw_rect {
    float x, y, w, h;
} wpw_rect;

typedef enum wpw_op_kind {
    WPW_OP_FILL = 0, /* rounded rectangle, filled */
    WPW_OP_STROKE,   /* rounded rectangle, outline of `width`, `dashed` */
    WPW_OP_TEXT,     /* `text` in `font`, in `r` */
    WPW_OP_ICON,     /* icon `text` (icons.h), stroked in `r` */
    WPW_OP_LINE,     /* from (x, y) to (x + w, y + h), `width` */
    WPW_OP_CLIP,     /* clip to `r` until WPW_OP_UNCLIP */
    WPW_OP_UNCLIP,
} wpw_op_kind;

enum {
    WPW_TEXT_LEFT = 0,
    WPW_TEXT_CENTER = 1,
    WPW_TEXT_RIGHT = 2,
    WPW_TEXT_WRAP = 4, /* wrap words; otherwise one line, cut with an ellipsis */
    WPW_TEXT_STRIKE = 8,
    WPW_TEXT_UNDERLINE = 16,
    WPW_TEXT_UPPER = 32, /* drawn in capitals (ASCII), a style like CSS text-transform */
};

typedef struct wpw_op {
    wpw_op_kind kind;
    wpw_rect r;
    wpw_colour colour;
    float radius;
    float width;
    bool dashed;
    const char *text;
    wpw_font font;
    unsigned flags;
} wpw_op;

typedef enum wpw_hit_kind {
    WPW_HIT_ACTION = 0,  /* post `action` (texts: `arg` is copied into action.text) */
    WPW_HIT_FIELD,       /* a field of the core: focus it */
    WPW_HIT_START,       /* the start-time field of the task view (shell-side text) */
    WPW_HIT_MENU,        /* a menu of the task view: open `delta` (wpw_menu; for a
                            step's icon, of the step action.id), or close it
                            when it is open; -1 (the menu's own box) does nothing */
    WPW_HIT_MONTH,       /* the date menu's month: `delta` months on */
    WPW_HIT_INSERT,      /* the "+" between two cards of a part: add a task there
                            (`action`: field index in n, before task in id2 when flag) */
    WPW_HIT_PICK_FOLDER, /* "Change": post the tap, then show the folder picker */
    WPW_HIT_THEME,       /* the theme button: light and dark swap (the shell's own) */
    WPW_HIT_SIDEBAR,     /* the sidebar button: the To-do list beside the day */
    WPW_HIT_DAYS,        /* the view switch: `delta` is a wpw_days_view */
    WPW_HIT_FOLD,        /* a To-do group's heading: fold or open it, `delta` its wpw_todo_bit */
    WPW_HIT_RESTART,     /* the update toast: close, put the new build in, start it */
    WPW_HIT_LATER,       /* the update toast goes; the new build goes in at the next start */
    WPW_HIT_ADD_TODO,    /* a To-do group's "+": type in its input, `delta` its priority */
    WPW_HIT_EXPORT,      /* Settings "Export…" (12.1): ask where, then post WPW_ACT_EXPORT */
} wpw_hit_kind;

typedef struct wpw_hit {
    wpw_hit_kind kind;
    wpw_rect r;
    wpw_action action; /* text and text2 are always NULL here */
    const char *arg;
    const char *arg2; /* WPW_HIT_ACTION: copied into action.text2 */
    /* WPW_HIT_FIELD */
    wp_field field;
    const char *content;
    bool enabled;
    bool number;
    wpw_font font;
    wpw_colour bg; /* what lies under the field's text: the edit control's background */
    /* WPW_HIT_MENU, WPW_HIT_MONTH */
    int delta;
    bool in_menu; /* part of an open menu: a click elsewhere only closes it */
    bool pane;    /* inside the right-hand pane: scrolls with it */
} wpw_hit;

/* The menus of the task view. */
typedef enum wpw_menu {
    WPW_MENU_NONE = 0,
    WPW_MENU_ICON,      /* 10.6 */
    WPW_MENU_PART,      /* Time of day: To-do or a part (3.6) */
    WPW_MENU_DATE,      /* a month of days (3.6) */
    WPW_MENU_PRIO,      /* 3.3 */
    WPW_MENU_REPEAT,    /* Never, Every day, ... (wp_repeat) */
    WPW_MENU_STEP_ICON, /* 3.8: the icon of the step `menu_step` */
} wpw_menu;

/* How the Day screen's days are laid out (Desktop.dc.html's view switch). */
typedef enum wpw_days_view {
    WPW_DAYS_ONE = 0, /* Day: the day's one column */
    WPW_DAYS_THREE,   /* 3 days: a column per day */
    WPW_DAYS_AGENDA,  /* Agenda: a row per day, its parts side by side */
    WPW_DAYS_COUNT
} wpw_days_view;
/* The number of days the core shows for each (wp_set_day_count, 10.2):
   Day 1, 3 days 3, Agenda two weeks, scrolling. */
enum { WPW_THREE_DAYS = 3, WPW_AGENDA_DAYS = WP_DAYS_MAX };
int wpw_days_view_count(int view);
/* Drag and drop (3.6, 3.8; drag.h).  A card or a step that can be picked
   up, and a place it can be dropped on, as the layout found them. */
typedef struct wpw_drag_source {
    wpw_rect r;     /* where a press picks it up (cut to what shows) */
    wpw_rect whole; /* the card or the step's row: the ghost's size */
    bool step;      /* a step of the task view (3.8), or a task's card */
    bool chip;      /* a chip of the Month view (10.9): dropped without a position */
    wp_id id;
    /* For the ghost: texts of the screen the layout was built from. */
    const char *title;
    const char *icon;
    bool ticked;
    const char *prio; /* a task's priority heading ("High", ...), or NULL */
    /* Where a task is now: the To-do list, or part `part` of `day`. */
    bool on_todo;
    wp_day day;
    int part;
} wpw_drag_source;

typedef enum wpw_drop_kind {
    WPW_DROP_TODO = 0, /* the To-do list: place = null */
    WPW_DROP_PART,     /* part `part` of `day` */
    WPW_DROP_STEPS,    /* the steps of the task view: before the step under the cursor */
    WPW_DROP_MONTH,    /* a day of the Month view (10.9): `day`, the task's own part */
} wpw_drop_kind;

typedef struct wpw_drop {
    wpw_drop_kind kind;
    wpw_rect r;
    wp_day day;
    int part;
} wpw_drop;

typedef enum wpw_drag_phase {
    WPW_DRAG_NONE = 0,
    WPW_DRAG_PRESSED,  /* the button went down on a source; not moved far enough yet */
    WPW_DRAG_DRAGGING, /* the source follows the cursor */
} wpw_drag_phase;

typedef struct wpw_drag {
    wpw_drag_phase phase;
    bool step;
    wp_id id;
    float press_x, press_y; /* where the button went down */
    float x, y;             /* the cursor now */
    float grab_x, grab_y;   /* the cursor's offset into the source's `whole` at the press */
} wpw_drag;

/* What the shell keeps between screens; none of it is the core's. */
typedef struct wpw_ui_state {
    float scroll;      /* of the main column, in DIPs from the top */
    float pane_scroll; /* of the right-hand pane */
    /* The open menu of the task view (wpw_menu), and the month the date
       menu shows, as months from the task's day. */
    int menu;
    int menu_month;
    wp_id menu_step; /* WPW_MENU_STEP_ICON: whose icon */
    /* Where the task view last put its task (main.c), for its Date and
       Time of day rows while no day shown holds the task. */
    wp_id placed_task;
    wp_day placed_day;
    int placed_part; /* -1: the To-do list */
    /* The pointer, for the "+" between cards (wpw_layout_band). */
    bool hover;
    float hover_x, hover_y;
    /* A "+" was clicked: the part's create field (3.2) is drawn at that
       spot, before the card of `insert_before` or (no `insert_has_before`)
       at the part's end; field index day * 4 + part. */
    bool inserting;
    int insert_index;
    bool insert_has_before;
    wp_id insert_before;
    /* The Day view's day as last shown (the core keeps it, 10.2, but the
       screen of another view does not carry it). */
    wp_day last_day;
    bool dark;
    int days_view;     /* wpw_days_view */
    bool sidebar;      /* the user wants the To-do sidebar (fit.h) */
    bool drawer;       /* it is open over the main column */
    float side_scroll; /* of the sidebar */
    wpw_drag drag;
    /* The field being typed in (main.c's edit control lies over it): it
       is drawn with the design's focus ring and without its own text or
       placeholder, which the edit control shows instead. */
    bool typing;
    wp_field typing_field;
    /* The To-do card under the mouse (main.c, wpw_layout_todo_at): it
       shows its quick controls, "Today" and delete. */
    bool todo_hovering;
    wp_id todo_hover;
    /* The To-do groups shown folded, heading only (SPEC 4.1 lets an
       interface fold them): bits of wpw_todo_bit.  Done starts folded. */
    unsigned todo_folded;
    /* A newer build is downloaded and checked (main.c, updater.c): the
       update toast shows. */
    bool update_ready;
    /* 12.1: "Exported" or "Could not export" under "Export…" in
       Settings after an export (main.c), or NULL. */
    const char *export_note;
} wpw_ui_state;

/* The bit of a To-do group (by its heading) in wpw_ui_state.todo_folded. */
unsigned wpw_todo_bit(const char *heading);
#define WPW_TODO_FOLDED_AT_START (1u << 4) /* "Done" */

typedef struct wpw_measure {
    void *ctx;
    /* Height of `text` in `font` wrapped to `width`. */
    float (*height)(void *ctx, wpw_font font, const char *text, float width);
    /* Width of `text` on one line (for a letter-spaced font, in capitals). */
    float (*width)(void *ctx, wpw_font font, const char *text);
} wpw_measure;

typedef struct wpw_layout {
    wpw_op *ops;
    size_t op_count, op_cap;
    wpw_hit *hits;
    size_t hit_count, hit_cap;
    /* Texts the layout made (the capitals of a heading, a day for the
       picker): blocks freed with the layout. */
    char **texts;
    size_t text_count, text_cap;
    float content_height; /* of the main column, to clamp scrolling */
    float pane_height;
    float view_height; /* visible height of the main column */
    wpw_rect pane;     /* the right-hand pane, or w = 0 */
    wpw_rect sidebar;  /* the To-do sidebar, or w = 0 */
    /* The bands over the lines between cards where a "+" shows on hover. */
    wpw_rect *bands;
    size_t band_count, band_cap;
    bool sidebar_docked;
    float side_height; /* of the sidebar's content, to clamp scrolling */
    bool failed;       /* memory ran out: draw nothing new */
    /* Drag and drop (drag.h): later entries lie on top of earlier ones. */
    wpw_drag_source *sources;
    size_t source_count, source_cap;
    wpw_drop *drops;
    size_t drop_count, drop_cap;
    size_t base_ops; /* ops before the drag overlay */
    /* While dragging: the action a drop here would post, when it changes
       anything; and whether the dragged item is still on the screen. */
    bool drop_ok;
    wpw_action drop_action;
    bool drag_lost;
} wpw_layout;

void wpw_layout_init(wpw_layout *l);
void wpw_layout_free(wpw_layout *l);
/* Lays out `s` in a window of `w` x `h` DIPs.  NULL `s`: an empty window. */
void wpw_layout_build(wpw_layout *l, const wp_screen *s, const wpw_ui_state *st, float w, float h,
                      const wpw_measure *m);
/* The index of the band at (x, y) where a "+" shows (ui_state.hover), or
   -1: the shell lays out again when it changes. */
int wpw_layout_band(const wpw_layout *l, float x, float y);
/* The topmost hit area at (x, y), or NULL. */
const wpw_hit *wpw_layout_hit(const wpw_layout *l, float x, float y);

/* The task whose To-do card (a list's, not a day's) shows at (x, y);
   false when there is none.  The mouse over it shows its quick controls
   (wpw_ui_state.hover). */
bool wpw_layout_todo_at(const wpw_layout *l, float x, float y, wp_id *task);

/* The tint family (1-4) of an icon of 10.6 (Desktop.dc.html). */
int wpw_icon_family(const char *name);

/* Day arithmetic for the picker: `day` plus `delta` days, clamped to
   1970-01-01..9999-12-31.  False when `day` is not a day. */
bool wpw_day_add(wp_day day, int delta, wp_day *out);
/* "HH:MM" or "H:MM" to minutes 0..1439; false when it is not one. */
bool wpw_parse_time(const char *text, int *minutes);

#endif
