#include "lists.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "day.h"
#include "err.h"

/* A start of 1440 sorts tasks without a start after all the others (4.2). */
#define WP_LISTS_NO_START 1440

/* Each list sorts its own key structs with qsort (no qsort_r, no global state).
   Ids are NUL-terminated ASCII, so strcmp gives the byte order of the id texts (0.3). */

/* 4.1, 4.2: `hand` is 0 for a task with `pos` > 0 (by hand) and 1 for one with `pos` 0; hand
   positioned tasks come first, by `pos`. */
typedef struct wp_lists_todo_key {
    int prio;
    int hand;
    int64_t pos;
    int64_t created;
    const char *id;
    size_t task;
} wp_lists_todo_key;

typedef struct wp_lists_day_key {
    int part;
    int start; /* the start, or WP_LISTS_NO_START */
    int hand;  /* as for the To-do list; 0 for a task with a start */
    int64_t pos;
    int64_t at;
    const char *id;
    size_t task;
} wp_lists_day_key;

typedef struct wp_lists_step_key {
    int64_t pos;
    const char *id;
    size_t step;
} wp_lists_step_key;

static int compare_i64(int64_t a, int64_t b)
{
    if (a != b)
        return a < b ? -1 : 1;
    return 0;
}

static int compare_todo(const void *pa, const void *pb)
{
    const wp_lists_todo_key *a = pa;
    const wp_lists_todo_key *b = pb;
    if (a->prio != b->prio)
        return a->prio > b->prio ? -1 : 1; /* prio 3 first */
    if (a->hand != b->hand)
        return a->hand < b->hand ? -1 : 1;
    if (a->pos != b->pos)
        return compare_i64(a->pos, b->pos);
    if (a->created != b->created)
        return compare_i64(a->created, b->created);
    return strcmp(a->id, b->id);
}

static int compare_day(const void *pa, const void *pb)
{
    const wp_lists_day_key *a = pa;
    const wp_lists_day_key *b = pb;
    if (a->part != b->part)
        return a->part < b->part ? -1 : 1;
    if (a->start != b->start)
        return a->start < b->start ? -1 : 1;
    if (a->hand != b->hand)
        return a->hand < b->hand ? -1 : 1;
    if (a->pos != b->pos)
        return compare_i64(a->pos, b->pos);
    if (a->at != b->at)
        return compare_i64(a->at, b->at);
    return strcmp(a->id, b->id);
}

static int compare_step(const void *pa, const void *pb)
{
    const wp_lists_step_key *a = pa;
    const wp_lists_step_key *b = pb;
    if (a->pos != b->pos)
        return compare_i64(a->pos, b->pos);
    return strcmp(a->id, b->id);
}

wp_err wp_lists_todo(const wp_task_rec *tasks, size_t n, wp_arena *arena, wp_lists_group groups[4])
{
    wp_lists_todo_key *keys = wp_arena_alloc(arena, n * sizeof *keys);
    if (keys == NULL)
        return WP_ERR_NO_MEMORY;
    size_t m = 0;
    for (size_t i = 0; i < n; i++) {
        if (!tasks[i].visible || tasks[i].place.on_day)
            continue;
        keys[m].prio = tasks[i].prio;
        keys[m].hand = tasks[i].pos > 0 ? 0 : 1;
        keys[m].pos = tasks[i].pos;
        keys[m].created = tasks[i].created;
        keys[m].id = tasks[i].id.text;
        keys[m].task = i;
        m++;
    }
    qsort(keys, m, sizeof *keys, compare_todo);

    size_t *order = wp_arena_alloc(arena, m * sizeof *order);
    if (order == NULL)
        return WP_ERR_NO_MEMORY;
    for (size_t k = 0; k < m; k++)
        order[k] = keys[k].task;

    /* The keys are sorted by prio, highest first, so each group is a run. */
    size_t at = 0;
    for (int g = 0; g < 4; g++) {
        int prio = 3 - g;
        size_t start = at;
        while (at < m && keys[at].prio == prio)
            at++;
        groups[g].prio = prio;
        groups[g].task = order + start;
        groups[g].count = at - start;
    }
    return WP_ERR_OK;
}

wp_err wp_lists_day(const wp_task_rec *tasks, size_t n, wp_date day, wp_arena *arena,
                    wp_lists_part parts[4])
{
    wp_lists_day_key *keys = wp_arena_alloc(arena, n * sizeof *keys);
    if (keys == NULL)
        return WP_ERR_NO_MEMORY;
    size_t m = 0;
    for (size_t i = 0; i < n; i++) {
        const wp_task_rec *t = &tasks[i];
        /* The stored part, not partOf(start): a task's part is its place (2.1). */
        if (!t->visible || !t->place.on_day || wp_day_compare(t->place.day, day) != 0)
            continue;
        /* Records are checked when set (2.1); a part outside 0..3 is left out, not indexed. */
        if (t->place.part < 0 || t->place.part > 3)
            continue;
        keys[m].part = t->place.part;
        keys[m].start = t->place.start >= 0 ? t->place.start : WP_LISTS_NO_START;
        /* 4.2: `pos` orders only the tasks without a start. */
        keys[m].hand = t->place.start >= 0 || t->pos > 0 ? 0 : 1;
        keys[m].pos = t->place.start >= 0 ? 0 : t->pos;
        keys[m].at = t->place.at;
        keys[m].id = t->id.text;
        keys[m].task = i;
        m++;
    }
    qsort(keys, m, sizeof *keys, compare_day);

    size_t *order = wp_arena_alloc(arena, m * sizeof *order);
    if (order == NULL)
        return WP_ERR_NO_MEMORY;
    for (size_t k = 0; k < m; k++)
        order[k] = keys[k].task;

    size_t at = 0;
    for (int p = 0; p < 4; p++) {
        size_t start = at;
        while (at < m && keys[at].part == p)
            at++;
        parts[p].task = order + start;
        parts[p].count = at - start;
    }
    return WP_ERR_OK;
}

wp_err wp_lists_steps(const wp_step_rec *steps, size_t n, size_t task, wp_arena *arena,
                      const size_t **order, size_t *count)
{
    wp_lists_step_key *keys = wp_arena_alloc(arena, n * sizeof *keys);
    if (keys == NULL)
        return WP_ERR_NO_MEMORY;
    size_t m = 0;
    for (size_t i = 0; i < n; i++) {
        if (!steps[i].visible || steps[i].task_index != task)
            continue;
        keys[m].pos = steps[i].pos;
        keys[m].id = steps[i].id.text;
        keys[m].step = i;
        m++;
    }
    qsort(keys, m, sizeof *keys, compare_step);

    size_t *idx = wp_arena_alloc(arena, m * sizeof *idx);
    if (idx == NULL)
        return WP_ERR_NO_MEMORY;
    for (size_t k = 0; k < m; k++)
        idx[k] = keys[k].step;
    *order = m == 0 ? NULL : idx;
    *count = m;
    return WP_ERR_OK;
}
