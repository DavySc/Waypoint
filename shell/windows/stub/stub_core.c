/*
 * Stub core for the Windows shell (docs/PLAN.md "Dependency graph": the
 * shells start against a stub core that returns fixed wp_screen values).
 *
 * It implements every function of waypoint.h with a small in-memory set
 * of sample tasks, so that each view, the task view and the panel can be
 * drawn and clicked through before the real core has them.  It is NOT the
 * rule book: texts and orders are close to SPEC.md but not checked
 * against it, nothing is written to the folder, and nothing survives a
 * restart.  The real core replaces this file when it implements the API
 * (shell/windows/CMakeLists.txt, WPW_CORE); it stays as a test aid.
 */
#include "waypoint.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_TASKS 64
#define MAX_STEPS 8
#define TEXT_CAP 256
#define ARENA_CAP 65536

typedef struct stub_step {
    wp_id id;
    char title[TEXT_CAP];
    char icon[16];
    bool done;
    bool deleted;
} stub_step;

typedef struct stub_task {
    wp_id id;
    char title[TEXT_CAP];
    char icon[16];
    int prio;
    int len;
    int len_before; /* 7.5: the length an Undo puts back */
    bool len_undo;  /* that Undo is on offer */
    int start;      /* -1: none */
    long day;       /* days since 1970-01-01; -1: on the To-do list */
    int part;
    bool done;
    bool deleted;
    long created;
    long pos;         /* the hand position (3.6); 0: none */
    wp_repeat repeat; /* 3.13: the stub keeps the rule on the task, no occurrences */
    stub_step steps[MAX_STEPS];
    size_t step_count;
    /* "Usually" (8.2-8.4) as sample data: U (0: none), the last three
       times (8.6), and `kept` (8.5 "Keep"). */
    int usual;
    const char *runs;
    int kept;
    bool guess;    /* "· guess" (no U) */
    bool unfolded; /* 10.7: its card shows its steps (view state) */
} stub_task;

struct wp_core {
    wp_host host;
    wp_view view;
    long day;       /* the Day view's day, the first shown */
    int day_count;  /* 1, 3 or 14 (wp_set_day_count) */
    long panel_day; /* the day whose offers the panel lists */
    long today;
    int open_task; /* index, or -1 */
    bool panel_open;
    stub_task tasks[MAX_TASKS];
    size_t task_count;
    long next_id;
    long clock;
    int budget[7];
    char device_name[TEXT_CAP]; /* 1.15: wp_set_device_name; "" = none given */
    /* Field contents the shell reported. */
    char create_part[WP_DAYS_MAX * WP_PART_COUNT][TEXT_CAP]; /* day * 4 + part */
    char create_todo[WP_PRIO_COUNT][TEXT_CAP];               /* by priority */
    char create_step[TEXT_CAP];
    char task_title[TEXT_CAP];
    char task_length[TEXT_CAP];
    char budget_text[7][TEXT_CAP];
    int note_task;    /* the opened note (8.5): its task, or -1 */
    int note_n;       /* its N */
    int deleted_task; /* for the delete Undo line, or -1 */
    int moved_task;   /* for the move Undo line, or -1 */
    long moved_from;
    /* The screen and the texts it points to, rebuilt per call. */
    wp_screen screen;
    wp_card cards[WP_DAYS_MAX][WP_PART_COUNT][MAX_TASKS];
    wp_card todo_cards[5][MAX_TASKS];
    wp_group groups[5];
    /* 4.5: the design's six suggestions in two pages (Desktop.dc.html), added or not. */
    bool empty; /* WPW_STUB_EMPTY: no sample data, no suggestion */
    int sug_page;
    bool sug_added[6];
    wp_suggestion sugs[WP_SUGGESTED_PAGE];
    wp_card task_card;
    wp_step steps[MAX_STEPS];
    wp_offer offers[MAX_TASKS];
    wp_card_step card_steps[MAX_TASKS][MAX_STEPS]; /* by task index */
    /* 10.9: the Month view's month (its first day); 3.12: the add sheet's draft. */
    long month;
    bool add_open;
    bool add_on_day;
    long add_day;
    int add_part, add_start, add_prio, add_next_key;
    char add_icon[16];
    char add_title[TEXT_CAP];
    char add_length[TEXT_CAP];
    char add_step_text[TEXT_CAP];
    int add_keys[MAX_STEPS];
    char add_step_titles[MAX_STEPS][TEXT_CAP];
    size_t add_step_count;
    wp_month_day month_days[42];
    wp_chip chips[MAX_TASKS];
    wp_add_sheet add_sheet;
    wp_add_step add_steps[MAX_STEPS];
    char arena[ARENA_CAP];
    size_t arena_used;
};

static const char *const WEEKDAYS[7] = {"Monday", "Tuesday",  "Wednesday", "Thursday",
                                        "Friday", "Saturday", "Sunday"};
static const char *const MONTHS[12] = {"January",   "February", "March",    "April",
                                       "May",       "June",     "July",     "August",
                                       "September", "October",  "November", "December"};
static const char *const PARTS[WP_PART_COUNT] = {"Anytime", "Morning", "Afternoon", "Evening"};
static const char *const PRIOS[4] = {"No priority", "Low", "Medium", "High"};

/* ---- Days ------------------------------------------------------------- */

/* Days since 1970-01-01 of a civil date (Howard Hinnant's algorithm). */
static long days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    long yoe = y - era * 400;
    long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static void civil_from_days(long z, int *y, int *m, int *d)
{
    z += 719468;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    long doe = z - era * 146097;
    long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yoe + era * 400 + (*m <= 2));
}

static int weekday(long day)
{
    /* 1970-01-01 was a Thursday (3 with Monday 0). */
    long w = (day + 3) % 7;
    return (int)(w < 0 ? w + 7 : w);
}

static wp_day day_text(long day)
{
    wp_day out;
    int y, m, d;
    civil_from_days(day, &y, &m, &d);
    snprintf(out.text, sizeof out.text, "%04d-%02d-%02d", y, m, d);
    return out;
}

static long parse_day(wp_day day)
{
    int y = 0, m = 0, d = 0;
    if (sscanf(day.text, "%4d-%2d-%2d", &y, &m, &d) != 3) {
        return -1;
    }
    return days_from_civil(y, m, d);
}

/* ---- Texts -------------------------------------------------------------- */

static const char *fmt(wp_core *c, const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    char *at = c->arena + c->arena_used;
    size_t room = ARENA_CAP - c->arena_used;
    int n = vsnprintf(at, room, f, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= room) {
        return "";
    }
    c->arena_used += (size_t)n + 1;
    return at;
}

/* 0.4, near enough: "45 min", "1 h", "1 h 30". */
static const char *minutes(wp_core *c, int n)
{
    if (n < 60) {
        return fmt(c, "%d min", n);
    }
    if (n % 60 == 0) {
        return fmt(c, "%d h", n / 60);
    }
    return fmt(c, "%d h %d", n / 60, n % 60);
}

/* ---- Tasks -------------------------------------------------------------- */

static wp_id new_id(wp_core *c, char kind)
{
    wp_id id;
    snprintf(id.text, sizeof id.text, "%c%016lx", kind, (unsigned long)++c->next_id);
    return id;
}

static stub_task *add(wp_core *c, long day, int part, const char *title, const char *icon, int len,
                      int start, int prio);

/* 4.5: the design's suggestions (Desktop.dc.html), three to a page. */
typedef struct stub_sug {
    const char *title, *icon, *reason;
} stub_sug;
static const stub_sug STUB_SUGS[6] = {
    {"Run the frame tests", "code", "Next step of Frames"},
    {"Long run", "run", "Usual on Sundays"},
    {"Plan tomorrow", "task", "Usual in the evening"},
    {"All-caps [ID] names", "code", "Usual on Mondays"},
    {"Anki reviews", "cards", "Usual in the morning"},
    {"Stretch", "run", "Usual in the evening"},
};

static void add_task_stub(wp_core *c, const char *title, const char *icon)
{
    (void)add(c, -1, 0, title, icon, 0, -1, 0);
}

static stub_task *add(wp_core *c, long day, int part, const char *title, const char *icon, int len,
                      int start, int prio)
{
    if (c->task_count == MAX_TASKS) {
        return NULL;
    }
    stub_task *t = &c->tasks[c->task_count++];
    memset(t, 0, sizeof *t);
    t->id = new_id(c, 't');
    snprintf(t->title, sizeof t->title, "%s", title);
    snprintf(t->icon, sizeof t->icon, "%s", icon);
    t->len = len;
    t->start = start;
    t->day = day;
    t->part = part;
    t->prio = prio;
    t->created = ++c->clock;
    return t;
}

static void add_step(wp_core *c, stub_task *t, const char *title, bool done)
{
    if (t == NULL || t->step_count == MAX_STEPS) {
        return;
    }
    stub_step *s = &t->steps[t->step_count++];
    s->id = new_id(c, 's');
    snprintf(s->title, sizeof s->title, "%s", title);
    snprintf(s->icon, sizeof s->icon, "%s", "task");
    s->done = done;
}

static void seed(wp_core *c)
{
    long d = c->today;
    stub_task *t;
    t = add(c, d, 0, "Decide the kittymax rewrite", "ask", 20, -1, 0);
    t->guess = true;
    t = add(c, d, 1, "Day job", "task", 180, 540, 0);
    t->done = true;
    t = add(c, d, 1, "Run", "run", 45, -1, 0);
    t->done = true;
    t = add(c, d, 2, "Frames: one ready() per frame", "code", 60, -1, 0);
    add_step(c, t, "Find every ready() call", true);
    add_step(c, t, "Move the call into the frame loop", true);
    add_step(c, t, "Run the frame tests", false);
    t = add(c, d, 2, "All-caps [ID] names", "code", 90, -1, 0);
    t->usual = 130;
    t->runs = "2 h 5" WP_TEXT_SEPARATOR "2 h 20" WP_TEXT_SEPARATOR "2 h 10";
    add(c, d, 3, "Anki reviews", "cards", 15, -1, 0);
    add(c, d + 1, 1, "Day job", "task", 180, 540, 0);
    add(c, d + 1, 1, "Intervals, 6 \xC3\x97 800 m", "run", 60, 720, 0);
    t = add(c, d + 1, 2, "Diagnostics: undercurl face", "code", 30, -1, 0);
    t->usual = 50;
    t->runs = "45 min" WP_TEXT_SEPARATOR "55 min" WP_TEXT_SEPARATOR "50 min";
    add(c, d + 1, 3, "Anki reviews", "cards", 15, -1, 0);
    add(c, -1, 0, "Extension empties the document when bombus dies", "code", 60, -1, 3);
    t = add(c, -1, 0, "-- fmt: offset is read as fmt: off", "code", 45, -1, 2);
    add_step(c, t, "Write a failing test", false);
    add(c, -1, 0, "Diagnostics: undercurl face", "code", 30, -1, 2);
    add(c, -1, 0, "Book the next 10K plan block", "run", 10, -1, 1);
    add(c, -1, 0, "Renew the domain", "home", 5, -1, 0);
}

static bool visible(const stub_task *t)
{
    return !t->deleted && t->title[0] != '\0';
}

static int find(wp_core *c, wp_id id)
{
    for (size_t i = 0; i < c->task_count; i++) {
        if (strcmp(c->tasks[i].id.text, id.text) == 0 && visible(&c->tasks[i])) {
            return (int)i;
        }
    }
    return -1;
}

static stub_step *find_step(wp_core *c, wp_id id)
{
    for (size_t i = 0; i < c->task_count; i++) {
        for (size_t s = 0; s < c->tasks[i].step_count; s++) {
            stub_step *st = &c->tasks[i].steps[s];
            if (strcmp(st->id.text, id.text) == 0 && !st->deleted) {
                return st;
            }
        }
    }
    return NULL;
}

static int load(wp_core *c, long day)
{
    int sum = 0;
    for (size_t i = 0; i < c->task_count; i++) {
        if (visible(&c->tasks[i]) && c->tasks[i].day == day) {
            sum += c->tasks[i].len;
        }
    }
    return sum;
}

static int free_of(wp_core *c, long day)
{
    return c->budget[weekday(day)] - load(c, day);
}

static bool offered(wp_core *c, const stub_task *t, long day)
{
    return visible(t) && t->day == day && day >= c->today && !t->done && t->start < 0 &&
           t->len > 0 && free_of(c, day) < 0;
}

static void close_overlays(wp_core *c)
{
    c->open_task = -1;
    c->panel_open = false;
    c->add_open = false;
}

/* ---- Screen ------------------------------------------------------------- */

/* 8.4: a tappable "usually N" note. */
static bool has_note(const stub_task *t)
{
    int diff = t->usual - t->len;
    return !t->done && t->len > 0 && t->usual > 0 && (diff < 0 ? -diff : diff) >= 10;
}

static void make_card(wp_core *c, wp_card *k, const stub_task *t, bool in_view)
{
    memset(k, 0, sizeof *k);
    k->task = t->id;
    k->icon = t->icon;
    k->title = t->title;
    k->ticked = t->done;
    k->priority = t->prio > 0 ? PRIOS[t->prio] : NULL;
    k->repeat = t->repeat;
    if (t->start >= 0) {
        k->texts[k->text_count++] =
            (wp_text){fmt(c, "%02d:%02d", t->start / 60, t->start % 60), WP_COLOUR_PLAIN, false};
    }
    if (t->len > 0) {
        k->texts[k->text_count++] = (wp_text){minutes(c, t->len), WP_COLOUR_PLAIN, false};
    }
    if (!t->done && t->len > 0 && t->guess) {
        k->texts[k->text_count++] = (wp_text){"guess", WP_COLOUR_GREY, false};
    } else if (has_note(t)) {
        k->texts[k->text_count++] =
            (wp_text){fmt(c, "usually %s", minutes(c, t->usual)),
                      t->kept == t->usual ? WP_COLOUR_GREY : WP_COLOUR_AMBER, true};
    }
    size_t n = 0, done = 0;
    for (size_t s = 0; s < t->step_count; s++) {
        if (!t->steps[s].deleted) {
            n++;
            done += t->steps[s].done;
        }
    }
    if (n > 0) {
        k->texts[k->text_count++] = (wp_text){fmt(c, "%zu/%zu", done, n), WP_COLOUR_PLAIN, false};
    }
    /* 10.7: a card in the view with steps has a fold control. */
    if (n > 0 && in_view) {
        k->fold = t->unfolded ? WP_FOLD_UNFOLDED : WP_FOLD_FOLDED;
    }
    if (k->fold == WP_FOLD_UNFOLDED) {
        wp_card_step *out = c->card_steps[t - c->tasks];
        for (size_t s = 0; s < t->step_count; s++) {
            if (!t->steps[s].deleted) {
                out[k->step_count++] = (wp_card_step){t->steps[s].id, t->steps[s].title,
                                                      t->steps[s].done, t->steps[s].icon};
            }
        }
        k->steps = out;
    }
    k->timer = WP_TIMER_NONE;
    if (t->len_undo) {
        k->length_undo.text = t->len_before > 0 ? fmt(c, "Changed from %s" WP_TEXT_SEPARATOR "Undo",
                                                      minutes(c, t->len_before))
                                                : "Changed from no length" WP_TEXT_SEPARATOR "Undo";
        k->length_undo.task = t->id;
        k->length_undo.field = WP_UNDO_LENGTH;
    }
}

static int by_order(const void *a, const void *b)
{
    const stub_task *x = *(const stub_task *const *)a;
    const stub_task *y = *(const stub_task *const *)b;
    int xs = x->start >= 0 ? 0 : 1, ys = y->start >= 0 ? 0 : 1;
    if (xs != ys) {
        return xs - ys;
    }
    if (xs == 0 && x->start != y->start) {
        return x->start - y->start;
    }
    if (xs == 1 && x->pos != y->pos) {
        /* 4.2: by hand first, by `pos` */
        return x->pos == 0 ? 1 : y->pos == 0 ? -1 : (x->pos > y->pos) - (x->pos < y->pos);
    }
    return (x->created > y->created) - (x->created < y->created);
}

/* 4.1 inside a group. */
static int by_hand(const void *a, const void *b)
{
    const stub_task *x = *(const stub_task *const *)a;
    const stub_task *y = *(const stub_task *const *)b;
    if (x->pos != y->pos) {
        return x->pos == 0 ? 1 : y->pos == 0 ? -1 : (x->pos > y->pos) - (x->pos < y->pos);
    }
    return (x->created > y->created) - (x->created < y->created);
}

/* The tasks a target shows, in order: part `part` of `day`, or the To-do
   group of `prio` when day < 0. */
static size_t target_tasks(wp_core *c, long day, int part, int prio, stub_task **list)
{
    size_t n = 0;
    for (size_t i = 0; i < c->task_count; i++) {
        stub_task *t = &c->tasks[i];
        /* The To-do list (4.1): prio < 0 is "Done" (the stub keeps no day, so every done
           task with no day). */
        bool in = day >= 0 ? t->part == part : prio < 0 ? t->done : !t->done && t->prio == prio;
        if (visible(t) && t->day == day && in) {
            list[n++] = t;
        }
    }
    qsort((void *)list, n, sizeof list[0], day < 0 ? by_hand : by_order);
    return n;
}

/* "Moved X to Tuesday · Undo" (7.5), where the moved task was. */
static void move_line(wp_core *c, wp_undo_offer *u)
{
    const stub_task *t = &c->tasks[c->moved_task];
    const char *to = t->day < 0 ? "To-do" : WEEKDAYS[weekday(t->day)];
    u->text = fmt(c, "Moved %s to %s" WP_TEXT_SEPARATOR "Undo", t->title, to);
    u->task = t->id;
    u->field = WP_UNDO_PLACE;
}

static void build(wp_core *c)
{
    wp_screen *s = &c->screen;
    memset(s, 0, sizeof *s);
    c->arena_used = 0;
    s->view = c->view;
    s->can_edit = true;
    s->next_change = INT64_MAX;

    if (c->view == WP_VIEW_DAY) {
        bool panel_any = false;
        s->day_count = (size_t)c->day_count;
        for (int k = 0; k < c->day_count; k++) {
            long day = c->day + k;
            wp_shown_day *sd = &s->days[k];
            sd->day = day_text(day);
            int y, m, d;
            civil_from_days(day, &y, &m, &d);
            sd->weekday = WEEKDAYS[weekday(day)];
            sd->date = fmt(c, "%d %s %d", d, MONTHS[m - 1], y);
            int f = free_of(c, day);
            bool any = false;
            for (size_t i = 0; i < c->task_count; i++) {
                any = any || offered(c, &c->tasks[i], day);
            }
            if (f > 0) {
                sd->day_line = (wp_text){fmt(c, "%s free", minutes(c, f)), WP_COLOUR_PLAIN, false};
            } else if (f == 0) {
                sd->day_line = (wp_text){"Fits exactly", WP_COLOUR_PLAIN, false};
            } else {
                sd->day_line = (wp_text){fmt(c, "%s over", minutes(c, -f)), WP_COLOUR_AMBER, any};
            }
            panel_any = panel_any || (any && day == c->panel_day);
            for (int p = 0; p < WP_PART_COUNT; p++) {
                stub_task *list[MAX_TASKS];
                size_t n = target_tasks(c, day, p, 0, list);
                for (size_t i = 0; i < n; i++) {
                    make_card(c, &c->cards[k][p][i], list[i], true);
                }
                sd->parts[p].heading = PARTS[p];
                sd->parts[p].cards = c->cards[k][p];
                sd->parts[p].card_count = n;
                sd->parts[p].create = (wp_input){c->create_part[k * WP_PART_COUNT + p], true};
            }
            if (c->moved_task >= 0 && visible(&c->tasks[c->moved_task]) && c->moved_from == day) {
                move_line(c, &sd->move_undo);
            }
        }
        if (!panel_any) {
            c->panel_open = false;
        }
    }
    /* The To-do list: its own view, and beside the day (the design's
       sidebar, as the core's Day screen will carry it). */
    if (c->view == WP_VIEW_DAY || c->view == WP_VIEW_TODO || c->view == WP_VIEW_MONTH) {
        size_t g = 0;
        for (int prio = 3; prio >= -1; prio--) {
            stub_task *list[MAX_TASKS];
            size_t n = target_tasks(c, -1, 0, prio, list);
            for (size_t i = 0; i < n; i++) {
                make_card(c, &c->todo_cards[g][i], list[i], true);
            }
            /* SPEC 4.1: the priority groups always, "Done" with a task. */
            if (prio >= 0 || n > 0) {
                wp_input create =
                    prio >= 0 ? (wp_input){c->create_todo[prio], true} : (wp_input){"", false};
                c->groups[g] = (wp_group){prio < 0    ? "Done"
                                          : prio == 0 ? "To-do"
                                                      : PRIOS[prio],
                                          c->todo_cards[g], n, prio, create};
                g++;
            }
        }
        s->groups = c->groups;
        s->group_count = g;
        if (!c->empty) {
            for (int i = 0; i < WP_SUGGESTED_PAGE; i++) {
                const stub_sug *sg = &STUB_SUGS[c->sug_page * WP_SUGGESTED_PAGE + i];
                c->sugs[i] = (wp_suggestion){sg->title, sg->icon, sg->reason,
                                             c->sug_added[c->sug_page * WP_SUGGESTED_PAGE + i]};
            }
            s->suggestions = c->sugs;
            s->suggestion_count = WP_SUGGESTED_PAGE;
        }
    }
    if (c->view == WP_VIEW_SETTINGS) {
        for (int d = 0; d < 7; d++) {
            s->budgets[d] = (wp_input){c->budget_text[d], true};
        }
        s->folder = "C:\\Users\\you\\Waypoint\\logs";
        /* 1.15: this device, two others, conflict copies. */
        static const wp_device_line others[2] = {{"Laptop \xc2\xb7 last change yesterday"},
                                                 {"Pixel 8 \xc2\xb7 last change 12 days ago"}};
        s->this_device =
            fmt(c, "This device: %s", c->device_name[0] != '\0' ? c->device_name : "4cd800c7");
        s->devices = others;
        s->device_count = 2;
        s->conflict_copies = "2 conflict copies in the folder";
    }

    if (c->moved_task >= 0 && visible(&c->tasks[c->moved_task]) && c->moved_from < 0 &&
        (c->view == WP_VIEW_DAY || c->view == WP_VIEW_TODO || c->view == WP_VIEW_MONTH)) {
        move_line(c, &s->move_undo);
    }
    if (c->deleted_task >= 0) {
        const stub_task *t = &c->tasks[c->deleted_task];
        s->delete_undo.text = fmt(c, "Deleted %s" WP_TEXT_SEPARATOR "Undo", t->title);
        s->delete_undo.task = t->id;
        s->delete_undo.field = WP_UNDO_DELETED;
    }

    if (c->open_task >= 0 && visible(&c->tasks[c->open_task])) {
        const stub_task *t = &c->tasks[c->open_task];
        make_card(c, &c->task_card, t, false);
        s->task = &c->task_card;
        s->task_title = (wp_input){c->task_title, true};
        s->task_length = (wp_input){c->task_length, true};
        s->create_step = (wp_input){c->create_step, true};
        s->task_has_start_control = t->day >= 0;
        s->task_start = t->start;
        s->task_has_repeat_control = t->day >= 0;
        s->task_repeat = t->repeat;
        size_t n = 0;
        for (size_t i = 0; i < t->step_count; i++) {
            if (!t->steps[i].deleted) {
                c->steps[n++] = (wp_step){
                    t->steps[i].id, {t->steps[i].title, true}, t->steps[i].done, t->steps[i].icon};
            }
        }
        s->steps = c->steps;
        s->step_count = n;
    } else {
        c->open_task = -1;
    }

    if (c->note_task >= 0 &&
        (!visible(&c->tasks[c->note_task]) || !has_note(&c->tasks[c->note_task]))) {
        c->note_task = -1; /* 8.5: it closes by itself */
    }
    if (c->note_task >= 0) {
        const stub_task *t = &c->tasks[c->note_task];
        s->note_task = t->id;
        s->note_minutes = c->note_n;
        s->note_use = fmt(c, "Use %s", minutes(c, c->note_n));
        s->note_keep = fmt(c, "Keep %s", minutes(c, t->len));
        s->note_lines[0] = (wp_text){fmt(c, "Last three times: %s", t->runs ? t->runs : ""),
                                     WP_COLOUR_GREY, false};
        s->note_line_count = 1;
        if (t->day >= 0) {
            int r = free_of(c, t->day) - (c->note_n - t->len);
            const char *wd = WEEKDAYS[weekday(t->day)];
            s->note_lines[1] =
                r > 0    ? (wp_text){fmt(c, "%s would have %s free", wd, minutes(c, r)),
                                     WP_COLOUR_GREY, false}
                : r == 0 ? (wp_text){fmt(c, "%s would fit exactly", wd), WP_COLOUR_GREY, false}
                         : (wp_text){fmt(c, "%s would be %s over", wd, minutes(c, -r)),
                                     WP_COLOUR_AMBER, false};
            s->note_line_count = 2;
        }
    }

    if (c->view == WP_VIEW_MONTH) {
        int y, m, d;
        civil_from_days(c->month, &y, &m, &d);
        s->month = day_text(c->month);
        s->month_title = fmt(c, "%s %d", MONTHS[m - 1], y);
        long first = c->month - weekday(c->month);
        long next = m == 12 ? days_from_civil(y + 1, 1, 1) : days_from_civil(y, m + 1, 1);
        size_t n = 0, chips = 0;
        for (long day = first; n == 0 || n % 7 != 0 || day < next; day++, n++) {
            wp_month_day *md = &c->month_days[n];
            memset(md, 0, sizeof *md);
            md->day = day_text(day);
            int dy, dm, dd;
            civil_from_days(day, &dy, &dm, &dd);
            md->number = fmt(c, "%d", dd);
            md->in_month = dm == m;
            md->today = day == c->today;
            md->chips = &c->chips[chips];
            for (int p = 0; p < WP_PART_COUNT; p++) {
                stub_task *list[MAX_TASKS];
                size_t k = target_tasks(c, day, p, 0, list);
                for (size_t i = 0; i < k && chips < MAX_TASKS; i++) {
                    c->chips[chips++] =
                        (wp_chip){list[i]->id, list[i]->icon, list[i]->title, list[i]->done, p};
                    md->chip_count++;
                }
            }
        }
        s->month_days = c->month_days;
        s->month_day_count = n;
    }
    if (c->add_open) {
        wp_add_sheet *a = &c->add_sheet;
        memset(a, 0, sizeof *a);
        a->title = (wp_input){c->add_title, true};
        a->icon = c->add_icon;
        a->prio = c->add_prio;
        a->on_day = c->add_on_day;
        a->part = c->add_on_day ? c->add_part : -1;
        a->start = c->add_start;
        if (c->add_on_day) {
            int y, m, d;
            civil_from_days(c->add_day, &y, &m, &d);
            a->day = day_text(c->add_day);
            a->date = fmt(c, "%d %s %d", d, MONTHS[m - 1], y);
        }
        a->length = (wp_input){c->add_length, true};
        for (size_t i = 0; i < c->add_step_count; i++) {
            c->add_steps[i] = (wp_add_step){c->add_keys[i], c->add_step_titles[i]};
        }
        a->steps = c->add_step_count > 0 ? c->add_steps : NULL;
        a->step_count = c->add_step_count;
        a->create_step = (wp_input){c->add_step_text, true};
        a->can_save = c->add_title[strspn(c->add_title, " ")] != '\0';
        s->add = a;
    }

    if (c->panel_open && c->view == WP_VIEW_DAY) {
        size_t n = 0;
        long pd = c->panel_day;
        const char *wd = WEEKDAYS[weekday(pd)];
        const char *next = WEEKDAYS[weekday(pd + 1)];
        for (size_t i = 0; i < c->task_count; i++) {
            const stub_task *t = &c->tasks[i];
            if (!offered(c, t, pd)) {
                continue;
            }
            wp_offer *o = &c->offers[n++];
            memset(o, 0, sizeof *o);
            o->task = t->id;
            o->title = t->title;
            o->length = minutes(c, t->len);
            int src = free_of(c, pd) + t->len;
            int dst = free_of(c, pd + 1) - t->len;
            if (src > 0) {
                o->lines[0] = (wp_text){fmt(c, "%s then has %s free", wd, minutes(c, src)),
                                        WP_COLOUR_PLAIN, false};
            } else if (src == 0) {
                o->lines[0] = (wp_text){fmt(c, "%s then fits exactly", wd), WP_COLOUR_PLAIN, false};
            } else {
                o->lines[0] = (wp_text){fmt(c, "%s is still %s over", wd, minutes(c, -src)),
                                        WP_COLOUR_AMBER, false};
            }
            o->line_count = 1;
            if (dst < 0) {
                o->lines[1] = (wp_text){fmt(c, "%s would be %s over", next, minutes(c, -dst)),
                                        WP_COLOUR_AMBER, false};
                o->line_count = 2;
            }
            o->primary = src >= 0 && dst >= 0;
        }
        s->panel_open = true;
        s->panel_day = day_text(pd);
        s->offers = c->offers;
        s->offer_count = n;
    }
}

/* ---- API ---------------------------------------------------------------- */

const char *wp_exit_message(wp_status status)
{
    return status == WP_EXIT_NO_LOCAL_DATA ? "Cannot open local data" : NULL;
}

wp_status wp_open(const wp_host *host, wp_core **core)
{
    *core = NULL;
    wp_core *c = calloc(1, sizeof *c);
    if (c == NULL) {
        return WP_NO_MEMORY;
    }
    c->host = *host;
    if (c->host.private_storage.take_lock != NULL &&
        !c->host.private_storage.take_lock(c->host.private_storage.ctx)) {
        free(c);
        return WP_EXIT_ALREADY_RUNNING;
    }
    int y = 2026, m = 12, d = 7;
    if (c->host.clock.local_date != NULL) {
        c->host.clock.local_date(c->host.clock.ctx, &y, &m, &d);
    }
    c->today = days_from_civil(y, m, d);
    c->day = c->today;
    c->day_count = 1;
    c->open_task = -1;
    c->note_task = -1;
    c->deleted_task = -1;
    c->moved_task = -1;
    for (int i = 0; i < 7; i++) {
        c->budget[i] = i < 5 ? 330 : 240;
        snprintf(c->budget_text[i], TEXT_CAP, "%d", c->budget[i]);
    }
    /* WPW_STUB_EMPTY: start with nothing, as the real core does on a new
       folder (the smoke test then types its own tasks). */
    const char *empty = getenv("WPW_STUB_EMPTY");
    if (empty == NULL || empty[0] == '\0') {
        seed(c);
    } else {
        c->empty = true;
    }
    *core = c;
    return WP_OK;
}

void wp_close(wp_core *core)
{
    free(core);
}

wp_status wp_folder_changed(wp_core *core)
{
    (void)core;
    return WP_OK;
}

wp_status wp_thirty_seconds_passed(wp_core *core)
{
    (void)core;
    return WP_OK;
}

static char *field_text(wp_core *c, wp_field f)
{
    switch (f.kind) {
    case WP_FIELD_TITLE:
        return c->task_title;
    case WP_FIELD_LENGTH:
        return c->task_length;
    case WP_FIELD_BUDGET:
        return f.index >= 0 && f.index < 7 ? c->budget_text[f.index] : NULL;
    case WP_FIELD_CREATE_TASK:
        return f.index >= 0 && f.index < c->day_count * WP_PART_COUNT ? c->create_part[f.index]
                                                                      : NULL;
    case WP_FIELD_CREATE_TODO:
        return f.index >= 0 && f.index < WP_PRIO_COUNT ? c->create_todo[f.index] : NULL;
    case WP_FIELD_CREATE_STEP:
        return c->create_step;
    case WP_FIELD_STEP_TITLE: {
        stub_step *s = find_step(c, f.item);
        return s != NULL ? s->title : NULL;
    }
    case WP_FIELD_ADD_TITLE: /* 3.12 */
        return c->add_open ? c->add_title : NULL;
    case WP_FIELD_ADD_LENGTH:
        return c->add_open ? c->add_length : NULL;
    case WP_FIELD_ADD_STEP:
        return c->add_open ? c->add_step_text : NULL;
    case WP_FIELD_MINUTES_SPENT:
    case WP_FIELD_TYPED_MINUTES: /* 6.6: the stub keeps no times */
        return NULL;
    }
    return NULL;
}

wp_status wp_field_changed(wp_core *core, wp_field field, const char *content, const char *before)
{
    (void)before;
    if (content == NULL) {
        return WP_INVALID_ARGUMENT;
    }
    char *t = field_text(core, field);
    if (t != NULL) {
        snprintf(t, TEXT_CAP, "%s", content);
    }
    return WP_OK;
}

static void load_task_fields(wp_core *c)
{
    if (c->open_task < 0) {
        return;
    }
    const stub_task *t = &c->tasks[c->open_task];
    snprintf(c->task_title, TEXT_CAP, "%s", t->title);
    snprintf(c->task_length, TEXT_CAP, "%d", t->len);
    c->create_step[0] = '\0';
}

wp_status wp_field_enter(wp_core *c, wp_field f)
{
    switch (f.kind) {
    case WP_FIELD_CREATE_TASK:
        if (f.index >= 0 && f.index < c->day_count * WP_PART_COUNT &&
            c->create_part[f.index][0] != '\0') {
            add(c, c->day + f.index / WP_PART_COUNT, f.index % WP_PART_COUNT,
                c->create_part[f.index], "task", 0, -1, 0);
            c->create_part[f.index][0] = '\0';
        }
        break;
    case WP_FIELD_CREATE_TODO:
        if (f.index >= 0 && f.index < WP_PRIO_COUNT && c->create_todo[f.index][0] != '\0') {
            add(c, -1, 0, c->create_todo[f.index], "task", 0, -1, f.index);
            c->create_todo[f.index][0] = '\0';
        }
        break;
    case WP_FIELD_CREATE_STEP:
        if (c->open_task >= 0 && c->create_step[0] != '\0') {
            add_step(c, &c->tasks[c->open_task], c->create_step, false);
            c->create_step[0] = '\0';
        }
        break;
    case WP_FIELD_TITLE:
        if (c->open_task >= 0 && c->task_title[0] != '\0') {
            snprintf(c->tasks[c->open_task].title, TEXT_CAP, "%s", c->task_title);
        }
        break;
    case WP_FIELD_LENGTH:
        if (c->open_task >= 0) {
            stub_task *t = &c->tasks[c->open_task];
            int n = atoi(c->task_length);
            n = n < 0 ? 0 : n > 1440 ? 1440 : n;
            if (n != t->len) {
                t->len_before = t->len;
                t->len_undo = true;
                t->len = n;
            }
            load_task_fields(c);
        }
        break;
    case WP_FIELD_BUDGET:
        if (f.index >= 0 && f.index < 7) {
            int n = atoi(c->budget_text[f.index]);
            c->budget[f.index] = n < 0 ? 0 : n > 1440 ? 1440 : n;
        }
        break;
    case WP_FIELD_ADD_TITLE:
        return wp_add_save(c);
    case WP_FIELD_ADD_STEP:
        if (c->add_open && c->add_step_text[0] != '\0' && c->add_step_count < MAX_STEPS) {
            c->add_keys[c->add_step_count] = c->add_next_key++;
            snprintf(c->add_step_titles[c->add_step_count], TEXT_CAP, "%s", c->add_step_text);
            c->add_step_count++;
            c->add_step_text[0] = '\0';
        }
        break;
    case WP_FIELD_STEP_TITLE:
    case WP_FIELD_MINUTES_SPENT:
    case WP_FIELD_TYPED_MINUTES:
    case WP_FIELD_ADD_LENGTH:
        break;
    }
    return WP_OK;
}

wp_status wp_show_view(wp_core *c, wp_view view)
{
    c->note_task = -1; /* 10.2: the opened note closes (the stub: always) */
    if (view != WP_VIEW_DAY && view != WP_VIEW_TODO && view != WP_VIEW_SETTINGS &&
        view != WP_VIEW_MONTH) {
        return WP_INVALID_ARGUMENT;
    }
    if (view != c->view) {
        c->view = view;
        close_overlays(c);
        if (view == WP_VIEW_MONTH) {
            int y, m, d;
            civil_from_days(c->day, &y, &m, &d);
            c->month = days_from_civil(y, m, 1);
        }
    }
    return WP_OK;
}

static wp_status go_day(wp_core *c, long day)
{
    if (c->view != WP_VIEW_DAY || day != c->day) {
        c->view = WP_VIEW_DAY;
        c->day = day;
        close_overlays(c);
    }
    return WP_OK;
}

wp_status wp_show_previous_day(wp_core *c)
{
    c->note_task = -1; /* 10.2: the opened note closes (the stub: always) */
    return go_day(c, c->day - 1);
}

wp_status wp_show_next_day(wp_core *c)
{
    c->note_task = -1; /* 10.2: the opened note closes (the stub: always) */
    return go_day(c, c->day + 1);
}

wp_status wp_show_today(wp_core *c)
{
    c->note_task = -1; /* 10.2: the opened note closes (the stub: always) */
    return go_day(c, c->today);
}

wp_status wp_open_task(wp_core *c, wp_id task)
{
    c->note_task = -1; /* 10.2: the opened note closes (the stub: always) */
    int i = find(c, task);
    if (i >= 0 && i != c->open_task) {
        c->open_task = i;
        c->panel_open = false;
        c->add_open = false;
        load_task_fields(c);
    }
    return WP_OK;
}

wp_status wp_close_task(wp_core *c, wp_id task)
{
    c->note_task = -1; /* 10.2: the opened note closes (the stub: always) */
    if (c->open_task >= 0 && find(c, task) == c->open_task) {
        c->open_task = -1;
    }
    return WP_OK;
}

wp_status wp_set_day_count(wp_core *c, int count)
{
    c->note_task = -1; /* 10.2: the opened note closes (the stub: always) */
    if (count != 1 && count != 3 && count != WP_DAYS_MAX) {
        return WP_INVALID_ARGUMENT;
    }
    if (count != c->day_count) {
        c->day_count = count;
        close_overlays(c);
    }
    return WP_OK;
}

wp_status wp_open_panel(wp_core *c, wp_day day)
{
    long d = parse_day(day);
    if (d < c->day || d >= c->day + c->day_count) {
        return WP_INVALID_ARGUMENT;
    }
    c->panel_day = d;
    c->panel_open = true;
    c->open_task = -1;
    c->add_open = false;
    c->note_task = -1;
    return WP_OK;
}

wp_status wp_close_panel(wp_core *c)
{
    c->panel_open = false;
    return WP_OK;
}

wp_status wp_open_note(wp_core *c, wp_id task, bool in_task_view)
{
    int i = find(c, task);
    if (i < 0 || !has_note(&c->tasks[i]) || i == c->note_task) {
        return WP_OK;
    }
    if (!in_task_view) {
        c->open_task = -1;
    }
    c->panel_open = false;
    c->note_task = i;
    c->note_n = c->tasks[i].usual;
    return WP_OK;
}

wp_status wp_close_note(wp_core *c, wp_id task)
{
    if (c->note_task >= 0 && strcmp(c->tasks[c->note_task].id.text, task.text) == 0) {
        c->note_task = -1;
    }
    return WP_OK;
}

/* 10.7: which cards show their steps, view state (docs/PLAN.md "Steps on
   cards", D-S-1). */
wp_status wp_fold_steps(wp_core *c, wp_id task)
{
    int i = find(c, task);
    if (i >= 0) {
        c->tasks[i].unfolded = false;
    }
    return WP_OK;
}

wp_status wp_unfold_steps(wp_core *c, wp_id task)
{
    int i = find(c, task);
    if (i >= 0) {
        c->tasks[i].unfolded = true;
    }
    return WP_OK;
}

static stub_task *task_of(wp_core *c, wp_id id)
{
    int i = find(c, id);
    return i >= 0 ? &c->tasks[i] : NULL;
}

wp_status wp_set_icon(wp_core *c, wp_id task, const char *icon)
{
    stub_task *t = task_of(c, task);
    if (icon == NULL) {
        return WP_INVALID_ARGUMENT;
    }
    if (t != NULL) {
        snprintf(t->icon, sizeof t->icon, "%s", icon);
    }
    return WP_OK;
}

wp_status wp_set_priority(wp_core *c, wp_id task, int prio)
{
    if (prio < 0 || prio > 3) {
        return WP_INVALID_ARGUMENT;
    }
    stub_task *t = task_of(c, task);
    if (t != NULL) {
        t->prio = prio;
    }
    return WP_OK;
}

wp_status wp_tick(wp_core *c, wp_id task)
{
    stub_task *t = task_of(c, task);
    if (t != NULL) {
        t->done = true;
    }
    return WP_OK;
}

wp_status wp_untick(wp_core *c, wp_id task)
{
    stub_task *t = task_of(c, task);
    if (t != NULL) {
        t->done = false;
    }
    return WP_OK;
}

wp_status wp_delete_task(wp_core *c, wp_id task)
{
    int i = find(c, task);
    if (i >= 0) {
        c->tasks[i].deleted = true;
        c->deleted_task = i;
    }
    return WP_OK;
}

static void moved(wp_core *c, int i, long from)
{
    c->moved_task = i;
    c->moved_from = from;
}

wp_status wp_put_on_todo(wp_core *c, wp_id task)
{
    int i = find(c, task);
    if (i >= 0 && c->tasks[i].day >= 0) {
        moved(c, i, c->tasks[i].day);
        c->tasks[i].day = -1;
        c->tasks[i].start = -1;
        c->tasks[i].pos = 0;
    }
    return WP_OK;
}

wp_status wp_put_on_day(wp_core *c, wp_id task, wp_day day, int part)
{
    long d = parse_day(day);
    if (d < 0 || part < 0 || part >= WP_PART_COUNT) {
        return WP_INVALID_ARGUMENT;
    }
    int i = find(c, task);
    if (i < 0) {
        return WP_OK;
    }
    stub_task *t = &c->tasks[i];
    if (t->day == d && t->part == part) {
        return WP_OK;
    }
    if (t->day != d) {
        moved(c, i, t->day);
    }
    t->day = d;
    t->part = part;
    t->start = -1;
    t->pos = 0;
    return WP_OK;
}

/* 3.6, a drag: put the task on the target, then number its hand list
   (the To-do group of its priority, or the tasks of the part with no
   start) with the task before `before`, or at the end.  Simpler than the
   rule book: a drop with a start or onto another group goes to the end. */
static wp_status drop(wp_core *c, wp_id task, long d, int part, const wp_id *before)
{
    int i = find(c, task);
    if (i < 0) {
        return WP_OK;
    }
    stub_task *t = &c->tasks[i];
    if (d < 0) {
        wp_put_on_todo(c, task);
    } else if (t->day != d || t->part != part) {
        if (t->day != d) {
            moved(c, i, t->day);
        }
        t->day = d;
        t->part = part;
        t->start = -1;
    }
    if (t->start >= 0) {
        return WP_OK;
    }
    stub_task *list[MAX_TASKS];
    size_t n = target_tasks(c, d, part, t->prio, list);
    long pos = 1;
    bool placed = false;
    for (size_t k = 0; k < n; k++) {
        if (before != NULL && strcmp(list[k]->id.text, before->text) == 0) {
            t->pos = pos++;
            placed = true;
        }
        if (list[k] != t && list[k]->start < 0) {
            list[k]->pos = pos++;
        }
    }
    if (!placed) {
        t->pos = pos;
    }
    return WP_OK;
}

wp_status wp_drop_on_todo(wp_core *c, wp_id task, const wp_id *before)
{
    return drop(c, task, -1, 0, before);
}

wp_status wp_drop_on_day(wp_core *c, wp_id task, wp_day day, int part, const wp_id *before)
{
    long d = parse_day(day);
    if (d < 0 || part < 0 || part >= WP_PART_COUNT) {
        return WP_INVALID_ARGUMENT;
    }
    return drop(c, task, d, part, before);
}

wp_status wp_set_start(wp_core *c, wp_id task, int start)
{
    if (start < 0 || start > 1439) {
        return WP_INVALID_ARGUMENT;
    }
    stub_task *t = task_of(c, task);
    if (t != NULL && t->day >= 0) {
        t->start = start;
        t->part = start < 720 ? 1 : start < 1080 ? 2 : 3;
    }
    return WP_OK;
}

wp_status wp_clear_start(wp_core *c, wp_id task)
{
    stub_task *t = task_of(c, task);
    if (t != NULL) {
        t->start = -1;
    }
    return WP_OK;
}

wp_status wp_tick_step(wp_core *c, wp_id step)
{
    stub_step *s = find_step(c, step);
    if (s != NULL) {
        s->done = true;
    }
    return WP_OK;
}

wp_status wp_untick_step(wp_core *c, wp_id step)
{
    stub_step *s = find_step(c, step);
    if (s != NULL) {
        s->done = false;
    }
    return WP_OK;
}

wp_status wp_tick_step_of(wp_core *c, wp_id task, wp_id step)
{
    (void)task;
    return wp_tick_step(c, step);
}

wp_status wp_untick_step_of(wp_core *c, wp_id task, wp_id step)
{
    (void)task;
    return wp_untick_step(c, step);
}

wp_status wp_set_repeat(wp_core *c, wp_id task, wp_repeat repeat)
{
    if ((int)repeat < (int)WP_REPEAT_NEVER || (int)repeat > (int)WP_REPEAT_MONTH) {
        return WP_INVALID_ARGUMENT;
    }
    stub_task *t = task_of(c, task);
    if (t != NULL && t->day >= 0) {
        t->repeat = repeat;
    }
    return WP_OK;
}

wp_status wp_delete_step(wp_core *c, wp_id step)
{
    stub_step *s = find_step(c, step);
    if (s != NULL) {
        s->deleted = true;
    }
    return WP_OK;
}

wp_status wp_set_step_icon(wp_core *c, wp_id step, const char *icon)
{
    stub_step *s = find_step(c, step);
    if (icon == NULL) {
        return WP_INVALID_ARGUMENT;
    }
    if (s != NULL) {
        snprintf(s->icon, sizeof s->icon, "%s", icon);
    }
    return WP_OK;
}

wp_status wp_move_step(wp_core *c, wp_id step, const wp_id *before)
{
    (void)c, (void)step, (void)before;
    return WP_OK;
}

wp_status wp_set_device_name(wp_core *c, const char *name)
{
    if (name == NULL) {
        return WP_INVALID_ARGUMENT;
    }
    snprintf(c->device_name, sizeof c->device_name, "%s", name);
    return WP_OK;
}

wp_status wp_change_folder_tapped(wp_core *c)
{
    (void)c;
    return WP_OK;
}

wp_status wp_change_folder(wp_core *c, const char *folder)
{
    (void)c;
    return folder == NULL ? WP_INVALID_ARGUMENT : WP_OK;
}

wp_status wp_move_to_next_day(wp_core *c, wp_id task)
{
    int i = find(c, task);
    if (i >= 0 && c->panel_open && offered(c, &c->tasks[i], c->panel_day)) {
        moved(c, i, c->tasks[i].day);
        c->tasks[i].day++;
        c->tasks[i].start = -1;
        c->tasks[i].pos = 0;
    }
    return WP_OK;
}

wp_status wp_start_timer(wp_core *c, wp_id task)
{
    (void)c, (void)task;
    return WP_OK;
}

wp_status wp_stop_timer(wp_core *c, wp_id task)
{
    (void)c, (void)task;
    return WP_OK;
}

wp_status wp_still_working(wp_core *c)
{
    (void)c;
    return WP_OK;
}

wp_status wp_stop_now(wp_core *c)
{
    (void)c;
    return WP_OK;
}

wp_status wp_save_minutes_spent(wp_core *c)
{
    (void)c;
    return WP_OK;
}

wp_status wp_save_typed_minutes(wp_core *c, wp_id task, int64_t done)
{
    (void)c;
    (void)task;
    (void)done;
    return WP_OK;
}

wp_status wp_undo(wp_core *c, wp_id task, wp_undo_field field, wp_stamp stamp)
{
    (void)stamp;
    if (field == WP_UNDO_DELETED && c->deleted_task >= 0 &&
        strcmp(c->tasks[c->deleted_task].id.text, task.text) == 0) {
        c->tasks[c->deleted_task].deleted = false;
        c->deleted_task = -1;
    } else if (field == WP_UNDO_LENGTH) {
        for (size_t i = 0; i < c->task_count; i++) {
            stub_task *t = &c->tasks[i];
            if (t->len_undo && strcmp(t->id.text, task.text) == 0) {
                t->len = t->len_before;
                t->len_undo = false;
            }
        }
    } else if (field == WP_UNDO_PLACE && c->moved_task >= 0 &&
               strcmp(c->tasks[c->moved_task].id.text, task.text) == 0) {
        c->tasks[c->moved_task].day = c->moved_from;
        c->moved_task = -1;
    }
    return WP_OK;
}

/* 8.5: the opened note of `task`, or NULL. */
static stub_task *note_open(wp_core *c, wp_id task)
{
    return c->note_task >= 0 && strcmp(c->tasks[c->note_task].id.text, task.text) == 0
               ? &c->tasks[c->note_task]
               : NULL;
}

wp_status wp_use_usual(wp_core *c, wp_id task, int minutes_)
{
    stub_task *t = note_open(c, task);
    if (t != NULL && minutes_ == c->note_n) {
        t->len_before = t->len;
        t->len_undo = true;
        t->len = c->note_n;
        c->note_task = -1;
    }
    return WP_OK;
}

wp_status wp_keep_length(wp_core *c, wp_id task)
{
    stub_task *t = note_open(c, task);
    if (t != NULL) {
        t->kept = c->note_n;
        c->note_task = -1;
    }
    return WP_OK;
}

/* 4.5, 3.11 in the stub: the suggestion of that title on the page is added to To-do, or its
   check taken back (the stub does not delete the task again). */
static wp_status stub_suggestion(wp_core *c, const char *title, const char *reason, bool add)
{
    if (title == NULL || reason == NULL) {
        return WP_INVALID_ARGUMENT;
    }
    for (int i = 0; i < WP_SUGGESTED_PAGE; i++) {
        int k = c->sug_page * WP_SUGGESTED_PAGE + i;
        if (strcmp(STUB_SUGS[k].title, title) == 0 && c->sug_added[k] != add) {
            if (add) {
                add_task_stub(c, STUB_SUGS[k].title, STUB_SUGS[k].icon);
            }
            c->sug_added[k] = add;
        }
    }
    return WP_OK;
}

wp_status wp_add_suggestion(wp_core *c, const char *title, const char *reason)
{
    return stub_suggestion(c, title, reason, true);
}

wp_status wp_take_back_suggestion(wp_core *c, const char *title, const char *reason)
{
    return stub_suggestion(c, title, reason, false);
}

wp_status wp_show_other_suggestions(wp_core *c)
{
    c->sug_page = 1 - c->sug_page;
    memset(c->sug_added, 0, sizeof c->sug_added);
    return WP_OK;
}

/* 12.2: the stub's export is the header alone (the stub keeps no items). */
const char *wp_export_text(wp_core *c, size_t *len)
{
    static const char text[] = "\xEF\xBB\xBFtype,id,task,title,icon,priority,day,part,start,"
                               "length_min,measured_min,done,done_utc,created_utc\r\n";
    (void)c;
    *len = sizeof text - 1;
    return text;
}

const wp_screen *wp_screen_now(wp_core *c)
{
    build(c);
    return &c->screen;
}

wp_status wp_time_passed(wp_core *c)
{
    int y = 2026, m = 12, d = 7;
    c->host.clock.local_date(c->host.clock.ctx, &y, &m, &d);
    long today = days_from_civil(y, m, d);
    if (today != c->today) {
        c->today = today;
        c->deleted_task = -1;
        c->moved_task = -1;
    }
    return WP_OK;
}

/* ---- 10.9: the Month view ----------------------------------------------- */

static wp_status step_month(wp_core *c, int by)
{
    if (c->view != WP_VIEW_MONTH) {
        return WP_OK;
    }
    int y, m, d;
    civil_from_days(c->month, &y, &m, &d);
    int months = y * 12 + (m - 1) + by;
    if (months < 1970 * 12 || months > 9999 * 12 + 11) {
        return WP_OK;
    }
    c->month = days_from_civil(months / 12, months % 12 + 1, 1);
    close_overlays(c);
    return WP_OK;
}

wp_status wp_show_previous_month(wp_core *c)
{
    return step_month(c, -1);
}

wp_status wp_show_next_month(wp_core *c)
{
    return step_month(c, 1);
}

wp_status wp_show_this_month(wp_core *c)
{
    int y, m, d, ty, tm, td;
    civil_from_days(c->month, &y, &m, &d);
    civil_from_days(c->today, &ty, &tm, &td);
    return step_month(c, (ty - y) * 12 + (tm - m));
}

wp_status wp_show_day(wp_core *c, wp_day day)
{
    long d = parse_day(day);
    if (d < 0) {
        return WP_INVALID_ARGUMENT;
    }
    if (c->view == WP_VIEW_MONTH) {
        c->view = WP_VIEW_DAY;
        c->day = d;
        close_overlays(c);
    }
    return WP_OK;
}

/* ---- 3.12: the add sheet ------------------------------------------------ */

wp_status wp_open_add(wp_core *c, const wp_day *day, int part)
{
    if (c->view == WP_VIEW_SETTINGS || c->add_open) {
        return WP_OK;
    }
    close_overlays(c);
    c->add_open = true;
    c->add_on_day = day != NULL;
    c->add_day = day != NULL ? parse_day(*day) : -1;
    c->add_part = day != NULL ? part : -1;
    c->add_start = -1;
    c->add_prio = 0;
    c->add_next_key = 1;
    snprintf(c->add_icon, sizeof c->add_icon, "task");
    c->add_title[0] = c->add_length[0] = c->add_step_text[0] = '\0';
    c->add_step_count = 0;
    return WP_OK;
}

wp_status wp_add_set_icon(wp_core *c, const char *icon)
{
    if (c->add_open && icon != NULL) {
        snprintf(c->add_icon, sizeof c->add_icon, "%s", icon);
    }
    return WP_OK;
}

wp_status wp_add_set_priority(wp_core *c, int prio)
{
    if (prio < 0 || prio > 3) {
        return WP_INVALID_ARGUMENT;
    }
    c->add_prio = prio;
    return WP_OK;
}

wp_status wp_add_put_on_todo(wp_core *c)
{
    c->add_on_day = false;
    c->add_part = -1;
    c->add_start = -1;
    return WP_OK;
}

wp_status wp_add_put_on_day(wp_core *c, wp_day day, int part)
{
    long d = parse_day(day);
    if (d < 0 || part < 0 || part > 3) {
        return WP_INVALID_ARGUMENT;
    }
    c->add_on_day = true;
    c->add_day = d;
    c->add_part = part;
    c->add_start = -1;
    return WP_OK;
}

wp_status wp_add_set_start(wp_core *c, int start)
{
    if (start < 0 || start > 1439) {
        return WP_INVALID_ARGUMENT;
    }
    if (c->add_open && c->add_on_day) {
        c->add_start = start;
        c->add_part = start < 720 ? 1 : start < 1080 ? 2 : 3;
    }
    return WP_OK;
}

wp_status wp_add_clear_start(wp_core *c)
{
    c->add_start = -1;
    return WP_OK;
}

wp_status wp_add_delete_step(wp_core *c, int key)
{
    if (key < 1) {
        return WP_INVALID_ARGUMENT;
    }
    for (size_t i = 0; i < c->add_step_count; i++) {
        if (c->add_keys[i] == key) {
            for (size_t k = i + 1; k < c->add_step_count; k++) {
                c->add_keys[k - 1] = c->add_keys[k];
                memcpy(c->add_step_titles[k - 1], c->add_step_titles[k], TEXT_CAP);
            }
            c->add_step_count--;
            break;
        }
    }
    return WP_OK;
}

wp_status wp_add_save(wp_core *c)
{
    const char *title = c->add_title + strspn(c->add_title, " ");
    if (!c->add_open || title[0] == '\0') {
        return WP_OK;
    }
    int len = atoi(c->add_length);
    len = len < 0 ? 0 : len > 1440 ? 1440 : len;
    stub_task *t = add(c, c->add_on_day ? c->add_day : -1, c->add_on_day ? c->add_part : 0, title,
                       c->add_icon, len, c->add_on_day ? c->add_start : -1, c->add_prio);
    for (size_t i = 0; t != NULL && i < c->add_step_count; i++) {
        add_step(c, t, c->add_step_titles[i], false);
    }
    c->add_open = false;
    return WP_OK;
}

wp_status wp_add_cancel(wp_core *c)
{
    c->add_open = false;
    return WP_OK;
}
