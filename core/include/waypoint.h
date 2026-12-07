/*
 * Waypoint core API.  DRAFT for review: nothing implements it yet.
 *
 * The core holds every rule of spec/SPEC.md.  The app shell gives it the
 * four interfaces below, passes user actions in, and draws the screen the
 * core returns.  No rule of SPEC.md is implemented in a shell.
 * Rule numbers in comments refer to spec/SPEC.md.
 *
 * Conventions.  docs/STYLE.md leaves these open (see its "Gaps"); the
 * choices here are proposals until confirmed:
 *   - C11.  Names: functions and types wp_lower_case, constants WP_UPPER.
 *   - A function that can fail returns wp_status; results come back
 *     through out-parameters.  An action that the rule book says "does
 *     nothing" returns WP_OK.
 *   - Text is UTF-8, NUL-terminated.  Text a shell passes in is copied.
 *     Text the core returns belongs to the core and stays valid until the
 *     next call on the same wp_core.
 *   - Times are int64_t milliseconds since 1970 UTC (0.1).  Minutes and
 *     times of day are int (0.2).  A day is "YYYY-MM-DD" (0.1).
 *   - One thread: every call on a wp_core comes from the same thread, and
 *     calls do not nest (STYLE.md ARCH-3).  The interfaces are called
 *     back on that thread, inside the call that needs them.  Folder and
 *     cache calls may block it (the Waypoint exception under ARCH-4).
 */
#ifndef WAYPOINT_H
#define WAYPOINT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Results ----------------------------------------------------------- */

typedef enum wp_status {
    WP_OK = 0,
    /* The shell must end the process after showing wp_exit_message(). */
    WP_EXIT_ALREADY_RUNNING,    /* 1.13: another process holds the lock */
    WP_EXIT_NO_LOCAL_DATA,      /* 1.9: "Cannot open local data" */
    /* 3.10 step 3: close this core and open a new one. */
    WP_RESTART,
    /* Out of memory.  Nothing was changed. */
    WP_NO_MEMORY
} wp_status;

/* The text to show for a WP_EXIT_* status; NULL for any other status. */
const char *wp_exit_message(wp_status status);

/* ---- The four interfaces (HARNESS.md layer 1) --------------------------- */

/* Every interface function gets the `ctx` of its struct as first argument.
   A function that returns bool returns false when the call failed. */

typedef struct wp_clock {
    void *ctx;
    /* The system clock (0.1).  The core replaces out-of-range readings. */
    int64_t (*now_ms)(void *ctx);
    /* The device's local date.  The core clamps it to 1970..9999 (0.1). */
    void (*local_date)(void *ctx, int *year, int *month, int *day);
} wp_clock;

typedef struct wp_random {
    void *ctx;
    /* Fill `out` with `len` random bytes (0.3, 1.2). */
    void (*bytes)(void *ctx, uint8_t *out, size_t len);
} wp_random;

/* The shared folder, and the folder chosen in 3.10.  `folder` is an
   absolute path; `name` is a file name inside it, never a path. */
typedef struct wp_folder {
    void *ctx;
    /* Call `each` once per file (not subfolder) in the folder (1.1). */
    bool (*list)(void *ctx, const char *folder,
                 void (*each)(void *arg, const char *name), void *arg);
    /* Create the folder if it does not exist (1.1). */
    bool (*create)(void *ctx, const char *folder);
    /* True when a file can be created and written in the folder (3.10). */
    bool (*can_write)(void *ctx, const char *folder);
    /* The length of a file in bytes. */
    bool (*size)(void *ctx, const char *folder, const char *name, uint64_t *size);
    /* Read up to `len` bytes at `offset`; `*got` is the number read, less
       than `len` only at the end of the file. */
    bool (*read)(void *ctx, const char *folder, const char *name,
                 uint64_t offset, uint8_t *out, size_t len, size_t *got);
    /* Append all `len` bytes in one write call, creating the file if it
       does not exist (1.8, 1.12 step 5; `len` 0 only creates).  False if
       fewer bytes were written. */
    bool (*append)(void *ctx, const char *folder, const char *name,
                   const uint8_t *data, size_t len);
    /* Flush the file to disk (1.12 step 5). */
    bool (*flush)(void *ctx, const char *folder, const char *name);
    /* Copy a file into another folder under `to_name`, replacing nothing,
       and flush it (3.10 step 2). */
    bool (*copy)(void *ctx, const char *folder, const char *name,
                 const char *to_folder, const char *to_name);
} wp_folder;

/* App-private storage (1.2).  Keys are short ASCII names chosen by the
   core; values are small byte strings. */
typedef struct wp_private {
    void *ctx;
    /* Copy the value into `out` (capacity `cap`) and set `*len`.  A key
       that was never put has `*len` 0.  False if it does not fit or the
       storage cannot be read. */
    bool (*get)(void *ctx, const char *key, uint8_t *out, size_t cap, size_t *len);
    bool (*put)(void *ctx, const char *key, const uint8_t *data, size_t len);
    /* Take the one-process lock (1.13).  False when another process
       holds it.  The shell releases it when the process ends. */
    bool (*take_lock)(void *ctx);
    /* Absolute path of the default folder `logs` (1.1). */
    const char *default_folder;
    /* Path of the cache database (1.5), or ":memory:" in tests. */
    const char *cache_path;
} wp_private;

typedef struct wp_host {
    wp_clock clock;
    wp_random random;
    wp_folder folder;
    wp_private private_storage;
} wp_host;

/* ---- Lifetime ----------------------------------------------------------- */

typedef struct wp_core wp_core;

/* Startup (1.8, 10.1).  The host is copied.  On WP_OK `*core` is ready and
   shows the Day view on today.  On any other status `*core` is NULL. */
wp_status wp_open(const wp_host *host, wp_core **core);

void wp_close(wp_core *core);

/* The shell calls this whenever a file in the folder changed or 30
   seconds have passed since the last call (1.8).  It runs a read pass,
   or the attempt of 1.10 while the folder is unavailable. */
wp_status wp_read_pass(wp_core *core);

/* ---- Ids and small values ------------------------------------------------ */

/* The id of a task or step: one letter and 16 hex digits (0.3). */
typedef struct wp_id {
    char text[18];
} wp_id;

/* A day, "YYYY-MM-DD". */
typedef struct wp_day {
    char text[11];
} wp_day;

enum { WP_PART_ANYTIME = 0, WP_PART_MORNING, WP_PART_AFTERNOON, WP_PART_EVENING,
       WP_PART_COUNT };

/* ---- Fields (0.7) ---------------------------------------------------------- */

/* The core keeps each field's content and which field is dirty.  A shell
   reports every change the user makes to a field and every Enter, and
   draws the content the screen gives back (a number field's content is
   filtered by the core).  The core commits a dirty field before any other
   action by itself; a shell never commits or discards. */

typedef enum wp_field_kind {
    WP_FIELD_TITLE = 0,         /* of the open task (3.3) */
    WP_FIELD_LENGTH,            /* of the open task (3.3) */
    WP_FIELD_STEP_TITLE,        /* `item` is the step (3.8) */
    WP_FIELD_BUDGET,            /* `index` is the weekday, 0 Monday (3.9) */
    WP_FIELD_CREATE_TASK,       /* `index` is the part; To-do view: 0 (3.2) */
    WP_FIELD_CREATE_STEP,       /* of the open task (3.8) */
    WP_FIELD_MINUTES_SPENT      /* 6.5 */
} wp_field_kind;

typedef struct wp_field {
    wp_field_kind kind;
    wp_id item;                 /* all zero unless the kind says otherwise */
    int index;                  /* 0 unless the kind says otherwise */
} wp_field;

/* The user changed the field; `content` is what an ordinary text field
   would now hold. */
wp_status wp_field_changed(wp_core *core, wp_field field, const char *content);
/* The user pressed Enter in the field. */
wp_status wp_field_enter(wp_core *core, wp_field field);

/* ---- Moving between views (10.2) ----------------------------------------- */

typedef enum wp_view { WP_VIEW_DAY = 0, WP_VIEW_TODO, WP_VIEW_SETTINGS } wp_view;

void wp_show_view(wp_core *core, wp_view view);
void wp_show_previous_day(wp_core *core);
void wp_show_next_day(wp_core *core);
void wp_show_today(wp_core *core);
void wp_open_task(wp_core *core, wp_id task);       /* 10.7 */
void wp_close_task(wp_core *core);
void wp_open_panel(wp_core *core);                  /* 5.3 */
void wp_close_panel(wp_core *core);
void wp_open_note(wp_core *core, wp_id task);       /* 8.5 */
void wp_close_note(wp_core *core);

/* ---- User actions --------------------------------------------------------- */

/* Each is one edit (1.12).  WP_OK also when the rule book says the action
   does nothing or 1.12 stops without writing.  Creating a task or step
   and changing a title, length or budget go through the fields above. */

/* 3.3. */
wp_status wp_set_icon(wp_core *core, wp_id task, const char *icon);
wp_status wp_set_priority(wp_core *core, wp_id task, int prio);
/* 3.4, 3.5. */
wp_status wp_tick(wp_core *core, wp_id task);
wp_status wp_untick(wp_core *core, wp_id task);
wp_status wp_delete_task(wp_core *core, wp_id task);
/* 3.6. */
wp_status wp_put_on_todo(wp_core *core, wp_id task);
wp_status wp_put_on_day(wp_core *core, wp_id task, wp_day day, int part);
/* 3.7.  `start` is a time of day. */
wp_status wp_set_start(wp_core *core, wp_id task, int start);
wp_status wp_clear_start(wp_core *core, wp_id task);
/* 3.8.  `index` counts the task's visible steps from 0 (4.3). */
wp_status wp_tick_step(wp_core *core, wp_id step);
wp_status wp_untick_step(wp_core *core, wp_id step);
wp_status wp_delete_step(wp_core *core, wp_id step);
wp_status wp_move_step(wp_core *core, wp_id step, size_t index);
/* 3.10.  WP_RESTART when the folder was changed. */
wp_status wp_change_folder(wp_core *core, const char *folder);
/* 5.6: a tap on Move in the open panel. */
wp_status wp_move_to_next_day(wp_core *core, wp_id task);
/* 6.1, 6.2. */
wp_status wp_start_timer(wp_core *core, wp_id task);
wp_status wp_stop_timer(wp_core *core);
/* 6.5: "Still working" and "Save".  "Stop now" is wp_stop_timer. */
wp_status wp_still_working(wp_core *core);
wp_status wp_save_minutes_spent(wp_core *core);
/* 7.3. */
typedef enum wp_undo_field { WP_UNDO_PLACE = 0, WP_UNDO_LENGTH, WP_UNDO_DELETED } wp_undo_field;
wp_status wp_undo(wp_core *core, wp_id task, wp_undo_field field);
/* 8.5: "Use N" and "Keep N'" of the open note. */
wp_status wp_use_usual(wp_core *core);
wp_status wp_keep_length(wp_core *core);

/* ---- What is shown (section 10) ------------------------------------------- */

/* The shell draws exactly this.  It asks again after every call above,
   and at least once a second while `timer_display` is on screen (10.4). */

typedef enum wp_colour { WP_COLOUR_PLAIN = 0, WP_COLOUR_AMBER, WP_COLOUR_GREY } wp_colour;

typedef struct wp_text {
    const char *text;
    wp_colour colour;
    bool tappable;              /* only the note of 8.4: opens it (8.5) */
} wp_text;

/* Undo offers (7.5): `text` up to and including " · ", then "Undo" as
   the control.  `text` is NULL when there is no offer. */
typedef struct wp_undo_offer {
    const char *text;
    wp_id task;
    wp_undo_field field;
} wp_undo_offer;

typedef enum wp_timer_control { WP_TIMER_NONE = 0, WP_TIMER_START, WP_TIMER_STOP } wp_timer_control;

/* 10.7.  The texts are drawn in order, joined by WP_TEXT_SEPARATOR. */
#define WP_TEXT_SEPARATOR " \xC2\xB7 "

typedef struct wp_card {
    wp_id task;
    const char *icon;               /* a name of 10.6 */
    const char *title;
    bool ticked;
    const char *priority;           /* "High", "Medium", "Low", or NULL */
    wp_text texts[4];
    size_t text_count;
    wp_timer_control timer;         /* 10.3 */
    const char *timer_display;      /* "M:SS" (10.4), or NULL */
    wp_undo_offer length_undo;      /* 7.5 */
} wp_card;

typedef struct wp_group {
    const char *heading;
    const wp_card *cards;
    size_t card_count;
} wp_group;

typedef struct wp_step {
    wp_id step;
    const char *title;              /* content of its title field */
    bool ticked;
} wp_step;

/* 5.3, 5.4. */
typedef struct wp_offer {
    wp_id task;
    const char *title;
    const char *length;
    wp_text lines[2];
    size_t line_count;
    bool primary;                   /* the Move button is blue */
} wp_offer;

typedef struct wp_screen {
    wp_view view;
    bool folder_unavailable;        /* 1.10: show the banner "Folder unavailable" */
    bool can_edit;                  /* false: every control that edits is disabled */

    /* WP_VIEW_DAY (10.2): always four groups. */
    const char *weekday;
    const char *date;               /* "7 December 2026" */
    wp_text day_line;               /* 5.2; tappable opens the panel (5.3) */
    /* WP_VIEW_TODO (4.1): only the groups that have a task. */
    const wp_group *groups;
    size_t group_count;
    /* Content of the create-task inputs: one per part in the Day view,
       the first only in the To-do view. */
    const char *create_task[WP_PART_COUNT];
    wp_undo_offer move_undo;        /* 7.5, top of the day or To-do list */

    /* WP_VIEW_SETTINGS. */
    const char *budgets[7];         /* field contents, Monday first */
    const char *folder;
    const char *damaged_lines;      /* 1.9, or NULL */
    const char *clock_warning;      /* 1.14, or NULL */
    const char *folder_error;       /* "Cannot use this folder" (3.10), or NULL */

    wp_undo_offer delete_undo;      /* 7.5, bottom of the screen, every view */

    /* The task view (10.7), when open. */
    const wp_card *task;            /* NULL when closed */
    const char *task_title;         /* field content */
    const char *task_length;        /* field content */
    const char *create_step;        /* field content */
    bool task_has_start_control;    /* 3.7 */
    int task_start;                 /* time of day, or -1 */
    const wp_step *steps;
    size_t step_count;

    /* The panel (5.3), when open. */
    const wp_offer *offers;
    size_t offer_count;             /* 0 when closed */

    /* The opened note (8.5), when open. */
    const char *note_use;           /* "Use N", or NULL when closed */
    const char *note_keep;          /* "Keep N'" */

    /* 6.5: show "Did you forget this timer?". */
    bool forgotten_timer;
    const char *minutes_spent;      /* field content */
} wp_screen;

const wp_screen *wp_screen_now(wp_core *core);

#ifdef __cplusplus
}
#endif

#endif
