/*
 * One user action or host event, as the UI thread hands it to the core
 * thread (STYLE.md CONV-12).  An action names what the user used as the
 * screen showed it (spec/STACK.md), so it carries ids and stamps, never
 * pointers into a screen.
 *
 * `text` and `text2` are heap strings that the action owns: the UI thread
 * allocates them, the queue moves the action, and the core thread frees
 * them with wpw_action_free after the call.  Nothing else in an action
 * points anywhere.
 */
#ifndef WPW_ACTION_H
#define WPW_ACTION_H

#include "waypoint.h"

typedef enum wpw_action_kind {
    WPW_ACT_FIELD_CHANGED = 0, /* field, text = content, text2 = before or NULL */
    WPW_ACT_FIELD_ENTER,       /* field */
    WPW_ACT_SHOW_VIEW,         /* n = wp_view */
    WPW_ACT_PREVIOUS_DAY,
    WPW_ACT_NEXT_DAY,
    WPW_ACT_TODAY,
    WPW_ACT_OPEN_TASK,  /* id */
    WPW_ACT_CLOSE_TASK, /* id */
    WPW_ACT_OPEN_PANEL, /* day */
    WPW_ACT_CLOSE_PANEL,
    WPW_ACT_OPEN_NOTE,    /* id, flag = in task view */
    WPW_ACT_CLOSE_NOTE,   /* id */
    WPW_ACT_SET_ICON,     /* id, text = icon name */
    WPW_ACT_SET_PRIORITY, /* id, n = prio */
    WPW_ACT_TICK,         /* id */
    WPW_ACT_UNTICK,       /* id */
    WPW_ACT_DELETE_TASK,  /* id */
    WPW_ACT_PUT_ON_TODO,  /* id */
    WPW_ACT_PUT_ON_DAY,   /* id, day, n = part */
    WPW_ACT_DROP_ON_TODO, /* id, id2 = before, flag = has before (3.6, a drag) */
    WPW_ACT_DROP_ON_DAY,  /* id, day, n = part, id2 = before, flag = has before */
    WPW_ACT_SET_START,    /* id, n = time of day */
    WPW_ACT_CLEAR_START,  /* id */
    WPW_ACT_TICK_STEP,    /* id = step */
    WPW_ACT_UNTICK_STEP,  /* id = step */
    WPW_ACT_DELETE_STEP,  /* id = step */
    WPW_ACT_MOVE_STEP,    /* id = step, id2 = before, flag = has before */
    WPW_ACT_CHANGE_FOLDER_TAPPED,
    WPW_ACT_CHANGE_FOLDER,    /* text = folder */
    WPW_ACT_MOVE_TO_NEXT_DAY, /* id */
    WPW_ACT_START_TIMER,      /* id */
    WPW_ACT_STOP_TIMER,       /* id */
    WPW_ACT_STILL_WORKING,
    WPW_ACT_STOP_NOW,
    WPW_ACT_SAVE_MINUTES_SPENT,
    WPW_ACT_UNDO,        /* id, undo_field, stamp */
    WPW_ACT_USE_USUAL,   /* id, n = minutes */
    WPW_ACT_KEEP_LENGTH, /* id */
    /* id: put on today's Anytime (3.6).  The core thread fills in today
       as the host's clock reads it when it applies the action, so a tap
       just after midnight goes on the new day. */
    WPW_ACT_PUT_ON_TODAY,
    WPW_ACT_ADD_SUGGESTION,         /* text = title, text2 = reason (3.11, 4.5) */
    WPW_ACT_TAKE_BACK_SUGGESTION,   /* text = title, text2 = reason (3.11) */
    WPW_ACT_SHOW_OTHER_SUGGESTIONS, /* 4.5 */
    WPW_ACT_FOLD_STEPS,             /* id: fold the card's steps (10.7) */
    WPW_ACT_UNFOLD_STEPS,           /* id */
    WPW_ACT_SET_STEP_ICON,          /* id = step, text = icon (3.8) */
    /* 12.1: text = where to write the export text (UTF-8; on Windows
       WTF-8).  Not a user action of the core: the core thread asks
       wp_export_text and writes it with wpw_core_thread.write_file; the
       next screens carry the result (wpw_snapshot.export_seq). */
    WPW_ACT_EXPORT,
    /* The Month view (10.9) and the add sheet (3.12). */
    WPW_ACT_PREVIOUS_MONTH,
    WPW_ACT_NEXT_MONTH,
    WPW_ACT_THIS_MONTH,
    WPW_ACT_SHOW_DAY,         /* day: a day of the month shown, in the Day view */
    WPW_ACT_OPEN_ADD,         /* flag = on a day: day, n = part; else the To-do list */
    WPW_ACT_ADD_SET_ICON,     /* text = icon name */
    WPW_ACT_ADD_SET_PRIORITY, /* n = prio */
    WPW_ACT_ADD_PUT_ON_TODO,
    WPW_ACT_ADD_PUT_ON_DAY, /* day, n = part */
    WPW_ACT_ADD_SET_START,  /* n = time of day */
    WPW_ACT_ADD_CLEAR_START,
    WPW_ACT_ADD_DELETE_STEP, /* n = the draft step's key */
    WPW_ACT_ADD_SAVE,
    WPW_ACT_ADD_CANCEL,
    /* Repeating tasks (docs/PLAN.md "Repeating tasks"). */
    WPW_ACT_SET_REPEAT,     /* id, n = wp_repeat */
    WPW_ACT_TICK_STEP_OF,   /* id = the card's task, id2 = step */
    WPW_ACT_UNTICK_STEP_OF, /* id = the card's task, id2 = step */
    /* Host events, not user actions. */
    WPW_ACT_FOLDER_CHANGED, /* a file in the folder changed (1.8) */
    WPW_ACT_TIME_PASSED,    /* the date, zone or clock changed */
    WPW_ACT_SET_DAY_COUNT,  /* n = 1, 3 or 14 (the view switch) */
    WPW_ACT_QUIT,           /* the window closes: the core thread closes the core and ends */
    WPW_ACT_COUNT
} wpw_action_kind;

typedef struct wpw_action {
    wpw_action_kind kind;
    wp_field field;
    wp_id id;
    wp_id id2;
    wp_day day;
    int n;
    bool flag;
    wp_undo_field undo_field;
    wp_stamp stamp;
    char *text;
    char *text2;
} wpw_action;

/* Frees the texts the action owns; accepts NULL. */
void wpw_action_free(wpw_action *action);

#endif
