#include "offers.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "buf.h"
#include "day.h"
#include "err.h"
#include "fit.h"
#include "record.h"

/* One offer before the sort: its 5.5 order, and the index of its entry in the
   arrays built by wp_offers_list. */
typedef struct wp_offers_key {
    wp_fit_order order;
    size_t index;
} wp_offers_key;

static bool is_run_task(const wp_task_rec *task, const uint8_t *run_task, size_t run_len)
{
    return run_task && run_len == 17 && memcmp(run_task, task->id.text, 17) == 0;
}

static int compare_key(const void *pa, const void *pb)
{
    const wp_offers_key *a = pa;
    const wp_offers_key *b = pb;
    return wp_fit_offer_cmp(&a->order, &b->order);
}

/* Copies a span of `lines` into `arena` with a NUL after it. */
static wp_err copy_span(wp_arena *arena, const wp_buf *lines, wp_span span, const char **out)
{
    char *copy = wp_arena_alloc(arena, span.len + 1);
    if (!copy)
        return WP_ERR_NO_MEMORY;
    if (span.len)
        memcpy(copy, lines->data + span.off, span.len);
    copy[span.len] = '\0';
    *out = copy;
    return WP_ERR_OK;
}

int64_t wp_offers_free(const wp_task_rec *tasks, size_t n, const int budget[7], wp_date day)
{
    int64_t load = 0;
    for (size_t i = 0; i < n; i++) {
        const wp_task_rec *t = &tasks[i];
        if (t->visible && t->place.on_day && wp_day_compare(t->place.day, day) == 0)
            load += t->len;
    }
    return (int64_t)budget[wp_day_weekday(day)] - load;
}

wp_err wp_offers_list(const wp_task_rec *tasks, size_t n, const int budget[7], wp_date day,
                      wp_date today, const uint8_t *run_task, size_t run_len, wp_arena *arena,
                      const wp_offers_offer **list, size_t *count)
{
    wp_date next;
    if (wp_day_compare(day, today) < 0 || !wp_day_next(day, &next)) {
        *list = NULL;
        *count = 0;
        return WP_ERR_OK;
    }
    int weekday = wp_day_weekday(day);
    int next_weekday = wp_day_weekday(next);

    /* One pass (PERF-2): the loads of D and of D + 1, and the candidates on D.
       n + 1 keeps the allocation valid for n = 0. */
    size_t *cand = wp_arena_alloc(arena, (n + 1) * sizeof *cand);
    if (!cand)
        return WP_ERR_NO_MEMORY;
    int64_t load_day = 0;
    int64_t load_next = 0;
    size_t ncand = 0;
    for (size_t i = 0; i < n; i++) {
        const wp_task_rec *t = &tasks[i];
        if (!t->visible || !t->place.on_day)
            continue;
        if (wp_day_compare(t->place.day, next) == 0)
            load_next += t->len;
        if (wp_day_compare(t->place.day, day) != 0)
            continue;
        load_day += t->len;
        if (!t->done && t->place.start == -1 && t->len > 0 && !is_run_task(t, run_task, run_len))
            cand[ncand++] = i;
    }

    int64_t free_day = (int64_t)budget[weekday] - load_day;
    int64_t free_next = (int64_t)budget[next_weekday] - load_next;
    if (free_day >= 0 || ncand == 0) {
        *list = NULL;
        *count = 0;
        return WP_ERR_OK;
    }

    wp_fit_offer *fit = wp_arena_alloc(arena, ncand * sizeof *fit);
    wp_offers_key *keys = wp_arena_alloc(arena, ncand * sizeof *keys);
    wp_offers_offer *out = wp_arena_alloc(arena, ncand * sizeof *out);
    if (!fit || !keys || !out)
        return WP_ERR_NO_MEMORY;

    wp_err e = WP_ERR_OK;
    wp_buf lines;
    wp_buf_init(&lines);
    for (size_t k = 0; e == WP_ERR_OK && k < ncand; k++)
        e = wp_fit_offer_lines(&lines, free_day, free_next, tasks[cand[k]].len, weekday, &fit[k]);

    if (e == WP_ERR_OK) {
        for (size_t k = 0; k < ncand; k++) {
            const wp_task_rec *t = &tasks[cand[k]];
            keys[k].order.blue = fit[k].blue;
            keys[k].order.len = t->len;
            keys[k].order.id = t->id.text;
            keys[k].index = k;
        }
        qsort(keys, ncand, sizeof *keys, compare_key);
    }

    for (size_t k = 0; e == WP_ERR_OK && k < ncand; k++) {
        const wp_offers_key *key = &keys[k];
        const wp_fit_offer *f = &fit[key->index];
        wp_offers_offer *o = &out[k];
        o->task = cand[key->index];
        o->first_amber = f->first_amber;
        o->blue = f->blue;
        o->second = NULL;
        e = copy_span(arena, &lines, f->first, &o->first);
        if (e == WP_ERR_OK && f->second.len)
            e = copy_span(arena, &lines, f->second, &o->second);
    }

    wp_buf_free(&lines);
    if (e != WP_ERR_OK)
        return e;
    *list = out;
    *count = ncand;
    return WP_ERR_OK;
}

bool wp_offers_has(const wp_offers_offer *list, size_t count, const wp_task_rec *tasks,
                   const wp_id *task)
{
    for (size_t i = 0; i < count; i++) {
        if (memcmp(tasks[list[i].task].id.text, task->text, 17) == 0)
            return true;
    }
    return false;
}
