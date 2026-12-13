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

static void close_panel(wp_ui *ui)
{
    ui->panel = false;
    memset(&ui->panel_day, 0, sizeof ui->panel_day);
}

void wp_views_init(wp_ui *ui, wp_date today)
{
    memset(ui, 0, sizeof *ui);
    ui->view = WP_VIEW_DAY;
    ui->day = today;
    ui->day_count = 1;
}

size_t wp_views_days(const wp_ui *ui, wp_date out[WP_DAYS_MAX])
{
    size_t n = 0;
    out[n++] = ui->day;
    while (n < (size_t)ui->day_count && n < WP_DAYS_MAX && wp_day_next(out[n - 1], &out[n]))
        n++;
    return n;
}

int wp_views_day_place(const wp_ui *ui, wp_date day)
{
    wp_date days[WP_DAYS_MAX] = {{0}};
    size_t n = wp_views_days(ui, days);
    for (size_t i = 0; i < n; i++) {
        if (wp_day_compare(days[i], day) == 0)
            return (int)i;
    }
    return -1;
}

size_t wp_views_glance_days(wp_date today, wp_date out[2])
{
    out[0] = today;
    return wp_day_next(today, &out[1]) ? 2 : 1;
}

bool wp_views_on_glance(wp_date today, wp_date day)
{
    wp_date days[2] = {{0}};
    const size_t n = wp_views_glance_days(today, days);
    return wp_day_compare(days[0], day) == 0 || (n == 2 && wp_day_compare(days[1], day) == 0);
}

bool wp_views_go(wp_ui *ui, wp_view view, wp_date day)
{
    if (view == ui->view && wp_day_compare(day, ui->day) == 0)
        return false;
    bool closed = close_task_view(ui);
    close_panel(ui);
    clear_note(ui);
    ui->view = view;
    ui->day = day;
    return closed;
}

bool wp_views_set_day_count(wp_ui *ui, int count)
{
    if (count == ui->day_count)
        return false;
    bool closed = close_task_view(ui);
    close_panel(ui);
    clear_note(ui);
    ui->day_count = count;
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
    close_panel(ui);
    clear_note(ui);
    ui->task_open = true;
    ui->task = *task;
    return closed;
}

bool wp_views_close_task(wp_ui *ui)
{
    return close_task_view(ui);
}

bool wp_views_open_panel(wp_ui *ui, wp_date day)
{
    if (ui->panel && wp_day_compare(ui->panel_day, day) == 0)
        return false;
    bool closed = close_task_view(ui);
    clear_note(ui);
    ui->panel = true;
    ui->panel_day = day;
    return closed;
}

void wp_views_close_panel(wp_ui *ui)
{
    close_panel(ui);
}

bool wp_views_open_note(wp_ui *ui, const wp_id *task, bool in_task_view, int minutes)
{
    if (ui->note_open && same_id(&ui->note_task, task))
        return false;
    bool closed = false;
    if (!in_task_view)
        closed = close_task_view(ui);
    close_panel(ui);
    ui->note_open = true;
    ui->note_task = *task;
    ui->note_minutes = minutes;
    return closed;
}

void wp_views_close_note(wp_ui *ui)
{
    clear_note(ui);
}
