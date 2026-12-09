#include <string.h>

#include "views.h"

/* An id is compared by its 17 characters; the 18th byte is the NUL. */
static bool same_id(const wp_id *a, const wp_id *b)
{
    return memcmp(a->text, b->text, 17) == 0;
}

static void clear_note(wp_ui *ui)
{
    ui->note_open = false;
    memset(&ui->note_task, 0, sizeof ui->note_task);
    ui->note_minutes = 0;
}

/* The reference's _close_task: a note open while a task view is open was
   opened in it, so it closes too.  True when a task view was open. */
static bool close_task_view(wp_ui *ui)
{
    bool closed = ui->task_open;
    if (closed) {
        ui->task_open = false;
        memset(&ui->task, 0, sizeof ui->task);
        clear_note(ui);
    }
    return closed;
}

void wp_views_init(wp_ui *ui, wp_date today)
{
    memset(ui, 0, sizeof *ui);
    ui->view = WP_VIEW_DAY;
    ui->day = today;
}

bool wp_views_go(wp_ui *ui, wp_view view, wp_date day)
{
    if (view == ui->view && wp_day_compare(day, ui->day) == 0)
        return false;
    bool closed = close_task_view(ui);
    ui->panel = false;
    clear_note(ui);
    ui->view = view;
    ui->day = day;
    return closed;
}

bool wp_views_previous_day(wp_ui *ui)
{
    wp_date day;
    if (!wp_day_prev(ui->day, &day))
        day = ui->day;
    return wp_views_go(ui, WP_VIEW_DAY, day);
}

bool wp_views_next_day(wp_ui *ui)
{
    wp_date day;
    if (!wp_day_next(ui->day, &day))
        day = ui->day;
    return wp_views_go(ui, WP_VIEW_DAY, day);
}

bool wp_views_open_task(wp_ui *ui, const wp_id *task)
{
    if (ui->task_open && same_id(&ui->task, task))
        return false;
    bool closed = close_task_view(ui);
    ui->panel = false;
    clear_note(ui);
    ui->task_open = true;
    ui->task = *task;
    return closed;
}

bool wp_views_close_task(wp_ui *ui)
{
    return close_task_view(ui);
}

bool wp_views_open_panel(wp_ui *ui)
{
    if (ui->panel)
        return false;
    bool closed = close_task_view(ui);
    clear_note(ui);
    ui->panel = true;
    return closed;
}

void wp_views_close_panel(wp_ui *ui)
{
    ui->panel = false;
}

bool wp_views_open_note(wp_ui *ui, const wp_id *task, bool in_task_view, int minutes)
{
    if (ui->note_open && same_id(&ui->note_task, task))
        return false;
    bool closed = false;
    if (!in_task_view)
        closed = close_task_view(ui);
    ui->panel = false;
    ui->note_open = true;
    ui->note_task = *task;
    ui->note_minutes = minutes;
    return closed;
}

void wp_views_close_note(wp_ui *ui)
{
    clear_note(ui);
}
