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

static bool same_date(wp_date a, wp_date b)
{
    return a.year == b.year && a.month == b.month && a.day == b.day;
}

/* The change of 10.2 that closes the task view, the panel, an opened note
   and the add sheet; true when a task view was open. */
static bool close_all(wp_ui *ui)
{
    bool closed = close_task_view(ui);
    close_panel(ui);
    clear_note(ui);
    ui->add_open = false;
    return closed;
}

static bool go_to(wp_ui *ui, wp_view view, wp_date day, wp_date month)
{
    if (view == ui->view && same_date(day, ui->day) && same_date(month, ui->month))
        return false;
    bool closed = close_all(ui);
    ui->view = view;
    ui->day = day;
    ui->month = month;
    return closed;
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
    const wp_date none = {0, 0, 0};
    return go_to(ui, view, day, view == WP_VIEW_MONTH ? wp_views_month_of(day) : none);
}

bool wp_views_go_month(wp_ui *ui, wp_date month)
{
    return go_to(ui, WP_VIEW_MONTH, ui->day, month);
}

wp_date wp_views_month_of(wp_date d)
{
    d.day = 1;
    return d;
}

bool wp_views_month_before(wp_date month, wp_date *out)
{
    if (month.year == 1970 && month.month == 1)
        return false;
    *out = month.month > 1 ? (wp_date){month.year, month.month - 1, 1}
                           : (wp_date){month.year - 1, 12, 1};
    return true;
}

bool wp_views_month_after(wp_date month, wp_date *out)
{
    if (month.year == 9999 && month.month == 12)
        return false;
    *out = month.month < 12 ? (wp_date){month.year, month.month + 1, 1}
                            : (wp_date){month.year + 1, 1, 1};
    return true;
}

bool wp_views_in_range(wp_date d)
{
    return d.year >= 1970 && d.year <= 9999;
}

/* The day after `d` by plain calendar arithmetic, also past 9999-12-31. */
static wp_date grid_next(wp_date d)
{
    static const int lengths[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    bool leap = (d.year % 4 == 0 && d.year % 100 != 0) || d.year % 400 == 0;
    int last = d.month == 2 && leap ? 29 : lengths[d.month - 1];
    if (d.day < last)
        return (wp_date){d.year, d.month, d.day + 1};
    return d.month < 12 ? (wp_date){d.year, d.month + 1, 1} : (wp_date){d.year + 1, 1, 1};
}

/* The day before `d` by plain calendar arithmetic, also before 1970-01-01. */
static wp_date grid_prev(wp_date d)
{
    if (d.day > 1)
        return (wp_date){d.year, d.month, d.day - 1};
    wp_date m = d.month > 1 ? (wp_date){d.year, d.month - 1, 1} : (wp_date){d.year - 1, 12, 1};
    while (grid_next(m).month == m.month)
        m = grid_next(m);
    return m;
}

size_t wp_views_month_grid(wp_date month, wp_date out[42])
{
    wp_date d = month;
    for (int back = wp_day_weekday(month); back > 0; back--) /* the Monday on or before */
        d = grid_prev(d);
    size_t n = 0;
    for (;;) {
        out[n++] = d;
        wp_date next = grid_next(d);
        bool after =
            next.year > month.year || (next.year == month.year && next.month > month.month);
        if (n % 7 == 0 && after)
            return n;
        d = next;
    }
}

bool wp_views_set_day_count(wp_ui *ui, int count)
{
    if (count == ui->day_count)
        return false;
    bool closed = close_all(ui);
    ui->day_count = count;
    return closed;
}

bool wp_views_open_add(wp_ui *ui)
{
    if (ui->add_open)
        return false;
    bool closed = close_task_view(ui);
    close_panel(ui);
    clear_note(ui);
    ui->add_open = true;
    return closed;
}

void wp_views_close_add(wp_ui *ui)
{
    ui->add_open = false;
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
    bool closed = close_all(ui);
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
    ui->add_open = false;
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
    ui->add_open = false;
    ui->note_open = true;
    ui->note_task = *task;
    ui->note_minutes = minutes;
    return closed;
}

void wp_views_close_note(wp_ui *ui)
{
    clear_note(ui);
}
