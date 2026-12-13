/* Checks of WO-3.04 (core/src/views.h) against harness/vectors views.tsv:
   sequences of transitions of 10.2 run on the reference's bare Ui (refresh
   switched off): 2,000 random sequences of 40 transitions, the edges 1970-01-01
   and 9999-12-31, going where the user already is, the note opened in the task
   view and on a card, and reopening the same note.  After every transition the
   whole wp_ui and the "closed a task view" result must be the reference's.
   A row "init" starts a sequence (wp_views_init on a day), a row "step" is
   one transition:
     init SEQ DAY STATE
     step SEQ OP A1 A2 A3 CLOSED STATE
   STATE: view day task panel note note_minutes panel_day day_count ("-": no id, no day).
   open_panel has the panel's day as A1, or "-" for the first day shown (ui.day); set_day_count
   the number as A1 (docs/PLAN.md D-V-1, D-V-3). */
// covers: 10.1, 10.2, 10.9, 3.12
#include "day.h"
#include "views.h"
#include "vec.h"

static wp_id id_of(const char *text)
{
    wp_id id;
    memset(&id, 0, sizeof id);
    if (strcmp(text, "-") != 0) {
        if (strlen(text) != 17)
            vec_die("bad id %s", text);
        memcpy(id.text, text, 17);
    }
    return id;
}

static bool id_is_zero(const wp_id *id)
{
    wp_id zero;
    memset(&zero, 0, sizeof zero);
    return memcmp(id, &zero, sizeof zero) == 0;
}

static wp_date day_of(const char *text)
{
    wp_date d;
    if (!wp_day_parse((const uint8_t *)text, strlen(text), &d))
        vec_die("bad day %s", text);
    return d;
}

/* The whole state against STATE at field `at` of the row. */
static void check_state(const vec_file *v, int at, const wp_ui *ui, const char *step)
{
    wp_id task = id_of(vec_str(v, at + 2));
    wp_id note = id_of(vec_str(v, at + 4));
    vec_check((int)ui->view == vec_int(v, at), v, "10.2", "%s: view %d, want %s", step,
              (int)ui->view, vec_str(v, at));
    vec_check(wp_day_compare(ui->day, day_of(vec_str(v, at + 1))) == 0, v, "10.2",
              "%s: day %04d-%02d-%02d, want %s", step, ui->day.year, ui->day.month, ui->day.day,
              vec_str(v, at + 1));
    vec_check(ui->task_open == !id_is_zero(&task) && memcmp(&ui->task, &task, sizeof task) == 0, v,
              "10.2", "%s: task view %d of %.17s, want %s", step, ui->task_open, ui->task.text,
              vec_str(v, at + 2));
    vec_check(ui->panel == (vec_int(v, at + 3) != 0), v, "10.2", "%s: panel %d", step, ui->panel);
    vec_check(ui->note_open == !id_is_zero(&note) &&
                  memcmp(&ui->note_task, &note, sizeof note) == 0,
              v, "10.2", "%s: note %d of %.17s, want %s", step, ui->note_open, ui->note_task.text,
              vec_str(v, at + 4));
    vec_check(ui->note_minutes == vec_int(v, at + 5), v, "10.2", "%s: note minutes %d, want %s",
              step, ui->note_minutes, vec_str(v, at + 5));
    wp_date panel_day = {0, 0, 0};
    if (strcmp(vec_str(v, at + 6), "-") != 0)
        panel_day = day_of(vec_str(v, at + 6));
    vec_check(wp_day_compare(ui->panel_day, panel_day) == 0, v, "5.3",
              "%s: panel day %04d-%02d-%02d, want %s", step, ui->panel_day.year,
              ui->panel_day.month, ui->panel_day.day, vec_str(v, at + 6));
    vec_check(ui->day_count == vec_int(v, at + 7), v, "10.2", "%s: day count %d, want %s", step,
              ui->day_count, vec_str(v, at + 7));
}

int main(int argc, char **argv)
{
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "views.tsv"));
    wp_ui ui;
    long inits = 0, steps = 0;
    while (vec_next(&v)) {
        const char *what = vec_str(&v, 0);
        if (strcmp(what, "init") == 0) {
            memset(&ui, 0x01,
                   sizeof ui); /* init must set every member: none of 0x01 is a default */
            wp_views_init(&ui, day_of(vec_str(&v, 2)));
            check_state(&v, 3, &ui, "init");
            inits++;
            continue;
        }
        if (strcmp(what, "step") != 0)
            vec_die("%s:%ld: unknown row kind %s", v.path, v.number, what);
        const char *op = vec_str(&v, 2);
        bool closed = false, returns = true;
        if (strcmp(op, "go") == 0) {
            closed = wp_views_go(&ui, (wp_view)vec_int(&v, 3), day_of(vec_str(&v, 4)));
        } else if (strcmp(op, "show_previous_day") == 0) {
            closed = wp_views_previous_day(&ui);
        } else if (strcmp(op, "show_next_day") == 0) {
            closed = wp_views_next_day(&ui);
        } else if (strcmp(op, "open_task") == 0) {
            wp_id task = id_of(vec_str(&v, 3));
            closed = wp_views_open_task(&ui, &task);
        } else if (strcmp(op, "close_task") == 0) {
            closed = wp_views_close_task(&ui);
        } else if (strcmp(op, "open_panel") == 0) {
            const char *day = vec_str(&v, 3);
            closed = wp_views_open_panel(&ui, strcmp(day, "-") == 0 ? ui.day : day_of(day));
        } else if (strcmp(op, "set_day_count") == 0) {
            closed = wp_views_set_day_count(&ui, (int)vec_int(&v, 3));
        } else if (strcmp(op, "close_panel") == 0) {
            wp_views_close_panel(&ui);
            returns = false;
        } else if (strcmp(op, "open_note") == 0) {
            wp_id task = id_of(vec_str(&v, 3));
            closed = wp_views_open_note(&ui, &task, vec_int(&v, 4) != 0, (int)vec_int(&v, 5));
        } else if (strcmp(op, "close_note") == 0) {
            wp_views_close_note(&ui);
            returns = false;
        } else {
            vec_die("%s:%ld: unknown operation %s", v.path, v.number, op);
        }
        if (returns)
            vec_check(closed == (vec_int(&v, 6) != 0), &v, "10.2",
                      "%s: closed a task view %d, want %s", op, closed, vec_str(&v, 6));
        check_state(&v, 7, &ui, op);
        steps++;
    }
    /* The days shown are WP_DAYS_MAX at most whatever day_count says (views.h wp_views_days: 1 to
       WP_DAYS_MAX), and stop at 9999-12-31. */
    wp_views_init(&ui, day_of("2026-12-08"));
    ui.day_count = WP_DAYS_MAX + 6;
    wp_date days[WP_DAYS_MAX];
    size_t shown = wp_views_days(&ui, days);
    vec_check(shown == WP_DAYS_MAX &&
                  wp_day_compare(days[WP_DAYS_MAX - 1], day_of("2026-12-21")) == 0,
              NULL, "10.2", "a day_count above %d showed %zu days", (int)WP_DAYS_MAX, shown);
    ui.day = day_of("9999-12-29");
    ui.day_count = 14;
    shown = wp_views_days(&ui, days);
    vec_check(shown == 3 && wp_day_compare(days[2], day_of("9999-12-31")) == 0, NULL, "10.2",
              "14 days from 9999-12-29 showed %zu", shown);
    /* 10.9: the month before and after, at the ends of the range and of a year. */
    static const struct {
        const char *month, *before, *after;
    } months[] = {{"1970-01-01", NULL, "1970-02-01"},
                  {"1970-02-01", "1970-01-01", "1970-03-01"},
                  {"2027-01-01", "2026-12-01", "2027-02-01"},
                  {"2026-12-01", "2026-11-01", "2027-01-01"},
                  {"9999-12-01", "9999-11-01", NULL}};
    for (size_t i = 0; i < sizeof months / sizeof months[0]; i++) {
        wp_date m = day_of(months[i].month), got = {0, 0, 0};
        bool ok = wp_views_month_before(m, &got);
        vec_check(months[i].before == NULL
                      ? !ok
                      : ok && wp_day_compare(got, day_of(months[i].before)) == 0,
                  NULL, "10.9", "the month before %s", months[i].month);
        ok = wp_views_month_after(m, &got);
        vec_check(months[i].after == NULL ? !ok
                                          : ok && wp_day_compare(got, day_of(months[i].after)) == 0,
                  NULL, "10.9", "the month after %s", months[i].month);
    }
    /* 10.9: whole weeks from Monday; February of a leap year by 4, by 400, and of 2100 (not; it starts on a Monday). */
    static const struct {
        const char *month, *last;
        size_t n;
    } grids[] = {{"2024-02-01", "2024-03-03", 35},
                 {"2000-02-01", "2000-03-05", 35},
                 {"2100-02-01", "2100-02-28", 28},
                 {"2026-02-01", "2026-03-01", 35}};
    for (size_t i = 0; i < sizeof grids / sizeof grids[0]; i++) {
        wp_date g[42];
        size_t n = wp_views_month_grid(day_of(grids[i].month), g);
        vec_check(n == grids[i].n && wp_day_compare(g[n - 1], day_of(grids[i].last)) == 0, NULL,
                  "10.9", "the grid of %s: %zu places", grids[i].month, n);
    }
    /* 3.12: "Add task" while the sheet is open does nothing. */
    wp_views_init(&ui, day_of("2026-12-08"));
    vec_check(!wp_views_open_add(&ui) && ui.add_open && !wp_views_open_add(&ui) && ui.add_open,
              NULL, "3.12", "a second open of the add sheet");
    vec_check(inits > 2000 && steps > 80000, NULL, "10.2", "%ld sequences, %ld transitions", inits,
              steps);
    return vec_done("views");
}
