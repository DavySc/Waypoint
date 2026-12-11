#include "items.h"

#include <string.h>

#include "entries.h"
#include "id.h"
#include "repeat.h"
#include "values.h"

/* One kept entry: item, field and value copied into the arena. */
typedef struct entry {
    const uint8_t *item;
    size_t item_len;
    const uint8_t *field;
    size_t field_len;
    const uint8_t *value;
    size_t value_len;
    struct entry *next;
} entry;

typedef struct collect {
    wp_arena *arena;
    entry *head;
    size_t count;
    wp_err err; /* the first error; later entries are skipped */
} collect;

static const uint8_t *copy_bytes(wp_arena *arena, const uint8_t *src, size_t len)
{
    uint8_t *p = wp_arena_alloc(arena, len);
    if (p != NULL && len > 0)
        memcpy(p, src, len);
    return p;
}

static void collect_each(void *arg, const uint8_t *item, size_t item_len, const uint8_t *field,
                         size_t field_len, const wp_stamp *stamp, const uint8_t *value,
                         size_t value_len)
{
    (void)stamp;
    collect *c = arg;
    if (c->err != WP_ERR_OK)
        return;
    wp_kind kind = wp_id_kind(item, item_len);
    if (kind != WP_KIND_TASK && kind != WP_KIND_STEP && kind != WP_KIND_SETTINGS)
        return;
    entry *e = wp_arena_alloc(c->arena, sizeof *e);
    if (e == NULL) {
        c->err = WP_ERR_NO_MEMORY;
        return;
    }
    e->item = copy_bytes(c->arena, item, item_len);
    e->field = copy_bytes(c->arena, field, field_len);
    e->value = copy_bytes(c->arena, value, value_len);
    if (e->item == NULL || e->field == NULL || e->value == NULL) {
        c->err = WP_ERR_NO_MEMORY;
        return;
    }
    e->item_len = item_len;
    e->field_len = field_len;
    e->value_len = value_len;
    e->next = c->head;
    c->head = e;
    c->count++;
}

static int compare_bytes(const uint8_t *a, size_t a_len, const uint8_t *b, size_t b_len)
{
    size_t n = a_len < b_len ? a_len : b_len;
    int c = n > 0 ? memcmp(a, b, n) : 0;
    if (c != 0)
        return c;
    return a_len < b_len ? -1 : (a_len > b_len ? 1 : 0);
}

static int compare_entries(const void *pa, const void *pb)
{
    const entry *a = *(const entry *const *)pa;
    const entry *b = *(const entry *const *)pb;
    return compare_bytes(a->item, a->item_len, b->item, b->item_len);
}

static void make_empty(wp_items *items)
{
    /* The window stays: it is the caller's choice, not the cache's. */
    items->tasks = NULL;
    items->task_count = 0;
    items->steps = NULL;
    items->step_count = 0;
    wp_record_budget_init(items->budget);
    items->loaded = false;
}

void wp_items_init(wp_items *items)
{
    memset(items, 0, sizeof *items);
    make_empty(items);
}

void wp_items_window(wp_items *items, wp_date first, size_t days)
{
    if (days == items->window_days && wp_day_compare(first, items->window_first) == 0)
        return;
    items->window_first = first;
    items->window_days = days;
    items->loaded = false;
}

void wp_items_free(wp_items *items)
{
    wp_arena_free(items->arena);
    wp_arena_free(items->scratch);
    items->arena = NULL;
    items->scratch = NULL;
    make_empty(items);
}

/* The end of the group of entries with the item of sorted[i]. */
static size_t group_end(entry *const *sorted, size_t count, size_t i)
{
    size_t j = i + 1;
    while (j < count && compare_entries(&sorted[i], &sorted[j]) == 0)
        j++;
    return j;
}

/* Parse one value in `scratch`; *ok is true when it is JSON and allowed. */
static wp_err parse_allowed(wp_items *items, wp_kind kind, const entry *e, wp_json_doc *doc,
                            bool *ok)
{
    wp_arena_reset(items->scratch);
    bool valid;
    wp_err err = wp_json_parse(e->value, e->value_len, items->scratch, &valid, doc);
    if (err != WP_ERR_OK)
        return err;
    *ok = valid && wp_values_allowed(kind, e->field, e->field_len, doc, 0);
    return WP_ERR_OK;
}

static wp_err fill_task(wp_items *items, entry *const *group, size_t n, wp_task_rec *task)
{
    char id[18];
    memcpy(id, group[0]->item, 17);
    id[17] = '\0';
    wp_record_task_init(task, id);
    wp_id *ticks = NULL;
    for (size_t k = 0; k < n; k++) {
        wp_json_doc doc;
        bool ok;
        wp_err err = parse_allowed(items, WP_KIND_TASK, group[k], &doc, &ok);
        if (err == WP_ERR_OK && ok &&
            wp_id_kind(group[k]->field, group[k]->field_len) == WP_KIND_STEP) {
            /* 2.7: a step's tick on this task as an occurrence. */
            if (doc.nodes[0].kind == WP_JSON_TRUE) {
                if (ticks == NULL &&
                    (ticks = wp_arena_alloc(items->arena, n * sizeof *ticks)) == NULL)
                    return WP_ERR_NO_MEMORY;
                memcpy(ticks[task->tick_count].text, group[k]->field, 17);
                ticks[task->tick_count++].text[17] = '\0';
            }
            continue;
        }
        if (err == WP_ERR_OK && ok)
            err = wp_record_task_set(task, group[k]->field, group[k]->field_len, &doc, 0,
                                     items->arena);
        if (err != WP_ERR_OK)
            return err;
    }
    task->ticks = ticks;
    return WP_ERR_OK;
}

static int compare_tasks(const void *pa, const void *pb)
{
    const wp_task_rec *a = pa;
    const wp_task_rec *b = pb;
    return memcmp(a->id.text, b->id.text, 17);
}

/* 2.7: an allowed `occ` that names the task by its own id. */
static bool occ_names_itself(const wp_task_rec *t)
{
    if (!t->has_occ)
        return false;
    wp_id id;
    wp_repeat_occ_id(&t->occ_task, t->occ_day, &id);
    return memcmp(id.text, t->id.text, 17) == 0;
}

/* The task records: those of the cache, then the occurrences of the
   window's rule days that have no entry (2.7), sorted by id again. */
static wp_err add_window(wp_items *items, wp_task_rec **recs, size_t *count)
{
    wp_task_rec *t = *recs;
    size_t n = *count, extra = 0;
    for (int pass = 0; pass < 2; pass++) {
        size_t added = 0;
        for (size_t i = 0; i < n; i++) {
            if (!t[i].series || !t[i].place.on_day)
                continue;
            wp_date day = items->window_first;
            for (size_t d = 0; d < items->window_days; d++) {
                if (d > 0 && !wp_day_next(day, &day))
                    break;
                if (!wp_repeat_rule_day(&t[i].repeat, t[i].place.day, day))
                    continue;
                wp_id id;
                wp_repeat_occ_id(&t[i].id, day, &id);
                size_t k = wp_items_task(items, (const uint8_t *)id.text, 17);
                wp_task_rec *rec = NULL;
                if (k != SIZE_MAX) {
                    rec = &t[k];
                    if (pass == 1 || rec->occurrence)
                        continue;
                } else if (pass == 0) {
                    added++;
                    continue;
                } else {
                    rec = &t[n + added++];
                    wp_record_task_init(rec, id.text);
                }
                /* The id is occ(S, day): that occurrence, entries or not. */
                rec->occurrence = true;
                rec->occ_task = t[i].id;
                rec->rule_day = day;
            }
        }
        if (pass == 0) {
            extra = added;
            if (extra == 0)
                return WP_ERR_OK;
            wp_task_rec *more = wp_arena_alloc(items->arena, (n + extra) * sizeof *more);
            if (more == NULL)
                return WP_ERR_NO_MEMORY;
            memcpy(more, t, n * sizeof *more);
            t = more;
            items->tasks = t; /* wp_items_task searches the first n, still sorted */
        }
    }
    qsort(t, n + extra, sizeof *t, compare_tasks);
    *recs = t;
    *count = n + extra;
    return WP_ERR_OK;
}

/* 2.7: an occurrence's fields from its series, its derived place, and
   whether it is visible; a series is not visible (2.6). */
static void resolve_task(wp_items *items, wp_task_rec *t)
{
    if (!t->occurrence) {
        t->visible = t->title_len > 0 && !t->deleted && !t->series;
        return;
    }
    t->series_index = wp_items_task(items, (const uint8_t *)t->occ_task.text, 17);
    const wp_task_rec *s = t->series_index == SIZE_MAX ? NULL : &items->tasks[t->series_index];
    if (s == NULL || !s->series) {
        t->series_index = SIZE_MAX;
        t->visible = false;
        return;
    }
    t->title = s->title;
    t->title_len = s->title_len;
    t->created = s->created;
    t->icon = s->icon;
    t->prio = s->prio;
    t->len = s->len;
    t->kept = s->kept;
    if (!t->own_place) {
        t->place = s->place;
        t->place.on_day = true;
        t->place.day = t->rule_day;
        if (!s->place.on_day) {
            t->place.part = 0;
            t->place.start = -1;
            t->place.at = 0;
        }
    }
    const bool rule_day =
        s->place.on_day && wp_repeat_rule_day(&s->repeat, s->place.day, t->rule_day);
    t->visible = s->title_len > 0 && !s->deleted && rule_day && !t->deleted;
    t->repeat_shown = s->repeat.has_until && wp_day_compare(s->repeat.until, t->rule_day) <= 0
                          ? WP_REPEAT_NEVER
                          : s->repeat.every;
}

static wp_err fill_step(wp_items *items, entry *const *group, size_t n, wp_step_rec *step)
{
    char id[18];
    memcpy(id, group[0]->item, 17);
    id[17] = '\0';
    wp_record_step_init(step, id);
    for (size_t k = 0; k < n; k++) {
        wp_json_doc doc;
        bool ok;
        wp_err err = parse_allowed(items, WP_KIND_STEP, group[k], &doc, &ok);
        if (err == WP_ERR_OK && ok)
            err = wp_record_step_set(step, group[k]->field, group[k]->field_len, &doc, 0,
                                     items->arena);
        if (err != WP_ERR_OK)
            return err;
    }
    return WP_ERR_OK;
}

static wp_err fill_budget(wp_items *items, entry *const *group, size_t n)
{
    for (size_t k = 0; k < n; k++) {
        wp_json_doc doc;
        bool ok;
        wp_err err = parse_allowed(items, WP_KIND_SETTINGS, group[k], &doc, &ok);
        if (err != WP_ERR_OK)
            return err;
        if (ok && group[k]->field_len == 6 && memcmp(group[k]->field, "budget", 6) == 0)
            wp_record_budget_set(items->budget, &doc, 0);
    }
    return WP_ERR_OK;
}

/* Build the records from the sorted entries (requirements 2 to 5). */
static wp_err build(wp_items *items, entry *const *sorted, size_t count)
{
    size_t tasks = 0, steps = 0;
    for (size_t i = 0; i < count; i = group_end(sorted, count, i)) {
        wp_kind kind = wp_id_kind(sorted[i]->item, sorted[i]->item_len);
        tasks += kind == WP_KIND_TASK;
        steps += kind == WP_KIND_STEP;
    }
    wp_task_rec *task_recs = wp_arena_alloc(items->arena, tasks * sizeof *task_recs);
    wp_step_rec *step_recs = wp_arena_alloc(items->arena, steps * sizeof *step_recs);
    if (task_recs == NULL || step_recs == NULL)
        return WP_ERR_NO_MEMORY;

    size_t t = 0, s = 0;
    for (size_t i = 0, j; i < count; i = j) {
        j = group_end(sorted, count, i);
        wp_kind kind = wp_id_kind(sorted[i]->item, sorted[i]->item_len);
        wp_err err = WP_ERR_OK;
        if (kind == WP_KIND_TASK)
            err = fill_task(items, sorted + i, j - i, &task_recs[t++]);
        else if (kind == WP_KIND_STEP)
            err = fill_step(items, sorted + i, j - i, &step_recs[s++]);
        else
            err = fill_budget(items, sorted + i, j - i);
        if (err != WP_ERR_OK)
            return err;
    }
    items->tasks = task_recs;
    items->task_count = tasks;
    items->steps = step_recs;
    items->step_count = steps;

    /* 2.7: occurrences by their `occ`, series, then those of the window. */
    for (size_t k = 0; k < tasks; k++) {
        wp_task_rec *t = &task_recs[k];
        if (occ_names_itself(t)) {
            t->occurrence = true;
            t->rule_day = t->occ_day;
        } else {
            t->series = t->repeat.every != WP_REPEAT_NEVER;
        }
    }
    wp_err err = add_window(items, &task_recs, &tasks);
    if (err != WP_ERR_OK)
        return err;
    items->tasks = task_recs;
    items->task_count = tasks;
    for (size_t k = 0; k < tasks; k++)
        resolve_task(items, &task_recs[k]);

    for (size_t k = 0; k < steps; k++) {
        wp_step_rec *step = &step_recs[k];
        step->task_index = wp_items_task(items, step->task, step->task_len);
        wp_task_rec *owner = step->task_index == SIZE_MAX ? NULL : &task_recs[step->task_index];
        /* 2.6: of a visible task, or of a series with a title, not deleted. */
        const bool live =
            owner != NULL &&
            (owner->visible || (owner->series && owner->title_len > 0 && !owner->deleted));
        step->visible = step->title_len > 0 && !step->deleted && live;
        if (step->visible) {
            owner->steps_visible++;
            if (step->done)
                owner->steps_done++;
        }
    }
    for (size_t k = 0; k < tasks; k++) {
        wp_task_rec *t = &task_recs[k];
        if (!t->occurrence || t->series_index == SIZE_MAX)
            continue;
        t->steps_visible = task_recs[t->series_index].steps_visible;
        t->steps_done = 0;
        for (size_t j = 0; j < t->tick_count; j++) {
            size_t si = wp_items_step(items, (const uint8_t *)t->ticks[j].text, 17);
            if (si != SIZE_MAX && step_recs[si].visible &&
                step_recs[si].task_index == t->series_index)
                t->steps_done++;
        }
    }
    return WP_ERR_OK;
}

static wp_err load(wp_items *items, wp_store *store)
{
    if (items->arena == NULL) {
        wp_err err = wp_arena_new(&items->arena);
        if (err != WP_ERR_OK)
            return err;
    }
    if (items->scratch == NULL) {
        wp_err err = wp_arena_new(&items->scratch);
        if (err != WP_ERR_OK)
            return err;
    }
    wp_arena_reset(items->arena);
    make_empty(items);

    collect c = {items->arena, NULL, 0, WP_ERR_OK};
    wp_err err = wp_entries_each(store->cache, collect_each, &c);
    if (err != WP_ERR_OK)
        return err;
    if (c.err != WP_ERR_OK)
        return c.err;

    entry **sorted = wp_arena_alloc(items->arena, c.count * sizeof *sorted);
    if (sorted == NULL)
        return WP_ERR_NO_MEMORY;
    size_t n = 0;
    for (entry *e = c.head; e != NULL; e = e->next)
        sorted[n++] = e;
    if (n > 1)
        qsort(sorted, n, sizeof *sorted, compare_entries);
    return build(items, sorted, n);
}

wp_err wp_items_get(wp_items *items, wp_store *store)
{
    wp_store_token now = wp_store_token_now(store);
    if (items->loaded && wp_store_token_equal(now, items->token))
        return WP_ERR_OK;
    WP_ASSERT(store->cache != NULL);
    wp_err err = load(items, store);
    if (err != WP_ERR_OK) {
        if (items->arena != NULL)
            wp_arena_reset(items->arena);
        make_empty(items);
        return err;
    }
    items->loaded = true;
    items->token = now;
    return WP_ERR_OK;
}

static size_t find(const uint8_t *id, size_t len, size_t count, size_t stride, const char *base)
{
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const wp_id *key = (const wp_id *)(base + mid * stride);
        int c = compare_bytes((const uint8_t *)key->text, 17, id, len);
        if (c == 0)
            return mid;
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return SIZE_MAX;
}

size_t wp_items_step_owner(const wp_items *items, size_t task)
{
    const wp_task_rec *t = &items->tasks[task];
    return t->occurrence && t->series_index != SIZE_MAX ? t->series_index : task;
}

bool wp_items_step_ticked(const wp_items *items, size_t task, size_t step)
{
    const wp_task_rec *t = &items->tasks[task];
    if (!t->occurrence)
        return items->steps[step].done;
    for (size_t j = 0; j < t->tick_count; j++)
        if (memcmp(t->ticks[j].text, items->steps[step].id.text, 17) == 0)
            return true;
    return false;
}

size_t wp_items_task(const wp_items *items, const uint8_t *id, size_t len)
{
    return find(id, len, items->task_count, sizeof(wp_task_rec), (const char *)items->tasks);
}

size_t wp_items_step(const wp_items *items, const uint8_t *id, size_t len)
{
    return find(id, len, items->step_count, sizeof(wp_step_rec), (const char *)items->steps);
}
