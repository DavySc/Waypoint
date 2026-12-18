/* core/src/suggest.c: the suggested tasks of 4.5. */
#include "suggest.h"

#include <stdlib.h>
#include <string.h>

#include "day.h"
#include "key.h"

enum {
    SG_RECENT = 28,      /* 4.5: the recent days */
    SG_WEEKDAY_DAYS = 3, /* kind 2: at least 3 recent days */
    SG_PART_DAYS = 4     /* kind 3: at least 4 recent days */
};

static const char *const sg_part_reason[4] = {NULL, "Usual in the morning",
                                              "Usual in the afternoon", "Usual in the evening"};

typedef struct sg_key {
    const uint8_t *k;
    size_t n;
} sg_key;

/* Byte order, a prefix before the longer string (0.5). */
static int sg_key_cmp(sg_key a, sg_key b)
{
    const size_t m = a.n < b.n ? a.n : b.n;
    const int c = m > 0 ? memcmp(a.k, b.k, m) : 0;
    if (c != 0)
        return c;
    return a.n < b.n ? -1 : a.n > b.n ? 1 : 0;
}

/* The key of `len` bytes, copied into the arena. */
static wp_err sg_key_of(wp_arena *arena, wp_buf *tmp, const uint8_t *text, size_t len, sg_key *out)
{
    wp_buf_clear(tmp);
    wp_err e = wp_key(tmp, text, len);
    if (e != WP_ERR_OK)
        return e;
    uint8_t *p = wp_arena_alloc(arena, tmp->len);
    if (p == NULL)
        return WP_ERR_NO_MEMORY;
    if (tmp->len > 0)
        memcpy(p, tmp->data, tmp->len);
    out->k = p;
    out->n = tmp->len;
    return WP_ERR_OK;
}

/* The index of the task with id `id` among tasks[lo..hi) (by id ascending), or n. */
static size_t sg_find_run(const wp_task_rec *tasks, size_t lo, size_t hi, size_t n, const char *id)
{
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        const int c = strcmp(tasks[mid].id.text, id);
        if (c == 0)
            return mid;
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return n;
}

/* The index of the task with id `id` in `tasks`, or n.  `tasks` is items.h's: the records of the
   cache by id, then the occurrences with no entry (`unwritten`, 2.7) by id. */
static size_t sg_find(const wp_task_rec *tasks, size_t n, const char *id)
{
    size_t lo = 0, hi = n;
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        if (tasks[mid].unwritten)
            hi = mid;
        else
            lo = mid + 1;
    }
    const size_t i = sg_find_run(tasks, 0, lo, n, id);
    return i != n ? i : sg_find_run(tasks, lo, n, n, id);
}

/* The keys of the visible tasks (keys[i].k NULL for the others): the key (8.1) each record
   carries from items.c. */
static wp_err sg_task_keys(const wp_task_rec *tasks, size_t n, wp_arena *arena, sg_key **out)
{
    sg_key *keys = wp_arena_alloc(arena, n * sizeof *keys);
    if (keys == NULL)
        return WP_ERR_NO_MEMORY;
    for (size_t i = 0; i < n; i++) {
        keys[i].k = tasks[i].visible ? tasks[i].key : NULL;
        keys[i].n = tasks[i].visible ? tasks[i].key_len : 0;
    }
    *out = keys;
    return WP_ERR_OK;
}

static bool sg_counts(const wp_task_rec *tasks, size_t n, const sg_key *keys,
                      const wp_suggest_added *a, size_t *index)
{
    const size_t i = sg_find(tasks, n, a->task.text);
    *index = i;
    if (i == n)
        return false;
    const wp_task_rec *t = &tasks[i];
    return t->visible && !t->place.on_day && !t->done &&
           sg_key_cmp(keys[i], (sg_key){a->key, a->key_len}) == 0;
}

wp_err wp_suggest_counting(const wp_task_rec *tasks, size_t n, const wp_suggest_added *added,
                           size_t added_count, wp_arena *arena, bool *counts)
{
    sg_key *keys = NULL;
    wp_err e = sg_task_keys(tasks, n, arena, &keys);
    if (e != WP_ERR_OK)
        return e;
    for (size_t j = 0; j < added_count; j++) {
        size_t i;
        counts[j] = sg_counts(tasks, n, keys, &added[j], &i);
    }
    return WP_ERR_OK;
}

/* ---- the key table: every visible task's key, `created` and taken (and each series', D-R-17)  */

typedef struct sg_entry {
    sg_key key;
    int64_t created; /* -1 for an added task that counts (4.5: it is passed over) */
    bool taken;
} sg_entry;

/* The first entry whose key is not below `k`. */
static size_t sg_lower(const sg_entry *table, size_t m, sg_key k)
{
    size_t lo = 0, hi = m;
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        if (sg_key_cmp(table[mid].key, k) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

/* Of the visible tasks with key `k`: the greatest `created` (-1 when none) and whether the key
   is taken. */
static void sg_lookup(const sg_entry *table, size_t m, sg_key k, int64_t *created, bool *taken)
{
    *created = -1;
    *taken = false;
    for (size_t i = sg_lower(table, m, k); i < m && sg_key_cmp(table[i].key, k) == 0; i++) {
        if (table[i].created > *created)
            *created = table[i].created;
        if (table[i].taken)
            *taken = true;
    }
}

/* ---- the candidates ------------------------------------------------------------------- */

typedef struct sg_cand {
    const uint8_t *title;
    size_t title_len;
    const char *icon;
    int len;
    const char *reason;
    sg_key key;
} sg_cand;

/* A history task (or a task with a next step) as the sorts see it. */
typedef struct sg_hist {
    sg_key key;
    wp_date day;
    int part;
    int64_t done_at;
    int64_t created;
    const char *id;
    size_t task;
    size_t step;
} sg_hist;

/* Kind 1: `created` descending, then id. */
static int sg_next_cmp(const void *pa, const void *pb)
{
    const sg_hist *a = pa, *b = pb;
    if (a->created != b->created)
        return a->created > b->created ? -1 : 1;
    return strcmp(a->id, b->id);
}

/* Kinds 2 and 3: by key, then part, then day. */
static int sg_hist_cmp(const void *pa, const void *pb)
{
    const sg_hist *a = pa, *b = pb;
    const int c = sg_key_cmp(a->key, b->key);
    if (c != 0)
        return c;
    if (a->part != b->part)
        return a->part < b->part ? -1 : 1;
    return wp_day_compare(a->day, b->day);
}

/* 4.5: "latest" is the greater day, then done, then id. */
static bool sg_later(const sg_hist *a, const sg_hist *b)
{
    const int c = wp_day_compare(a->day, b->day);
    if (c != 0)
        return c > 0;
    if (a->done_at != b->done_at)
        return a->done_at > b->done_at;
    return strcmp(a->id, b->id) > 0;
}

/* A group that qualifies (kinds 2 and 3). */
typedef struct sg_group {
    size_t days;
    int part;
    sg_key key;
    size_t latest; /* index in the tasks */
} sg_group;

/* By number of days descending, then part, then key. */
static int sg_group_cmp(const void *pa, const void *pb)
{
    const sg_group *a = pa, *b = pb;
    if (a->days != b->days)
        return a->days > b->days ? -1 : 1;
    if (a->part != b->part)
        return a->part < b->part ? -1 : 1;
    return sg_key_cmp(a->key, b->key);
}

/* The groups of h[0..m) (sorted by sg_hist_cmp) by key and part with at least `min` days, sorted
   by sg_group_cmp, into out (room for m). */
static size_t sg_groups(const sg_hist *h, size_t m, size_t min, sg_group *out)
{
    size_t count = 0;
    size_t i = 0;
    while (i < m) {
        size_t j = i + 1, days = 1, latest = i;
        while (j < m && sg_key_cmp(h[j].key, h[i].key) == 0 && h[j].part == h[i].part) {
            if (wp_day_compare(h[j].day, h[j - 1].day) != 0)
                days++;
            if (sg_later(&h[j], &h[latest]))
                latest = j;
            j++;
        }
        if (days >= min)
            out[count++] = (sg_group){days, h[i].part, h[i].key, h[latest].task};
        i = j;
    }
    qsort(out, count, sizeof *out, sg_group_cmp);
    return count;
}

/* A NUL-terminated text: `a` then `blen` bytes of `b` then `c`, in the arena. */
static const char *sg_join(wp_arena *arena, const char *a, const uint8_t *b, size_t blen,
                           const char *c)
{
    const size_t alen = strlen(a), clen = strlen(c);
    char *p = wp_arena_alloc(arena, alen + blen + clen + 1);
    if (p == NULL)
        return NULL;
    memcpy(p, a, alen);
    if (blen > 0)
        memcpy(p + alen, b, blen);
    memcpy(p + alen + blen, c, clen + 1);
    return p;
}

/* Kept candidate positions in order: by key, then position. */
typedef struct sg_pos {
    sg_key key;
    size_t at;
} sg_pos;

static int sg_pos_cmp(const void *pa, const void *pb)
{
    const sg_pos *a = pa, *b = pb;
    const int c = sg_key_cmp(a->key, b->key);
    if (c != 0)
        return c;
    return a->at < b->at ? -1 : a->at > b->at ? 1 : 0;
}

typedef struct sg_ctx {
    const wp_task_rec *tasks;
    size_t n;
    const wp_step_rec *steps;
    size_t ns;
    wp_date today, low; /* the recent days are low <= d < today */
    wp_arena *arena;
    wp_buf tmp;
    sg_key *keys;
    sg_entry *table;
    size_t table_count;
    sg_cand *cands;
    size_t cand_count;
} sg_ctx;

static bool sg_recent(const sg_ctx *c, wp_date d)
{
    return wp_day_compare(d, c->low) >= 0 && wp_day_compare(d, c->today) < 0;
}

/* True when step a comes before step b in a task's list (pos, then id). */
static bool sg_step_before(const wp_step_rec *a, const wp_step_rec *b)
{
    if (a->pos != b->pos)
        return a->pos < b->pos;
    return strcmp(a->id.text, b->id.text) < 0;
}

/* 4.3: `step` is ticked on the occurrence `occ`. */
static bool sg_ticked(const wp_task_rec *occ, const wp_step_rec *step)
{
    for (size_t k = 0; k < occ->tick_count; k++) {
        if (strcmp(occ->ticks[k].text, step->id.text) == 0)
            return true;
    }
    return false;
}

/* Kind 1. */
static wp_err sg_next_steps(sg_ctx *c)
{
    sg_hist *found = wp_arena_alloc(c->arena, c->n * sizeof *found);
    if (found == NULL)
        return WP_ERR_NO_MEMORY;
    /* first[i]: task i's first open step in list order (pos, then id, as
       wp_lists_steps), found in one pass over the steps. */
    size_t *first = wp_arena_alloc(c->arena, c->n * sizeof *first);
    if (first == NULL)
        return WP_ERR_NO_MEMORY;
    for (size_t i = 0; i < c->n; i++)
        first[i] = SIZE_MAX;
    for (size_t j = 0; j < c->ns; j++) {
        const wp_step_rec *s = &c->steps[j];
        if (!s->visible || s->done || s->task_index >= c->n || c->tasks[s->task_index].occurrence)
            continue;
        size_t *f = &first[s->task_index];
        if (*f == SIZE_MAX || sg_step_before(s, &c->steps[*f]))
            *f = j;
    }
    /* 4.3: an occurrence has the steps of its series, each ticked by its own tick. */
    for (size_t i = 0; i < c->n; i++) {
        const wp_task_rec *t = &c->tasks[i];
        if (!t->occurrence || !t->visible || t->done || t->steps_done == 0)
            continue;
        for (size_t j = 0; j < c->ns; j++) {
            const wp_step_rec *s = &c->steps[j];
            if (!s->visible || s->task_index != t->series_index || sg_ticked(t, s))
                continue;
            if (first[i] == SIZE_MAX || sg_step_before(s, &c->steps[first[i]]))
                first[i] = j;
        }
    }
    size_t m = 0;
    for (size_t i = 0; i < c->n; i++) {
        const wp_task_rec *t = &c->tasks[i];
        if (!t->visible || t->done || t->steps_done == 0 || first[i] == SIZE_MAX)
            continue;
        if (t->place.on_day && wp_day_compare(t->place.day, c->today) != 0 &&
            !sg_recent(c, t->place.day))
            continue;
        const wp_step_rec *s = &c->steps[first[i]];
        sg_key key;
        wp_err e = sg_key_of(c->arena, &c->tmp, s->title, s->title_len, &key);
        if (e != WP_ERR_OK)
            return e;
        int64_t created;
        bool taken;
        sg_lookup(c->table, c->table_count, key, &created, &taken);
        if (created > t->created)
            continue;
        found[m++] = (sg_hist){key, {0, 0, 0}, 0, 0, t->created, t->id.text, i, first[i]};
    }
    qsort(found, m, sizeof *found, sg_next_cmp);
    for (size_t j = 0; j < m; j++) {
        const wp_task_rec *t = &c->tasks[found[j].task];
        const wp_step_rec *s = &c->steps[found[j].step];
        const char *reason = sg_join(c->arena, "Next step of ", t->title, t->title_len, "");
        if (reason == NULL)
            return WP_ERR_NO_MEMORY;
        c->cands[c->cand_count++] =
            (sg_cand){s->title, s->title_len, t->icon, 0, reason, found[j].key};
    }
    return WP_ERR_OK;
}

/* Each group's latest task, with `reason`, or with its part's reason when `reason` is NULL. */
static void sg_emit(sg_ctx *c, const sg_group *g, size_t count, const char *reason_or_null)
{
    for (size_t j = 0; j < count; j++) {
        const wp_task_rec *t = &c->tasks[g[j].latest];
        const char *reason = reason_or_null != NULL ? reason_or_null : sg_part_reason[g[j].part];
        c->cands[c->cand_count++] =
            (sg_cand){t->title, t->title_len, t->icon, t->len, reason, g[j].key};
    }
}

/* Kinds 2 and 3, from the history tasks. */
static wp_err sg_usual(sg_ctx *c)
{
    sg_hist *h = wp_arena_alloc(c->arena, c->n * sizeof *h);
    sg_group *g = wp_arena_alloc(c->arena, c->n * sizeof *g);
    if (h == NULL || g == NULL)
        return WP_ERR_NO_MEMORY;
    int weekdays[2];
    size_t wcount = 0;
    weekdays[wcount++] = wp_day_weekday(c->today);
    wp_date next;
    if (wp_day_next(c->today, &next))
        weekdays[wcount++] = wp_day_weekday(next);
    for (size_t w = 0; w < wcount; w++) {
        size_t m = 0;
        for (size_t i = 0; i < c->n; i++) {
            const wp_task_rec *t = &c->tasks[i];
            if (!t->visible || !t->done || !t->place.on_day || !sg_recent(c, t->place.day) ||
                wp_day_weekday(t->place.day) != weekdays[w])
                continue;
            h[m++] =
                (sg_hist){c->keys[i], t->place.day, 0, t->done_at, t->created, t->id.text, i, 0};
        }
        qsort(h, m, sizeof *h, sg_hist_cmp);
        const size_t count = sg_groups(h, m, SG_WEEKDAY_DAYS, g);
        if (count > 0) {
            const char *reason =
                sg_join(c->arena, "Usual on ", (const uint8_t *)wp_day_weekday_name(weekdays[w]),
                        strlen(wp_day_weekday_name(weekdays[w])), "s");
            if (reason == NULL)
                return WP_ERR_NO_MEMORY;
            sg_emit(c, g, count, reason);
        }
    }
    size_t m = 0;
    for (size_t i = 0; i < c->n; i++) {
        const wp_task_rec *t = &c->tasks[i];
        if (!t->visible || !t->done || !t->place.on_day || !sg_recent(c, t->place.day) ||
            t->place.part == 0)
            continue;
        h[m++] = (sg_hist){
            c->keys[i], t->place.day, t->place.part, t->done_at, t->created, t->id.text, i, 0};
    }
    qsort(h, m, sizeof *h, sg_hist_cmp);
    sg_emit(c, g, sg_groups(h, m, SG_PART_DAYS, g), NULL);
    return WP_ERR_OK;
}

/* 4.5: a series has no `until`, or its `until` or its first day is not before today. */
static bool sg_still_repeats(const wp_task_rec *series, wp_date today)
{
    return !series->repeat.has_until || wp_day_compare(series->repeat.until, today) >= 0 ||
           wp_day_compare(series->place.day, today) >= 0;
}

static wp_err sg_list(sg_ctx *c, int64_t today_start, const wp_suggest_added *added,
                      size_t added_count, const wp_suggest_item **out, size_t *count)
{
    const size_t n = c->n;
    wp_err e = sg_task_keys(c->tasks, n, c->arena, &c->keys);
    if (e != WP_ERR_OK)
        return e;
    bool *counting = wp_arena_alloc(c->arena, n * sizeof *counting);
    bool *added_counts = wp_arena_alloc(c->arena, added_count * sizeof *added_counts);
    c->table = wp_arena_alloc(c->arena, n * sizeof *c->table);
    /* Next steps at most one per task, weekdays two per history task, parts one. */
    c->cands = wp_arena_alloc(c->arena, 4 * n * sizeof *c->cands);
    if (counting == NULL || added_counts == NULL || c->table == NULL || c->cands == NULL)
        return WP_ERR_NO_MEMORY;
    memset(counting, 0, n * sizeof *counting);
    for (size_t j = 0; j < added_count; j++) {
        size_t i;
        added_counts[j] = sg_counts(c->tasks, n, c->keys, &added[j], &i);
        if (added_counts[j])
            counting[i] = true;
    }
    /* The table in the order of the keys: each task at its key_rank (items.c), so no sort. */
    size_t *by_rank = wp_arena_alloc(c->arena, n * sizeof *by_rank);
    if (by_rank == NULL)
        return WP_ERR_NO_MEMORY;
    for (size_t i = 0; i < n; i++)
        by_rank[c->tasks[i].key_rank] = i;
    c->table_count = 0;
    for (size_t r = 0; r < n; r++) {
        const size_t i = by_rank[r];
        const wp_task_rec *t = &c->tasks[i];
        if (!t->visible) {
            /* 4.5 (docs/PLAN.md D-R-17): a series with a title, not deleted, stands for its
               occurrences in the test of the next steps, and takes its key while it repeats. */
            if (!t->series || t->title_len == 0 || t->deleted)
                continue;
            sg_key key = {NULL, 0};
            if ((e = sg_key_of(c->arena, &c->tmp, t->title, t->title_len, &key)) != WP_ERR_OK)
                return e;
            c->table[c->table_count++] = (sg_entry){key, t->created, sg_still_repeats(t, c->today)};
            continue;
        }
        const bool on_list = !t->place.on_day && (!t->done || t->done_at >= today_start);
        const bool ahead = t->place.on_day && wp_day_compare(t->place.day, c->today) >= 0;
        c->table[c->table_count++] = (sg_entry){c->keys[i], counting[i] ? -1 : t->created,
                                                !counting[i] && (on_list || ahead)};
    }

    c->cand_count = 0;
    if ((e = sg_next_steps(c)) != WP_ERR_OK || (e = sg_usual(c)) != WP_ERR_OK)
        return e;

    /* Leave out the taken keys and every candidate after the first of its key. */
    sg_pos *pos = wp_arena_alloc(c->arena, c->cand_count * sizeof *pos);
    bool *keep = wp_arena_alloc(c->arena, c->cand_count * sizeof *keep);
    wp_suggest_item *items = wp_arena_alloc(c->arena, c->cand_count * sizeof *items);
    if (pos == NULL || keep == NULL || items == NULL)
        return WP_ERR_NO_MEMORY;
    for (size_t j = 0; j < c->cand_count; j++)
        pos[j] = (sg_pos){c->cands[j].key, j};
    qsort(pos, c->cand_count, sizeof *pos, sg_pos_cmp);
    for (size_t j = 0; j < c->cand_count; j++)
        keep[pos[j].at] = j == 0 || sg_key_cmp(pos[j].key, pos[j - 1].key) != 0;
    size_t m = 0;
    for (size_t j = 0; j < c->cand_count; j++) {
        const sg_cand *k = &c->cands[j];
        int64_t created;
        bool taken;
        sg_lookup(c->table, c->table_count, k->key, &created, &taken);
        if (!keep[j] || taken)
            continue;
        bool is_added = false;
        for (size_t a = 0; a < added_count; a++)
            if (added_counts[a] &&
                sg_key_cmp((sg_key){added[a].key, added[a].key_len}, k->key) == 0)
                is_added = true;
        items[m++] = (wp_suggest_item){k->title,  k->title_len, k->icon,  k->len,
                                       k->reason, k->key.k,     k->key.n, is_added};
    }
    *out = m == 0 ? NULL : items;
    *count = m;
    return WP_ERR_OK;
}

wp_err wp_suggest_list(const wp_task_rec *tasks, size_t n, const wp_step_rec *steps, size_t ns,
                       wp_date today, int64_t today_start, const wp_suggest_added *added,
                       size_t added_count, wp_arena *arena, const wp_suggest_item **out,
                       size_t *count)
{
    sg_ctx c;
    memset(&c, 0, sizeof c);
    c.tasks = tasks;
    c.n = n;
    c.steps = steps;
    c.ns = ns;
    c.today = today;
    c.low = today;
    for (int i = 0; i < SG_RECENT && wp_day_prev(c.low, &c.low); i++)
        ;
    c.arena = arena;
    wp_buf_init(&c.tmp);
    wp_err e = sg_list(&c, today_start, added, added_count, out, count);
    wp_buf_free(&c.tmp);
    return e;
}

/* ---- the memory-only state ----------------------------------------------------------- */

void wp_suggest_state_init(wp_suggest_state *st, wp_date today)
{
    memset(st, 0, sizeof *st);
    st->day = today;
}

void wp_suggest_state_clear(wp_suggest_state *st)
{
    for (size_t i = 0; i < st->added_count; i++)
        free((void *)st->added[i].key);
    st->added_count = 0;
}

void wp_suggest_state_free(wp_suggest_state *st)
{
    wp_suggest_state_clear(st);
    free(st->added);
    st->added = NULL;
    st->added_cap = 0;
}

void wp_suggest_state_today(wp_suggest_state *st, wp_date today)
{
    if (wp_day_compare(st->day, today) == 0)
        return;
    st->day = today;
    st->page = 0;
    wp_suggest_state_clear(st);
}

/* A malloc'd copy of `len` bytes (at least one byte is allocated). */
static uint8_t *sg_dup(const uint8_t *bytes, size_t len)
{
    uint8_t *p = malloc(len > 0 ? len : 1);
    if (p != NULL && len > 0)
        memcpy(p, bytes, len);
    return p;
}

wp_err wp_suggest_state_reserve(wp_suggest_state *st, const uint8_t *key, size_t key_len)
{
    if (st->added_count == st->added_cap) {
        const size_t cap = st->added_cap == 0 ? 4 : 2 * st->added_cap;
        wp_suggest_added *grown = realloc(st->added, cap * sizeof *grown);
        if (grown == NULL)
            return WP_ERR_NO_MEMORY;
        st->added = grown;
        st->added_cap = cap;
    }
    uint8_t *copy = sg_dup(key, key_len);
    if (copy == NULL)
        return WP_ERR_NO_MEMORY;
    memset(&st->added[st->added_count], 0, sizeof st->added[st->added_count]);
    st->added[st->added_count].key = copy;
    st->added[st->added_count].key_len = key_len;
    return WP_ERR_OK;
}

void wp_suggest_state_commit(wp_suggest_state *st, const wp_id *task, bool written)
{
    WP_ASSERT(st->added_count < st->added_cap && st->added[st->added_count].key != NULL);
    if (!written) {
        free((void *)st->added[st->added_count].key);
        st->added[st->added_count].key = NULL;
        return;
    }
    st->added[st->added_count].task = *task;
    st->added_count++;
}

wp_err wp_suggest_state_copy(const wp_suggest_state *from, wp_suggest_state *to)
{
    to->day = from->day;
    to->page = from->page;
    for (size_t i = 0; i < from->added_count; i++) {
        wp_err e = wp_suggest_state_reserve(to, from->added[i].key, from->added[i].key_len);
        if (e != WP_ERR_OK) {
            wp_suggest_state_free(to);
            return e;
        }
        wp_suggest_state_commit(to, &from->added[i].task, true);
    }
    return WP_ERR_OK;
}
