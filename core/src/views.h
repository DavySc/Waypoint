#ifndef WP_VIEWS_H
#define WP_VIEWS_H

#include "waypoint.h"
#include "day.h"
#include <stdbool.h>

/* core/src/views.h: which view and day are shown and what is open on top
   of them (10.1 last sentence, 10.2; the opening and closing of 5.3, 8.5
   and 10.7).  Plain state owned by value: no pointers, no allocation.
   Whether a control is shown, and what is inside a view, is not here. */
typedef struct wp_ui {
    wp_view view;
    wp_date day;      /* the day of the Day view; kept while another view is shown (10.2) */
    bool task_open;   /* a task view is open ... */
    wp_id task;       /* ... of this task; all zero when none */
    bool panel;       /* the panel (5.3) is open */
    bool note_open;   /* a note (8.5) is open ... */
    wp_id note_task;  /* ... of this task; all zero when none */
    int note_minutes; /* ... with this N of "Use N" (8.5); 0 when none */
} wp_ui;

/* 10.1: the Day view on `today`, nothing open. */
void wp_views_init(wp_ui *ui, wp_date today);

/* Each function below is one change of 10.2.  It returns true when it
   closed a task view: the caller then discards that view's fields (0.7). */

/* Go to `view` with the Day view's day `day`.  When view and day are the
   ones shown, nothing.  Otherwise the task view, the panel and an opened
   note close, then view and day are set. */
bool wp_views_go(wp_ui *ui, wp_view view, wp_date day);
/* wp_views_go(WP_VIEW_DAY, the day before / after ui->day); on
   1970-01-01 / 9999-12-31 the same day, so nothing happens. */
bool wp_views_previous_day(wp_ui *ui);
bool wp_views_next_day(wp_ui *ui);
/* The task view of `task`: nothing when it is the one open; otherwise
   any other task view closes, the panel and an opened note close, and
   this one opens. */
bool wp_views_open_task(wp_ui *ui, const wp_id *task);
/* Close the task view; an opened note closes with it.  None open:
   nothing, false. */
bool wp_views_close_task(wp_ui *ui);
/* Open the panel: nothing when it is open; otherwise the task view and
   an opened note close. */
bool wp_views_open_panel(wp_ui *ui);
void wp_views_close_panel(wp_ui *ui);
/* Open the note of `task` with N `minutes`: nothing when the note of
   that task is open (its N stays); otherwise the panel and any other
   note close, the task view closes unless `in_task_view`, and the note
   opens. */
bool wp_views_open_note(wp_ui *ui, const wp_id *task, bool in_task_view, int minutes);
void wp_views_close_note(wp_ui *ui);

#endif /* WP_VIEWS_H */
