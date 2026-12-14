#include "notes.h"

#include <string.h>

#include "day.h"
#include "err.h"
#include "fmt.h"
#include "offers.h"
#include "waypoint.h" /* WP_TEXT_SEPARATOR */

static bool same_bytes(const uint8_t *a, size_t a_len, const uint8_t *b, size_t b_len)
{
    return a_len == b_len && (a_len == 0 || memcmp(a, b, a_len) == 0);
}

/* 8.2: tasks[t] counts as a sample of a task with key `key` that is not tasks[not_x]. */
static bool notes_counts(const wp_task_rec *tasks, size_t t, const uint8_t *key, size_t key_len,
                         size_t not_x)
{
    const wp_task_rec *s = &tasks[t];
    return t != not_x && s->visible && s->done && s->measured >= 1 &&
           same_bytes(s->key, s->key_len, key, key_len);
}

/* 8.2: tasks[a] comes before tasks[b]: `done` descending, then id. */
static bool notes_before(const wp_task_rec *tasks, size_t a, size_t b)
{
    if (tasks[a].done_at != tasks[b].done_at)
        return tasks[a].done_at > tasks[b].done_at;
    return strcmp(tasks[a].id.text, tasks[b].id.text) < 0;
}

size_t wp_notes_key_samples(const wp_task_rec *tasks, size_t n, size_t via, const uint8_t *key,
                            size_t key_len, size_t not_x, size_t out[3])
{
    size_t k = 0;
    if (via != SIZE_MAX && tasks[via].samples != NULL) {
        /* items.c's list of the key's samples, already in the order of 8.2. */
        const wp_task_rec *v = &tasks[via];
        for (size_t i = 0; i < v->sample_count && k < 3; i++)
            if (v->samples[i] != not_x)
                out[k++] = v->samples[i];
        return k;
    }
    for (size_t t = 0; t < n; t++) {
        if (!notes_counts(tasks, t, key, key_len, not_x))
            continue;
        size_t i = k < 3 ? k++ : 3; /* insert t among the first three kept */
        while (i > 0 && notes_before(tasks, t, out[i - 1])) {
            if (i < 3)
                out[i] = out[i - 1];
            i--;
        }
        if (i < 3)
            out[i] = t;
    }
    return k;
}

size_t wp_notes_samples(const wp_task_rec *tasks, size_t n, size_t x, size_t out[3])
{
    return wp_notes_key_samples(tasks, n, x, tasks[x].key, tasks[x].key_len, x, out);
}

bool wp_notes_key_usual(const wp_task_rec *tasks, size_t n, size_t via, const uint8_t *key,
                        size_t key_len, size_t not_x, int *usual)
{
    size_t s[3];
    const size_t count = wp_notes_key_samples(tasks, n, via, key, key_len, not_x, s);
    if (count < 2) /* 8.3: two samples are enough */
        return false;
    const int64_t m[3] = {tasks[s[0]].measured, tasks[s[1]].measured,
                          count == 3 ? tasks[s[2]].measured : 0};
    *usual = wp_usually_round(m, count);
    return true;
}

bool wp_notes_usual(const wp_task_rec *tasks, size_t n, size_t x, int *usual)
{
    return wp_notes_key_usual(tasks, n, x, tasks[x].key, tasks[x].key_len, x, usual);
}

bool wp_notes_running(const wp_task_rec *t, const uint8_t *run_task, size_t run_len)
{
    return run_task != NULL && t->visible && !t->done &&
           same_bytes(run_task, run_len, (const uint8_t *)t->id.text, strlen(t->id.text));
}

bool wp_notes_untimed(const wp_task_rec *t, int64_t today_start, const uint8_t *run_task,
                      size_t run_len)
{
    return t->visible && t->done && t->done_at >= today_start && !t->timed &&
           (run_task == NULL ||
            !same_bytes(run_task, run_len, (const uint8_t *)t->id.text, strlen(t->id.text)));
}

wp_usually_note_kind wp_notes_card(const wp_task_rec *tasks, size_t n, size_t x, bool running,
                                   int *usual)
{
    const wp_task_rec *t = &tasks[x];
    if (running || !t->visible || t->done)
        return WP_USUALLY_NOTE_NONE;
    int u = 0;
    const bool has = wp_notes_usual(tasks, n, x, &u);
    *usual = u;
    return wp_usually_note(t->len, t->kept, has, u);
}

wp_err wp_notes_last(wp_buf *out, const wp_task_rec *tasks, size_t n, size_t x)
{
    size_t start = out->len;
    size_t s[3];
    size_t count = wp_notes_samples(tasks, n, x, s);
    wp_err e = wp_buf_append_str(out, count == 3 ? "Last three times: " : "Last two times: ");
    for (size_t i = 0; e == WP_ERR_OK && i < count; i++) {
        if (i > 0)
            e = wp_buf_append_str(out, WP_TEXT_SEPARATOR);
        if (e == WP_ERR_OK)
            e = wp_fmt_minutes(out, tasks[s[i]].measured);
    }
    if (e != WP_ERR_OK)
        out->len = start;
    return e;
}

wp_err wp_notes_after(wp_buf *out, const wp_task_rec *tasks, size_t n, const int budget[7],
                      size_t x, int minutes, bool *amber)
{
    const wp_task_rec *t = &tasks[x];
    WP_ASSERT(t->place.on_day);
    const int64_t r = wp_offers_free(tasks, n, budget, t->place.day) - (minutes - t->len);
    size_t start = out->len;
    wp_err e = wp_buf_append_str(out, wp_day_weekday_name(wp_day_weekday(t->place.day)));
    if (e == WP_ERR_OK && r > 0) {
        e = wp_buf_append_str(out, " would have ");
        if (e == WP_ERR_OK)
            e = wp_fmt_minutes(out, r);
        if (e == WP_ERR_OK)
            e = wp_buf_append_str(out, " free");
    } else if (e == WP_ERR_OK && r == 0) {
        e = wp_buf_append_str(out, " would fit exactly");
    } else if (e == WP_ERR_OK) {
        e = wp_buf_append_str(out, " would be ");
        if (e == WP_ERR_OK)
            e = wp_fmt_minutes(out, -r);
        if (e == WP_ERR_OK)
            e = wp_buf_append_str(out, " over");
    }
    if (e != WP_ERR_OK) {
        out->len = start;
        return e;
    }
    *amber = r < 0;
    return WP_ERR_OK;
}
