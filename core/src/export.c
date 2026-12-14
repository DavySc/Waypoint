#include "export.h"

#include <stdlib.h>
#include <string.h>

#include "day.h"
#include "err.h"

#define WP_EXPORT_DAY_MS 86400000
#define WP_EXPORT_FIELDS 14
/* A start of 1440 sorts tasks without a start after the others (4.2). */
#define WP_EXPORT_NO_START 1440

static const char wp_export_header[] = "type,id,task,title,icon,priority,day,part,start,"
                                       "length_min,measured_min,done,done_utc,created_utc";
static const char *const wp_export_prio[4] = {"none", "low", "medium", "high"};
static const char *const wp_export_part[4] = {"Anytime", "Morning", "Afternoon", "Evening"};

/* ---- 12.3: times ------------------------------------------------------------------------ */

/* `v` >= 0 in decimal, at least `width` digits (zeros in front), at `out`;
   returns the number of characters written (no NUL). */
static size_t wp_export_digits(char *out, int64_t v, size_t width)
{
    char rev[24];
    size_t n = 0;
    do {
        rev[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v > 0);
    while (n < width)
        rev[n++] = '0';
    for (size_t i = 0; i < n; i++)
        out[i] = rev[n - 1 - i];
    return n;
}

/* The Gregorian date of a day count from 1970-01-01 (H. Hinnant's
   civil_from_days); `days` >= 0. */
static void wp_export_civil(int64_t days, int64_t *year, int *month, int *day)
{
    const int64_t z = days + 719468;
    const int64_t era = z / 146097;
    const int64_t doe = z - era * 146097;                                      /* 0..146096 */
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365; /* 0..399 */
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);               /* 0..365 */
    const int64_t mp = (5 * doy + 2) / 153; /* 0..11, from March */
    *day = (int)(doy - (153 * mp + 2) / 5 + 1);
    *month = (int)(mp < 10 ? mp + 3 : mp - 9);
    *year = yoe + era * 400 + (*month <= 2 ? 1 : 0);
}

size_t wp_export_utc(int64_t t, char out[WP_EXPORT_UTC_CAP])
{
    const int64_t days = t / WP_EXPORT_DAY_MS;
    const int64_t seconds = (t % WP_EXPORT_DAY_MS) / 1000;
    int64_t year = 0;
    int month = 0;
    int day = 0;
    wp_export_civil(days, &year, &month, &day);
    size_t n = wp_export_digits(out, year, 4);
    const int64_t parts[5] = {month, day, seconds / 3600, seconds / 60 % 60, seconds % 60};
    const char seps[5] = {'-', '-', ' ', ':', ':'};
    for (size_t k = 0; k < 5; k++) {
        out[n++] = seps[k];
        n += wp_export_digits(out + n, parts[k], 2);
    }
    out[n] = '\0';
    return n;
}

/* ---- 12.4: quoting ---------------------------------------------------------------------- */

/* The text being written, with the first error kept: once an append
   failed, every later one does nothing. */
typedef struct wp_export_out {
    wp_buf *buf;
    wp_err err;
} wp_export_out;

static void wp_export_put(wp_export_out *o, const void *data, size_t len)
{
    if (o->err == WP_ERR_OK)
        o->err = wp_buf_append(o->buf, data, len);
}

static void wp_export_quoted(wp_export_out *o, const uint8_t *field, size_t len)
{
    bool quote = false;
    for (size_t i = 0; i < len; i++) {
        if (field[i] == ',' || field[i] == '"' || field[i] == '\r' || field[i] == '\n')
            quote = true;
    }
    if (!quote) {
        wp_export_put(o, field, len);
        return;
    }
    wp_export_put(o, "\"", 1);
    size_t from = 0;
    for (size_t i = 0; i < len; i++) {
        if (field[i] != '"')
            continue;
        wp_export_put(o, field + from, i + 1 - from); /* up to and with the '"' */
        wp_export_put(o, "\"", 1);
        from = i + 1;
    }
    wp_export_put(o, field + from, len - from);
    wp_export_put(o, "\"", 1);
}

wp_err wp_export_field(wp_buf *out, const uint8_t *field, size_t len)
{
    wp_export_out o = {out, WP_ERR_OK};
    wp_export_quoted(&o, field, len);
    return o.err;
}

/* ---- 12.2: lines ------------------------------------------------------------------------ */

typedef struct wp_export_span {
    const uint8_t *bytes;
    size_t len;
} wp_export_span;

static wp_export_span wp_export_str(const char *s)
{
    return (wp_export_span){(const uint8_t *)s, strlen(s)};
}

static void wp_export_line(wp_export_out *o, const wp_export_span fields[WP_EXPORT_FIELDS])
{
    for (size_t i = 0; i < WP_EXPORT_FIELDS; i++) {
        if (i > 0)
            wp_export_put(o, ",", 1);
        wp_export_quoted(o, fields[i].bytes, fields[i].len);
    }
    wp_export_put(o, "\r\n", 2);
}

static void wp_export_task(wp_export_out *o, const wp_task_rec *t)
{
    char day[11] = "";
    char start[24] = "";
    char len[16] = "";
    char measured[24] = "";
    char done_utc[WP_EXPORT_UTC_CAP] = "";
    char created_utc[WP_EXPORT_UTC_CAP] = "";
    const bool placed = t->place.on_day;
    if (placed)
        wp_day_format(t->place.day, day);
    if (placed && t->place.start >= 0) {
        size_t k = wp_export_digits(start, t->place.start / 60, 2);
        start[k++] = ':';
        start[k + wp_export_digits(start + k, t->place.start % 60, 2)] = '\0';
    }
    if (t->len > 0)
        len[wp_export_digits(len, t->len, 1)] = '\0';
    measured[wp_export_digits(measured, t->measured, 1)] = '\0';
    if (t->done)
        wp_export_utc(t->done_at, done_utc);
    wp_export_utc(t->created, created_utc);
    const wp_export_span fields[WP_EXPORT_FIELDS] = {
        wp_export_str("task"),   wp_export_str(t->id.text),
        wp_export_str(""),       {t->title, t->title_len},
        wp_export_str(t->icon),  wp_export_str(wp_export_prio[t->prio & 3]),
        wp_export_str(day),      wp_export_str(placed ? wp_export_part[t->place.part & 3] : ""),
        wp_export_str(start),    wp_export_str(len),
        wp_export_str(measured), wp_export_str(t->done ? "yes" : ""),
        wp_export_str(done_utc), wp_export_str(created_utc),
    };
    wp_export_line(o, fields);
}

static void wp_export_step(wp_export_out *o, const wp_task_rec *task, const wp_step_rec *s,
                           bool ticked)
{
    const wp_export_span none = wp_export_str("");
    const wp_export_span fields[WP_EXPORT_FIELDS] = {
        wp_export_str("step"),
        wp_export_str(s->id.text),
        wp_export_str(task->id.text),
        {s->title, s->title_len},
        wp_export_str(s->icon),
        none,
        none,
        none,
        none,
        none,
        none,
        wp_export_str(ticked ? "yes" : ""),
        none,
        none,
    };
    wp_export_line(o, fields);
}

/* ---- 12.2: the order -------------------------------------------------------------------- */

/* Tasks with a place first, by day, then as 4.2 orders a day; then those
   with none, by created, then id.  Ids are NUL-terminated ASCII, so strcmp
   is their byte order (0.3). */
typedef struct wp_export_task_key {
    int placed; /* 0 with a place, 1 without */
    wp_date day;
    int part;
    int start; /* or WP_EXPORT_NO_START */
    int hand;  /* 0: a start, or pos > 0; 1: pos 0 */
    int64_t pos;
    int64_t at; /* place.at, or created for a task without a place */
    const char *id;
    size_t task;
} wp_export_task_key;

typedef struct wp_export_step_key {
    size_t task;
    int64_t pos;
    const char *id;
    size_t step;
} wp_export_step_key;

static int wp_export_i64(int64_t a, int64_t b)
{
    return a == b ? 0 : (a < b ? -1 : 1);
}

static int wp_export_compare_task(const void *pa, const void *pb)
{
    const wp_export_task_key *a = pa;
    const wp_export_task_key *b = pb;
    int c = wp_export_i64(a->placed, b->placed);
    if (c == 0 && a->placed == 0) {
        c = wp_day_compare(a->day, b->day);
        if (c == 0)
            c = wp_export_i64(a->part, b->part);
        if (c == 0)
            c = wp_export_i64(a->start, b->start);
        if (c == 0)
            c = wp_export_i64(a->hand, b->hand);
        if (c == 0)
            c = wp_export_i64(a->pos, b->pos);
    }
    if (c == 0)
        c = wp_export_i64(a->at, b->at);
    return c != 0 ? c : strcmp(a->id, b->id);
}

static int wp_export_compare_step(const void *pa, const void *pb)
{
    const wp_export_step_key *a = pa;
    const wp_export_step_key *b = pb;
    int c = a->task == b->task ? 0 : (a->task < b->task ? -1 : 1);
    if (c == 0)
        c = wp_export_i64(a->pos, b->pos);
    return c != 0 ? c : strcmp(a->id, b->id);
}

wp_err wp_export_build(const wp_items *items, wp_arena *arena, wp_buf *out)
{
    const size_t n = items->task_count;
    const size_t ns = items->step_count;
    /* One block for both key arrays: the step keys after the task keys. */
    wp_export_task_key *tasks =
        wp_arena_alloc(arena, n * sizeof(wp_export_task_key) + ns * sizeof(wp_export_step_key));
    if (tasks == NULL)
        return WP_ERR_NO_MEMORY;
    wp_export_step_key *steps = (wp_export_step_key *)(void *)(tasks + n);
    size_t m = 0;
    for (size_t i = 0; i < n; i++) {
        const wp_task_rec *t = &items->tasks[i];
        /* 12.2: of the occurrences (2.7), those the cache has an entry for. */
        if (!t->visible || t->unwritten)
            continue;
        const bool placed = t->place.on_day;
        const bool started = placed && t->place.start >= 0;
        tasks[m] = (wp_export_task_key){
            .placed = placed ? 0 : 1,
            .day = t->place.day,
            .part = t->place.part,
            .start = started ? t->place.start : WP_EXPORT_NO_START,
            .hand = started || t->pos > 0 ? 0 : 1,
            .pos = started ? 0 : t->pos, /* 4.2: pos orders only tasks without a start */
            .at = placed ? t->place.at : t->created,
            .id = t->id.text,
            .task = i,
        };
        m++;
    }
    qsort(tasks, m, sizeof *tasks, wp_export_compare_task);
    size_t ms = 0;
    for (size_t i = 0; i < ns; i++) {
        const wp_step_rec *s = &items->steps[i];
        if (!s->visible)
            continue; /* a visible step's task is a visible task or a series (2.6) */
        steps[ms] =
            (wp_export_step_key){.task = s->task_index, .pos = s->pos, .id = s->id.text, .step = i};
        ms++;
    }
    qsort(steps, ms, sizeof *steps, wp_export_compare_step);

    wp_export_out o = {out, WP_ERR_OK};
    wp_export_put(&o, "\xEF\xBB\xBF", 3); /* U+FEFF */
    wp_export_put(&o, wp_export_header, sizeof wp_export_header - 1);
    wp_export_put(&o, "\r\n", 2);
    for (size_t k = 0; k < m; k++) {
        const size_t ti = tasks[k].task;
        const wp_task_rec *t = &items->tasks[ti];
        wp_export_task(&o, t);
        /* 4.3: the steps of an occurrence are its series', ticked by its own ticks. */
        const size_t owner = wp_items_step_owner(items, ti);
        size_t lo = 0;
        size_t hi = ms;
        while (lo < hi) { /* the first step of this task (steps are sorted by task), or ms */
            const size_t mid = lo + (hi - lo) / 2;
            if (steps[mid].task < owner)
                lo = mid + 1;
            else
                hi = mid;
        }
        for (size_t j = lo; j < ms && steps[j].task == owner; j++)
            wp_export_step(&o, t, &items->steps[steps[j].step],
                           wp_items_step_ticked(items, ti, steps[j].step));
    }
    return o.err;
}
