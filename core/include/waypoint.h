/*
 * Waypoint core API.  Frozen at the end of M3 (docs/PLAN.md, "M3
 * decomposition"): from then on only the architect changes it, and the
 * shell threads are told.
 *
 * The core holds every rule of spec/SPEC.md.  The app shell gives it the
 * four interfaces below, passes user actions in, and draws the screen the
 * core returns.  No rule of SPEC.md is implemented in a shell.
 * Rule numbers in comments refer to spec/SPEC.md.
 *
 * Conventions (docs/STYLE.md CONV-1 to CONV-12):
 *   - C11.  Names: functions and types wp_lower_case, constants WP_UPPER.
 *   - A function that can fail returns wp_status; results come back
 *     through out-parameters.  An action that the rule book says "does
 *     nothing" returns WP_OK.
 *   - Times are int64_t milliseconds since 1970 UTC (0.1).  Minutes and
 *     times of day are int (0.2).  A day is "YYYY-MM-DD" (0.1).
 *   - One thread: every call on a wp_core comes from the same thread, and
 *     calls do not nest (STYLE.md ARCH-3).  The interfaces are called
 *     back on that thread, inside the call that needs them.  Folder and
 *     cache calls may block it (the Waypoint exception under ARCH-4).
 *
 * Memory: who owns what.
 *   - In.  Everything a shell passes (wp_host and its strings, a field's
 *     content, a folder path, an icon name, ids and days) is read during
 *     the call and copied if the core keeps it; the shell may change or
 *     free it as soon as the call returns.  Text is UTF-8 and
 *     NUL-terminated (wp_field_changed also accepts the forms it lists).
 *   - Out.  The screen of wp_screen_now and everything it points to
 *     belong to the core and stay valid until the next call on the same
 *     wp_core (any call, wp_screen_now included) or wp_close.  A shell
 *     that draws on another thread draws its own copy.  The text of
 *     wp_exit_message is static and stays valid for ever.
 *   - Callbacks.  The texts and buffers the core passes to an interface
 *     (`folder`, `name`, `key`, `out`, `data`) are valid during that
 *     callback only.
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
    /* The shell must end the process: at once and without showing
       anything when wp_exit_message() is NULL, otherwise after showing
       that text.  After a WP_EXIT_* or WP_RESTART status the core does
       nothing more: every later call returns that same status, a call
       that returns no status does nothing, and wp_screen_now returns
       NULL, until wp_close(), which the shell still calls. */
    WP_EXIT_ALREADY_RUNNING, /* 1.13: another process holds the lock;
                                   nothing is shown */
    WP_EXIT_NO_LOCAL_DATA,   /* 1.9: "Cannot open local data" */
    /* 3.10 step 3: close this core and open a new one. */
    WP_RESTART,
    /* Out of memory.  The call stopped where memory ran out; the core
       stays usable and the shell may go on calling it.  What the call
       had finished stays done: an edit that was written stays written,
       and a field it committed is no longer dirty (0.7); an edit whose
       line reached the own log but was not applied is applied by the
       next read pass (1.12).  What it had not begun is not done.  What
       is shown (view, day, open task view, panel, note, the content of
       the fields) is never left half changed. */
    WP_NO_MEMORY,
    /* An argument that no control or field can give (STYLE.md MEM-4):
       an enum value outside its enum, a `prio` outside 0..3, an icon
       that is not a name of 10.6, a part outside 0..3, a number of
       days other than 1, 3 and 14 (wp_set_day_count), a `wp_day` that
       is not a day of 1970-01-01..9999-12-31, a `start` outside
       0..1439, a NULL text where text is asked for, a draft step `key`
       below 1 (wp_add_delete_step); a `wp_id` with no
       NUL in its array, or that is not an id of the kind asked for (`t`
       and 16 lowercase hex digits for a task, `s` and 16 for a step,
       `before` of wp_move_step, wp_drop_on_todo and wp_drop_on_day
       included); a `wp_stamp` whose `d` is not
       16 lowercase hex digits and a NUL; in a wp_field, a weekday
       outside 0..6 (WP_FIELD_BUDGET), an `index` outside 0..55
       (WP_FIELD_CREATE_TASK) or 0..3 (WP_FIELD_CREATE_TODO), an `item` that is not a step id
       (WP_FIELD_STEP_TITLE), or neither all zero nor a task id
       (WP_FIELD_TITLE, WP_FIELD_LENGTH, WP_FIELD_CREATE_STEP,
       WP_FIELD_TYPED_MINUTES); for wp_undo, a `task` that is not a
       segment id (`g` and 16 lowercase hex digits) with WP_UNDO_SEGMENT,
       or not a task id with another field.  A
       field's `item` and `index` are not looked at where its kind uses
       none.  Nothing was done, not even the commit of 0.7.  (A task,
       step or stamp the screen does not show is not invalid: see "Every
       call below".) */
    WP_INVALID_ARGUMENT
} wp_status;

/* The text to show before the process ends: "Cannot open local data" for
   WP_EXIT_NO_LOCAL_DATA (1.9); NULL for every other status, also for
   WP_EXIT_ALREADY_RUNNING (1.13: the second process shows nothing). */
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
    /* The start of today (0.1): the time at which the device's current
       local date began.  The core replaces it like a clock reading. */
    int64_t (*today_start_ms)(void *ctx);
} wp_clock;

typedef struct wp_random {
    void *ctx;
    /* Fill `out` with `len` random bytes (0.3, 1.2).

       The rule book says only that ids are random.  So that two
       implementations given the same bytes make the same ids (the
       comparison of HARNESS.md layer 3 compares them byte for byte), the
       core draws exactly as the reference does: one call of 8 bytes per
       new id, and no other call; the id is its kind letter and the 16
       lowercase hex digits of the 8 bytes in the order drawn.  It draws
         - the install id at a start that finds none (1.2, 10.1);
         - a task id when 3.2 creates a task whose cleaned title is not
           empty, and a step id when 3.8 creates a step whose cleaned
           title is not empty, before the edit is made (also when the
           edit then stops, 1.12);
         - a segment id for each segment 6.2 writes, in the order of the
           writes, and none for an end that writes no segment;
         - a segment id when "Save" of 6.6 writes its segment, before the
           edit is made, and none when it writes none. */
    void (*bytes)(void *ctx, uint8_t *out, size_t len);
} wp_random;

/* The shared folder, and the folder chosen in 3.10.  `folder` is an
   absolute path; `name` is a file name inside it, never a path.  There
   is no call that copies a file: the core makes the copies of 3.10 step
   2 with read, append and flush (HARNESS.md layer 1). */
typedef struct wp_folder {
    void *ctx;
    /* Call `each` once per file (not subfolder) in the folder (1.1). */
    bool (*list)(void *ctx, const char *folder, void (*each)(void *arg, const char *name),
                 void *arg);
    /* Create the folder if it does not exist (1.1).  True when it exists
       afterwards, also when it existed before. */
    bool (*create)(void *ctx, const char *folder);
    /* True when a file can be created and written in the folder (3.10). */
    bool (*can_write)(void *ctx, const char *folder);
    /* The length of a file in bytes. */
    bool (*size)(void *ctx, const char *folder, const char *name, uint64_t *size);
    /* Read up to `len` bytes at `offset`; `*got` is the number read, less
       than `len` only at the end of the file.  The core may read a log in
       pieces, but it applies none of its lines before it has read its
       bytes from `pos` to its end (1.7): when any read of them fails, the
       log is left for the next pass with none of those lines applied. */
    bool (*read)(void *ctx, const char *folder, const char *name, uint64_t offset, uint8_t *out,
                 size_t len, size_t *got);
    /* Append all `len` bytes in one write call, creating the file if it
       does not exist (1.8, 1.12 step 5; `len` 0 only creates).  False if
       fewer bytes were written. */
    bool (*append)(void *ctx, const char *folder, const char *name, const uint8_t *data,
                   size_t len);
    /* Flush the file to disk (1.12 step 5, 3.10 step 2). */
    bool (*flush)(void *ctx, const char *folder, const char *name);
} wp_folder;

/* App-private storage (1.2).  Keys are the short ASCII names below;
   values are small byte strings. */
#define WP_KEY_INSTALL_ID "install id" /* 16 lowercase hex digits, ASCII */
#define WP_KEY_FOLDER "folder"         /* the absolute path, UTF-8 */
#define WP_KEY_SNOOZE "snooze"         /* 6.5; the format is the core's */

typedef struct wp_private {
    void *ctx;
    /* Copy the value into `out` (capacity `cap`) and set `*len` to its
       length.  False if the storage cannot be read, or if the value does
       not fit: then `*len` is the length it needs and nothing is copied
       (the core grows its buffer and asks again; it never cuts a value).
       A key that was never put and a key put with no bytes both give
       `*len` 0, and the core treats them alike. */
    bool (*get)(void *ctx, const char *key, uint8_t *out, size_t cap, size_t *len);
    bool (*put)(void *ctx, const char *key, const uint8_t *data, size_t len);
    /* Take the one-process lock (1.13).  False when another process
       holds it.  The shell releases it when the process ends. */
    bool (*take_lock)(void *ctx);
    /* Delete the cache file at `cache_path` and SQLite's side files
       (`<cache_path>-wal`, `-shm`, `-journal`) (1.9: also when SQLite
       cannot open it).  True when there is no cache file afterwards. */
    bool (*delete_cache)(void *ctx);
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
   shows the Day view on today.  On any other status `*core` is NULL.
   Text in the host (default_folder, cache_path) is copied.
   WP_NO_MEMORY: the core is closed and frees all it made, but the lock
   of `take_lock` stays with the shell, which releases it before it opens
   again (the core has no call to release it); the install id may already
   be stored, which is fine: a retry uses it. */
wp_status wp_open(const wp_host *host, wp_core **core);

/* The app closes (7.4, 0.7): undo slots and dirty fields are gone. */
void wp_close(wp_core *core);

/* The shell calls this whenever a file in the folder has changed (1.8).
   It runs a read pass; in "Folder unavailable" mode it does nothing
   (1.10). */
wp_status wp_folder_changed(wp_core *core);

/* The shell calls this when 30 seconds have passed since the last read
   pass ended (1.8) or, in "Folder unavailable" mode, since the mode was
   entered or its last attempt was made (1.10).  It runs a read pass, or
   in the mode an attempt. */
wp_status wp_thirty_seconds_passed(wp_core *core);

/* 1.15: the interface gives the device's name (Windows: the computer name;
   Android: the device's model name) after each start, after wp_open
   returned WP_OK.  `name` is UTF-8, NUL-terminated, in the forms
   wp_field_changed accepts (0.3).  Not a user action: when the name
   cleaned (0.3, 3.1) is not empty and differs from the effective `name`
   of this install's device item (2.5a), one edit writes it (1.12, its own
   clock reading); it fills and empties no undo slot, commits no field,
   closes nothing and leaves "Cannot use this folder" as it is.  In
   "Folder unavailable" mode nothing is written (the name is given again
   at the next start).  WP_INVALID_ARGUMENT for a NULL `name`. */
wp_status wp_set_device_name(wp_core *core, const char *name);

/* ---- Ids and small values ------------------------------------------------ */

/* The id of a task or step: one letter and 16 hex digits (0.3). */
typedef struct wp_id {
    char text[18];
} wp_id;

/* A day, "YYYY-MM-DD". */
typedef struct wp_day {
    char text[11];
} wp_day;

enum { WP_PART_ANYTIME = 0, WP_PART_MORNING, WP_PART_AFTERNOON, WP_PART_EVENING, WP_PART_COUNT };
/* Priorities 0 (none) to 3 (high), 3.3. */
enum { WP_PRIO_COUNT = 4 };

/* The most days the Day view shows at once (10.2: 1, 3 or 14). */
enum { WP_DAYS_MAX = 14 };
/* 4.5: the suggested tasks shown at once. */
enum { WP_SUGGESTED_PAGE = 3 };

/* ---- Fields (0.7) ---------------------------------------------------------- */

/* The core keeps each field's content and which field is dirty.  A shell
   reports each input in a field (0.7: each change of the text an ordinary
   text field would hold, by whatever means: typing, pasting, deleting,
   cutting, the field's own undo or redo, a drop, the keyboard) and every
   Enter, and draws the content the screen gives back (a number field's
   content is filtered by the core).  The core decides what is input,
   commits a dirty field before any other action by itself; a shell never
   commits or discards. */

typedef enum wp_field_kind {
    WP_FIELD_TITLE = 0,  /* of the open task (3.3) */
    WP_FIELD_LENGTH,     /* of the open task (3.3) */
    WP_FIELD_STEP_TITLE, /* `item` is the step (3.8) */
    WP_FIELD_BUDGET,     /* `index` is the weekday, 0 Monday (3.9) */
    /* Day view (3.2); `index` is day * WP_PART_COUNT + part, `day`
       the place of the day among the days shown (0 the first, 10.2) */
    WP_FIELD_CREATE_TASK,
    /* The input of a To-do group (3.2, 4.1); `index` is the group's
       priority, 0..3 */
    WP_FIELD_CREATE_TODO,
    WP_FIELD_CREATE_STEP,   /* of the open task (3.8) */
    WP_FIELD_MINUTES_SPENT, /* 6.5 */
    /* The three inputs of the open add sheet (3.12, 0.7): its title (Enter
       in it is "Save"), its length (a number field; Enter does nothing)
       and its step input (Enter adds a draft step).  `item` and `index`
       are not looked at. */
    WP_FIELD_ADD_TITLE,
    WP_FIELD_ADD_LENGTH,
    WP_FIELD_ADD_STEP,
    /* 6.6: "How long did it take?" of the open task view of a task that is
       untimed today (wp_screen.typed_label), a number field committed only
       by wp_save_typed_minutes (Enter in it does nothing).  `item` as for
       the task view's length field. */
    WP_FIELD_TYPED_MINUTES
} wp_field_kind;

/* WP_FIELD_TITLE, WP_FIELD_LENGTH, WP_FIELD_CREATE_STEP and
   WP_FIELD_TYPED_MINUTES name the task
   of the task view they were shown in as `item` (all zero: the task view
   open now), so that input that had to wait (0.1) is not taken for the
   field of another task. */
typedef struct wp_field {
    wp_field_kind kind;
    wp_id item; /* all zero unless the kind says otherwise */
    int index;  /* 0 unless the kind says otherwise */
} wp_field;

/* The user did something in the field that changes the text an ordinary
   text field would hold; `content` is that text, before a number field
   is filtered.  `before` is the text the field showed when the user did
   it, earlier input not yet reported included, or NULL when nothing had
   to wait since the screen was last drawn: the core then takes the
   content it shows now.  The core decides whether it is input (0.7);
   when it is not, it is not a user action and nothing happens.  The core
   applies 0.3 to both texts, so a shell passes what it has: besides
   UTF-8 the core accepts the two bytes C0 80 for U+0000 and the
   three-byte form of a surrogate (what a plain conversion from UTF-16,
   and JNI's modified UTF-8, give).  A high surrogate directly followed by
   a low one, each in three bytes (six in all), is the one character past
   U+FFFF they stand for; only an unpaired surrogate is dropped (0.3). */
wp_status wp_field_changed(wp_core *core, wp_field field, const char *content, const char *before);
/* The user pressed Enter in the field (a user action; in the field of
   6.5 it does nothing). */
wp_status wp_field_enter(wp_core *core, wp_field field);

/* Every call below, and every input and Enter, names what the user used
   as the screen showed it when the user used it: the item, and for Undo
   the slot stamp (STACK.md).  A user action can have had to wait for a
   read pass or another action (0.1).  When its turn comes, the core
   first commits a dirty field that edits an existing value (0.7), and
   then carries the action out only if a control that stands for the same
   action on the same item is shown and enabled; otherwise it does
   nothing more and returns WP_OK.  So a call that names a field or
   control the screen does not show, or one that is disabled, still
   commits that field first.

   0.1 says what "the same action on the same item" is.  A close control
   names the task whose view or note it closes, and "Use N" its N.  The
   controls that name nothing, because a control of their kind that is
   shown is the same control: the views and days, wp_set_day_count,
   wp_close_panel, and the three controls of the question of 6.5.
   wp_open_panel names its day (0.1: "a day total only of the same
   day"). */

/* ---- Moving between views (10.2) ----------------------------------------- */

typedef enum wp_view { WP_VIEW_DAY = 0, WP_VIEW_TODO, WP_VIEW_SETTINGS, WP_VIEW_MONTH } wp_view;

/* Each of these is a user action, so a dirty field is committed before
   it (0.7); that commit is an edit and can end the app (1.9).  Hence the
   status. */
wp_status wp_show_view(wp_core *core, wp_view view);
wp_status wp_show_previous_day(wp_core *core);
wp_status wp_show_next_day(wp_core *core);
wp_status wp_show_today(wp_core *core);
/* 10.2: the number of days the Day view shows, 1, 3 or 14; a control of the
   Day view.  Every start shows 1 (10.1): the shell keeps the user's
   choice and sets it again right after wp_open.  Changing it closes the
   task view, the panel and an opened note, as going to another day. */
wp_status wp_set_day_count(wp_core *core, int count);
/* 10.9, controls of the Month view: "previous month", "next month",
   "Today" (the month of today), and a tap on a day it shows, which goes
   to the Day view with that day first (0.1: only while that day is shown
   in the Month view).  wp_show_view(WP_VIEW_MONTH) shows the month of the
   Day view's first day (10.2). */
wp_status wp_show_previous_month(wp_core *core);
wp_status wp_show_next_month(wp_core *core);
wp_status wp_show_this_month(wp_core *core);
wp_status wp_show_day(wp_core *core, wp_day day);
wp_status wp_open_task(wp_core *core, wp_id task); /* 10.7: a tap on its card */
/* 0.1: closes the task view only while it is the one of `task`.  An
   empty id (text[0] == '\0') as `task` is a close control pressed when
   none was shown: only the commit of 0.7 is made (also wp_close_note,
   wp_stop_timer). */
wp_status wp_close_task(wp_core *core, wp_id task);
/* 5.3: a tap on the day line of `day`, one of the days shown. */
wp_status wp_open_panel(wp_core *core, wp_day day);
wp_status wp_close_panel(wp_core *core);
/* 8.5: a tap on the text of the task's note.  `in_task_view` says where:
   false on the card in the view, true in the open task view (10.2: only
   then the task view stays open). */
wp_status wp_open_note(wp_core *core, wp_id task, bool in_task_view);
/* 0.1: closes the opened note only while it is the one of `task`
   (an empty id, text[0] == '\0': as wp_close_task). */
wp_status wp_close_note(wp_core *core, wp_id task);
/* 10.7: the fold controls of the card of `task` (wp_card.fold): fold an
   unfolded card, unfold a folded one.  0.1: each acts only while the
   card is in the view (the days shown, the To-do list; not the task
   view's card) and shows that control; a fold control that has become an
   unfold control does nothing.  No edit is made, so they work in "Folder
   unavailable" mode (1.10); they open and close nothing.  The core keeps
   which cards are unfolded in memory only: every start shows every card
   folded (10.1). */
wp_status wp_fold_steps(wp_core *core, wp_id task);
wp_status wp_unfold_steps(wp_core *core, wp_id task);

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
/* 3.6, the controls of the task view: with no position. */
wp_status wp_put_on_todo(wp_core *core, wp_id task);
wp_status wp_put_on_day(wp_core *core, wp_id task, wp_day day, int part);
/* 3.6, a drag: the card of `task` dropped on the To-do list, or on part
   `part` of `day`, before the card of the task `before` that this target
   shows (the task's own card included), or at the target's end when
   `before` is NULL.  The core works out the hand position (`pos`) from
   the cards as 4.1 and 4.2 order them, so the shell passes the card the
   pointer was over, whatever its group or start time.  0.1: the drop acts
   only while `before`, when not NULL, is a visible task on that target;
   the card of `task` is shown as for wp_put_on_day. */
wp_status wp_drop_on_todo(wp_core *core, wp_id task, const wp_id *before);
wp_status wp_drop_on_day(wp_core *core, wp_id task, wp_day day, int part, const wp_id *before);
/* 3.7.  `start` is a time of day. */
wp_status wp_set_start(wp_core *core, wp_id task, int start);
wp_status wp_clear_start(wp_core *core, wp_id task);
/* 3.8.  A step is dropped before the step `before`, or at the end of the
   list of 4.3 when `before` is NULL.  wp_tick_step and wp_untick_step are
   also the tick control of a step on an unfolded card (10.7,
   wp_card.steps): the same action, the same edit. */
wp_status wp_tick_step(wp_core *core, wp_id step);
wp_status wp_untick_step(wp_core *core, wp_id step);
wp_status wp_delete_step(wp_core *core, wp_id step);
wp_status wp_move_step(wp_core *core, wp_id step, const wp_id *before);
/* 3.8: the icon control of a step of the open task view (wp_step.icon;
   docs/PLAN.md "Step icons", D-I-2 to D-I-4).  As wp_set_icon for a task:
   `icon` is a name of 10.6; the control offers only those. */
wp_status wp_set_step_icon(wp_core *core, wp_id step, const char *icon);
/* 3.8 on an occurrence (2.7; docs/PLAN.md "Repeating tasks", D-R-12):
   the tick control of `step` on the card or in the task view of `task`.
   Thursday's and Friday's cards of one series show the same step ids, so
   the control names its task; wp_tick_step(step) is the control of the
   open task view when it shows the step, else of the step's own task
   (for a step of a series that is never shown: it does nothing). */
wp_status wp_tick_step_of(wp_core *core, wp_id task, wp_id step);
wp_status wp_untick_step_of(wp_core *core, wp_id task, wp_id step);
/* 3.13: the repeat control of the open task view of `task` (shown while
   wp_screen.task_has_repeat_control).  WP_REPEAT_NEVER stops the repeat
   after this occurrence (on a task that does not repeat: nothing).  A
   task that becomes a series is replaced by its first occurrence, whose
   task view is then open.  A value outside the enum is
   WP_INVALID_ARGUMENT. */
typedef enum wp_repeat {
    WP_REPEAT_NEVER = 0,
    WP_REPEAT_DAY,
    WP_REPEAT_WEEKDAY,
    WP_REPEAT_WEEK,
    WP_REPEAT_MONTH
} wp_repeat;
wp_status wp_set_repeat(wp_core *core, wp_id task, wp_repeat repeat);
/* 3.10.  A tap on "Change" in Settings is a user action of its own
   (it commits a dirty field, 0.7, and ends "Cannot use this folder");
   the shell then shows its folder picker.  A picker the user cancels is
   reported as nothing more; one that chooses a folder as
   wp_change_folder.  WP_RESTART when the folder was changed. */
wp_status wp_change_folder_tapped(wp_core *core);
wp_status wp_change_folder(wp_core *core, const char *folder);
/* 5.6: a tap on Move in the open panel. */
wp_status wp_move_to_next_day(wp_core *core, wp_id task);
/* 6.1, 6.2: the Start control of a card, and the Stop control of the
   running card `task` (10.3; shown where wp_card.timer says so). */
wp_status wp_start_timer(wp_core *core, wp_id task);
wp_status wp_stop_timer(wp_core *core, wp_id task);
/* 6.5: "Still working", "Stop now" and "Save" of the question.  They
   are shown exactly while wp_screen.question is not NULL, whether or not
   the running card is on the screen. */
wp_status wp_still_working(wp_core *core);
wp_status wp_stop_now(wp_core *core);
wp_status wp_save_minutes_spent(wp_core *core);
/* 6.6: "Save" of "How long did it take?" in the open task view of `task`
   (wp_screen.typed_label).  `done` is the wp_screen.typed_done the
   screen showed: 0.1, only while that task's task view is open and its
   `done` is still that one. */
wp_status wp_save_typed_minutes(wp_core *core, wp_id task, int64_t done);
/* 7.3.  `stamp` is the one of the offer the user tapped (wp_undo_offer);
   an empty stamp (d[0] == '\0') is an Undo pressed while none was
   shown: as wp_close_task, only the commit of 0.7.  WP_UNDO_SEGMENT is
   the `seg` of a segment written by 6.6 (wp_card.typed_undo): `task` is
   then that segment's id. */
typedef enum wp_undo_field {
    WP_UNDO_PLACE = 0,
    WP_UNDO_LENGTH,
    WP_UNDO_DELETED,
    WP_UNDO_SEGMENT
} wp_undo_field;
/* The stamp of a slot (7.1): `l`, `c` and the install id `d`. */
typedef struct wp_stamp {
    int64_t l;
    int64_t c;
    char d[17];
} wp_stamp;
wp_status wp_undo(wp_core *core, wp_id task, wp_undo_field field, wp_stamp stamp);
/* 8.5: "Use N" and "Keep N'" of the open note of `task`.  `minutes` is
   the N the note showed (wp_screen.note_minutes): 0.1, "a 'Use N'
   control only with the same N". */
wp_status wp_use_usual(wp_core *core, wp_id task, int minutes);
wp_status wp_keep_length(wp_core *core, wp_id task);
/* 3.12, 10.2: an "Add task" control opens the add sheet on `day` and
   `part`, or on the To-do list when `day` is NULL (`part` is then not
   looked at).  Shown in the Day view, the Month view and the To-do view;
   while the add sheet is open it does nothing. */
wp_status wp_open_add(wp_core *core, const wp_day *day, int part);
/* 3.12: the controls of the open add sheet (wp_screen.add).  Each makes
   no edit but wp_add_save; each does nothing while no add sheet is open.
   wp_add_set_start and wp_add_clear_start act only while the draft is on
   a day; wp_add_delete_step only while the draft has a step with that
   key (0.1).  wp_add_save is disabled in "Folder unavailable" mode. */
wp_status wp_add_set_icon(wp_core *core, const char *icon);
wp_status wp_add_set_priority(wp_core *core, int prio);
wp_status wp_add_put_on_todo(wp_core *core);
wp_status wp_add_put_on_day(wp_core *core, wp_day day, int part);
wp_status wp_add_set_start(wp_core *core, int start);
wp_status wp_add_clear_start(wp_core *core);
wp_status wp_add_delete_step(wp_core *core, int key);
wp_status wp_add_save(wp_core *core);
wp_status wp_add_cancel(wp_core *core);
/* 3.11, 4.5: the control of a suggested task, "+" (wp_add_suggestion)
   on one that is not added, and the check (wp_take_back_suggestion) on
   one that is.  `title` and `reason` are the wp_suggestion's, as the
   screen showed them (0.1: the same key and reason, still on the page
   shown, added or not as it was).  NULL for either is
   WP_INVALID_ARGUMENT. */
wp_status wp_add_suggestion(wp_core *core, const char *title, const char *reason);
wp_status wp_take_back_suggestion(wp_core *core, const char *title, const char *reason);
/* 4.5: "Show other suggestions": the next page of suggested tasks; the
   added tasks are forgotten.  Not an edit; shown wherever the
   suggestions are, also in "Folder unavailable" mode. */
wp_status wp_show_other_suggestions(wp_core *core);

/* ---- What is shown (section 10) ------------------------------------------- */

/* The shell draws exactly this.  Members that belong to a view that is not shown, or to a task view,
   panel, note or question that is not open, are zero: NULL pointers,
   counts 0, false, all-zero ids.  It asks again after every call above,
   at least once a second while `timer_display` is on screen (10.4), and
   after each wp_time_passed (below). */

typedef enum wp_colour { WP_COLOUR_PLAIN = 0, WP_COLOUR_AMBER, WP_COLOUR_GREY } wp_colour;

typedef struct wp_text {
    const char *text;
    wp_colour colour;
    /* True for a note of 8.4 that can be opened (a tap is wp_open_note)
       and for a day line while it opens the panel (5.3; a tap is
       wp_open_panel of its day).  False for every other text. */
    bool tappable;
} wp_text;

/* A field (0.7) as it is drawn. */
typedef struct wp_input {
    const char *content;
    bool enabled; /* false in "Folder unavailable" mode (1.10) */
} wp_input;

/* Undo offers (7.5).  `text` is the whole line as the rule book writes
   it ("Changed from 30 min", WP_TEXT_SEPARATOR, "Undo"); its last word
   is the control, and a tap on it is wp_undo(task, field, stamp).
   `stamp` is not drawn.  `text` is NULL when there is no offer; `task`
   and `stamp` are then all zero. */
typedef struct wp_undo_offer {
    const char *text;
    wp_id task;
    wp_undo_field field;
    wp_stamp stamp;
} wp_undo_offer;

typedef enum wp_timer_control { WP_TIMER_NONE = 0, WP_TIMER_START, WP_TIMER_STOP } wp_timer_control;

/* 10.7.  The texts are drawn in order, joined by WP_TEXT_SEPARATOR. */
#define WP_TEXT_SEPARATOR " \xC2\xB7 "

/* 10.7: whether a card shows its steps.  WP_FOLD_NONE: the task has no
   visible step, or it is the card of the task view; no fold control. */
typedef enum wp_fold { WP_FOLD_NONE = 0, WP_FOLD_FOLDED, WP_FOLD_UNFOLDED } wp_fold;

/* A step on an unfolded card (10.7): its stored title, a tick control
   (a tap is wp_tick_step_of(card task, step), or wp_untick_step_of when
   `ticked`; wp_tick_step(step) does for a task that does not repeat)
   and its icon. */
typedef struct wp_card_step {
    wp_id step;
    const char *title;
    bool ticked;
    const char *icon; /* a name of 10.6 (2.2); drawn as wp_card.icon */
} wp_card_step;

typedef struct wp_card {
    wp_id task;
    const char *icon; /* a name of 10.6 */
    const char *title;
    bool ticked;
    const char *priority; /* "High", "Medium", "Low", or NULL */
    wp_text texts[4];
    size_t text_count;
    wp_timer_control timer;    /* 10.3 */
    const char *timer_display; /* "M:SS" (10.4), or NULL */
    wp_undo_offer length_undo; /* 7.5 */
    /* 10.7: folded (a tap on its control is wp_unfold_steps) or unfolded
       (wp_fold_steps).  `steps` are the visible steps in the order of 4.3
       while WP_FOLD_UNFOLDED; otherwise NULL and `step_count` 0. */
    wp_fold fold;
    const wp_card_step *steps;
    size_t step_count;
    /* 7.5: "Saved N · Undo" for a typed segment of the task (6.6), field
       WP_UNDO_SEGMENT, `task` the segment's id; `text` NULL when none.
       Not a control of the glance (10.8). */
    wp_undo_offer typed_undo;
    /* 3.13: the rule of an occurrence's series, WP_REPEAT_NEVER for a
       task that does not repeat or whose series stops after it. */
    wp_repeat repeat;
} wp_card;

/* A group of the To-do list (4.1): "High", "Medium", "Low", "To-do",
   then "Done" (tasks ticked since the start of today). */
typedef struct wp_group {
    const char *heading;
    const wp_card *cards;
    size_t card_count;
    int prio; /* 3 "High" ... 0 "To-do"; -1 "Done" */
    /* WP_FIELD_CREATE_TODO with `prio` as its `index`; in "Done", which
       has none, content "" and not enabled. */
    wp_input create;
} wp_group;

/* A suggested task (4.5), on the page shown. */
typedef struct wp_suggestion {
    const char *title;
    const char *icon;   /* a name of 10.6 */
    const char *reason; /* "Next step of Frames", "Usual on Sundays", ... */
    bool added;         /* true: its control is a check (wp_take_back_suggestion);
                   false: a "+" (wp_add_suggestion) */
} wp_suggestion;

/* 4.5: the texts above the suggestions. */
#define WP_SUGGESTED_HEADING "Suggested tasks"
#define WP_SUGGESTED_LINE "From your own history"

/* A part of a day of the Day view (10.2). */
typedef struct wp_part {
    const char *heading;  /* "Anytime", "Morning", ... */
    const wp_card *cards; /* 4.2 */
    size_t card_count;
    wp_input create; /* WP_FIELD_CREATE_TASK of this part */
} wp_part;

typedef struct wp_step {
    wp_id step;
    wp_input title; /* WP_FIELD_STEP_TITLE of this step */
    bool ticked;
    const char *icon; /* a name of 10.6 (2.2): its icon control, wp_set_step_icon */
} wp_step;

/* A day of the Day view (10.2). */
typedef struct wp_shown_day {
    wp_day day; /* "2026-12-07" */
    const char *weekday;
    const char *date;             /* "7 December 2026" */
    wp_text day_line;             /* 5.2; tappable: wp_open_panel(day) (5.3) */
    wp_part parts[WP_PART_COUNT]; /* always all four, in order */
    wp_undo_offer move_undo;      /* 7.5, the top of the day */
    /* 10.10, on today only, below `move_undo`: while there is a next task,
       `has_next`, its id and the line "Next: <title>", whose Start control
       is wp_start_timer(core, next).  Otherwise false, zero and NULL. */
    bool has_next;
    wp_id next;
    const char *next_text;
} wp_shown_day;

/* 10.8: a card of the glance.  `card` is drawn as a card of the view, with
   two differences: `fold` is WP_FOLD_NONE (no fold control), and `steps`
   are all the task's visible steps in the order of 4.3.  Its controls are
   wp_tick or wp_untick, wp_tick_step or wp_untick_step of a step,
   wp_start_timer or wp_stop_timer as `card.timer` says, and wp_open_task;
   0.1 finds them while the glance still shows the card with that control.
   No other control of a card (the "Undo" of `length_undo`, the note's
   wp_open_note, delete, a drag) is one of the glance. */
typedef struct wp_glance_card {
    wp_card card;
    int part;  /* 0..3: the part of its day */
    int start; /* `start` (time of day), or -1 for none */
    int len;   /* `len`, 0..1440 */
} wp_glance_card;

/* 10.8: a day of the glance: its weekday and date texts (10.2), its day
   line (5.2; never tappable here) and its cards in the order of the Day
   view (parts 0 to 3, 4.2), done ones too. */
typedef struct wp_glance_day {
    wp_day day;
    const char *weekday;
    const char *date;
    wp_text day_line;
    const wp_glance_card *cards;
    size_t card_count;
} wp_glance_day;

/* 5.3, 5.4. */
typedef struct wp_offer {
    wp_id task;
    const char *title;
    const char *length;
    wp_text lines[2];
    size_t line_count;
    bool primary; /* the Move button is blue */
} wp_offer;

/* 10.9: a task on a day of the Month view. */
typedef struct wp_chip {
    wp_id task;
    const char *icon; /* a name of 10.6 */
    const char *title;
    bool ticked;
    int part; /* 0..3: the part it is in, for a drag onto another day (10.9) */
} wp_chip;

/* 10.9: a place of the Month view's grid.  An empty place (before
   1970-01-01 or after 9999-12-31): `day.text[0]` is NUL, `number` NULL,
   no chips. */
typedef struct wp_month_day {
    wp_day day;
    const char *number; /* "7" */
    bool in_month;      /* false: a day of the week before or after the month */
    bool today;
    const wp_chip *chips; /* every visible task on the day, in the order shown */
    size_t chip_count;
} wp_month_day;

/* 10.9: the headings of the Month view's columns, Monday first. */
#define WP_MONTH_HEADINGS                                                                          \
    {                                                                                              \
        "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"                                            \
    }

/* 3.12: a draft step of the add sheet; `key` names it to
   wp_add_delete_step. */
typedef struct wp_add_step {
    int key;
    const char *title;
} wp_add_step;

/* 3.12: the open add sheet. */
typedef struct wp_add_sheet {
    wp_input title;   /* WP_FIELD_ADD_TITLE */
    const char *icon; /* a name of 10.6: its icon control */
    int prio;         /* 0..3: its priority control */
    bool on_day;      /* false: on the To-do list */
    wp_day day;       /* on_day: the day; else all zero */
    const char *date; /* on_day: "7 December 2026" (10.2); else NULL */
    int part;         /* on_day: 0..3; else -1 */
    int start;        /* a time of day, or -1 (also on the To-do list) */
    wp_input length;  /* WP_FIELD_ADD_LENGTH */
    const wp_add_step *steps;
    size_t step_count;
    wp_input create_step; /* WP_FIELD_ADD_STEP */
    bool can_save;        /* "Save" would write: enabled, and the title cleaned is not empty */
} wp_add_sheet;

/* 1.15: a line of Settings under the heading WP_DEVICES_HEADING, after
   wp_screen.this_device: "<name> · last change today", "... yesterday" or
   "... N days ago". */
typedef struct wp_device_line {
    const char *text;
} wp_device_line;

#define WP_DEVICES_HEADING "Devices"

typedef struct wp_screen {
    wp_view view;
    const char *banner; /* "Folder unavailable" (1.10), or NULL */
    bool can_edit;      /* false: every control that edits is disabled */

    /* WP_VIEW_DAY (10.2): the days shown, first the Day view's day;
       `day_count` is the number set (1, 3 or 14), less only where the days
       after the first would pass 9999-12-31.  Unset in the other views. */
    wp_shown_day days[WP_DAYS_MAX];
    size_t day_count;

    /* The To-do list (4.1), in WP_VIEW_TODO and beside the days in
       WP_VIEW_DAY (and the month in WP_VIEW_MONTH): the four priority groups always, then "Done" when it
       has a task. */
    const wp_group *groups;
    size_t group_count;
    wp_undo_offer move_undo; /* 7.5, the top of the To-do list */
    /* 4.5: under the To-do list, the suggested tasks of the page shown (at
       most WP_SUGGESTED_PAGE); none: the heading, its line and the "Show
       other suggestions" control are not shown either. */
    const wp_suggestion *suggestions;
    size_t suggestion_count;

    /* WP_VIEW_SETTINGS. */
    wp_input budgets[7];       /* Monday first */
    const char *folder;        /* absolute path */
    const char *damaged_lines; /* 1.9, or NULL */
    const char *clock_warning; /* 1.14, or NULL */
    const char *folder_error;  /* "Cannot use this folder" (3.10), or NULL */

    wp_undo_offer delete_undo; /* 7.5, bottom of the screen, every view */

    /* The task view (10.7), when open. */
    const wp_card *task; /* NULL when closed */
    wp_input task_title;
    wp_input task_length;
    wp_input create_step;
    bool task_has_start_control; /* 3.7 */
    int task_start;              /* time of day, or -1 */
    const wp_step *steps;
    size_t step_count;

    /* The panel (5.3). */
    bool panel_open;
    wp_day panel_day;       /* the day whose offers it lists; zero when closed */
    const wp_offer *offers; /* 5.5; at least one while open */
    size_t offer_count;     /* 0 when closed */

    /* The opened note (8.5), when open. */
    const char *note_use;  /* "Use N", or NULL when closed */
    const char *note_keep; /* "Keep N'" */
    wp_id note_task;       /* the task it belongs to */
    int note_minutes;      /* the N of "Use N" (8.5), for wp_use_usual */
    /* 8.6, drawn above "Use N" and "Keep N'": "Last three times: ...",
       then for a task on a day "<weekday> would ...".  Not tappable. */
    wp_text note_lines[2];
    size_t note_line_count; /* 0 when closed, else 1 or 2 */

    /* 6.5: "Did you forget this timer?", or NULL when it is not shown. */
    const char *question;
    wp_input minutes_spent; /* WP_FIELD_MINUTES_SPENT */

    /* The clock time (0.1, as the core reads the clock) at which this
       screen next changes with nothing but time passing, or INT64_MAX
       when nothing is due.  Exactly the earlier of: the moment the
       question of 6.5 comes (the running timer's `start` plus T, or the
       snooze, in minutes), while it is not shown and the app is not in
       "Folder unavailable" mode; and, in Settings, the moment the line
       of 1.14 goes (`L` - 600000), while it is shown; and the moment
       the next undo slot is emptied (7.4: the least `l` of a slot's
       stamp + 10000), while there is a slot; and, while there is no
       running card, the first moment the current time of day (10.10:
       the minutes since the start of today) reaches the `start` of a
       visible task on today whose `done` is null, of the starts after
       it, while today is not a replaced date (0.1).  INT64_MAX while
       the clock reads out of range (0.1: time stands at 0).  Not in it: the
       seconds of `timer_display` (above) and the local date (see
       wp_time_passed).  The shell calls wp_time_passed when its clock
       reaches this time. */
    int64_t next_change;

    /* WP_VIEW_MONTH (10.9): the month shown, its first day ("2026-12-01"),
       its title ("December 2026") and the places of its grid, whole weeks
       Monday first (28 to 42).  The To-do list (`groups`, `move_undo`,
       `suggestions`) is beside it, as in the Day view.  Unset in the
       other views. */
    wp_day month;
    const char *month_title;
    const wp_month_day *month_days;
    size_t month_day_count;

    /* 3.12: the add sheet, or NULL when it is closed. */
    const wp_add_sheet *add;

    /* 10.8: the glance, in every view, for widgets and notifications;
       reading it changes nothing.  glance[0] is today, glance[1] the day
       after (`glance_count` 2; 1 when today is 9999-12-31). */
    wp_glance_day glance[2];
    size_t glance_count;
    /* This install's running card (10.3), wherever its task is, as a card
       of the glance, and its run's `start`; NULL and 0 when there is none. */
    const wp_card *running;
    int64_t run_start;
    /* 10.10: the next task, while there is one (the Start control of
       wp_shown_day.next is wp_start_timer on it). */
    bool has_next;
    wp_id next;

    /* 6.6, in the open task view of a task that is untimed today: the
       label "How long did it take?", its number field
       (WP_FIELD_TYPED_MINUTES) and the task's `done`, which "Save"
       reports back (wp_save_typed_minutes; not drawn).  NULL, empty and 0
       otherwise. */
    const char *typed_label;
    wp_input typed_minutes;
    int64_t typed_done;

    /* WP_VIEW_SETTINGS (1.15): under WP_DEVICES_HEADING, "This device:
       <name>", then a line per other device, by last change descending,
       then install id; and "1 conflict copy in the folder" or "N conflict
       copies in the folder", or NULL.  NULL, NULL, 0 and NULL in the other
       views. */
    const char *this_device;
    const wp_device_line *devices;
    size_t device_count;
    const char *conflict_copies;
    /* The task view (10.7), when open: the repeat control of 3.13 and
       the rule it shows (as wp_card.repeat). */
    bool task_has_repeat_control;
    wp_repeat task_repeat;
} wp_screen;

/* Everything shown, now (the clock is read at this moment, 0.1), after
   what happens by itself has been applied (as wp_time_passed does).  The
   screen and every pointer in it stay valid until the next call on this
   core (see "Memory" at the top).  NULL when memory ran out (the screen
   of an earlier call is not valid either: a shell keeps its own copy),
   and after an exit status.  So NULL means "no screen now (out of
   memory, a cache that cannot be read, or after an exit status): keep
   drawing your last copy and ask again after the next call". */
const wp_screen *wp_screen_now(wp_core *core);

/* Time has passed (6.5, 9.1, 7.4, 1.14).  The shell calls this when its
   clock reaches wp_screen.next_change, and whenever the device's local
   date changes, the time zone changes or the clock is set, at once (the
   system tells it).  The core then applies what happens by itself: at a
   change of the local date the undo slots are emptied and the offers of
   a day now in the past go (9.1, 7.4), also when the clock goes back
   again before the next call; undo slots 10 seconds old go (7.4).  No edit is made (9.1). */
wp_status wp_time_passed(wp_core *core);

/* ---- Export (section 12) ------------------------------------------------- */

/* 12.1, 12.2: the export text, `*len` bytes of UTF-8 (not NUL-terminated),
   read from the cache now.  As wp_screen_now does, what happens by itself
   is applied first; no edit is made, no field is committed or discarded,
   and nothing shown changes.  The text belongs to the core and stays
   valid until the next call on this core.  NULL (and `*len` 0) as
   wp_screen_now returns NULL: out of memory, a cache that cannot be read,
   or after an exit status. */
const char *wp_export_text(wp_core *core, size_t *len);

#ifdef __cplusplus
}
#endif

#endif
