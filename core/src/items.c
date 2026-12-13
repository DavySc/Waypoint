#include "items.h"

#include <string.h>

#include "entries.h"
#include "id.h"
#include "key.h"
#include "measured.h"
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
    if (kind != WP_KIND_TASK && kind != WP_KIND_STEP && kind != WP_KIND_SETTINGS &&
        kind != WP_KIND_SEGMENT)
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
    items->tasks = NULL;
    items->task_count = 0;
    items->steps = NULL;
    items->step_count = 0;
    wp_record_budget_init(items->budget);
    items->own_last_end = 0;
    items->loaded = false;
}

void wp_items_init(wp_items *items)
{
    memset(items, 0, sizeof *items);
    make_empty(items);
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

/* Parse one value in `scratch`; *ok is true when it is allowed.  A stored value that is not JSON
   is a cache that was altered outside the core: WP_ERR_CACHE (1.9). */
static wp_err parse_allowed(wp_items *items, wp_kind kind, const entry *e, wp_json_doc *doc,
                            bool *ok)
{
    wp_arena_reset(items->scratch);
    bool valid;
    wp_err err = wp_json_parse(e->value, e->value_len, items->scratch, &valid, doc);
    if (err != WP_ERR_OK)
        return err;
    if (!valid)
        return WP_ERR_CACHE;
    *ok = wp_values_allowed(kind, e->field, e->field_len, doc, 0);
    return WP_ERR_OK;
}

static wp_err fill_task(wp_items *items, entry *const *group, size_t n, wp_task_rec *task)
{
    char id[18];
    memcpy(id, group[0]->item, 17);
    id[17] = '\0';
    wp_record_task_init(task, id);
    for (size_t k = 0; k < n; k++) {
        wp_json_doc doc;
        bool ok;
        wp_err err = parse_allowed(items, WP_KIND_TASK, group[k], &doc, &ok);
        if (err == WP_ERR_OK && ok)
            err = wp_record_task_set(task, group[k]->field, group[k]->field_len, &doc, 0,
                                     items->arena);
        if (err != WP_ERR_OK)
            return err;
    }
    task->visible = task->title_len > 0 && !task->deleted;
    return WP_ERR_OK;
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

/* 2.3: the segment's effective `seg`; *present false when it is null or not allowed. */
static wp_err fill_seg(wp_items *items, entry *const *group, size_t n, wp_seg_rec *seg,
                       bool *present)
{
    *present = false;
    for (size_t k = 0; k < n; k++) {
        wp_json_doc doc;
        bool ok;
        wp_err err = parse_allowed(items, WP_KIND_SEGMENT, group[k], &doc, &ok);
        if (err == WP_ERR_OK && ok && group[k]->field_len == 3 &&
            memcmp(group[k]->field, "seg", 3) == 0)
            err = wp_record_seg_set(seg, present, &doc, 0, items->arena);
        if (err != WP_ERR_OK)
            return err;
    }
    return WP_ERR_OK;
}

static int compare_segs(const void *pa, const void *pb)
{
    const wp_seg_rec *a = pa, *b = pb;
    return compare_bytes(a->task, a->task_len, b->task, b->task_len);
}

/* 6.4: each task's measured minutes, from the segments sorted by task. */
static wp_err measure(wp_items *items, wp_task_rec *tasks, const wp_seg_rec *segs, size_t n)
{
    wp_interval *iv = wp_arena_alloc(items->arena, n * sizeof *iv);
    if (n > 0 && iv == NULL)
        return WP_ERR_NO_MEMORY;
    for (size_t i = 0, j; i < n; i = j) {
        j = i + 1;
        while (j < n && compare_segs(&segs[i], &segs[j]) == 0)
            j++;
        size_t t = wp_items_task(items, segs[i].task, segs[i].task_len);
        if (t == SIZE_MAX)
            continue;
        for (size_t k = i; k < j; k++)
            iv[k - i] = (wp_interval){segs[k].start, segs[k].end};
        tasks[t].measured = wp_measured_minutes(iv, j - i);
    }
    return WP_ERR_OK;
}

/* 8.1: each task's key, in the arena. */
static wp_err keys(wp_items *items, wp_task_rec *tasks, size_t n)
{
    wp_buf b;
    wp_buf_init(&b);
    wp_err err = WP_ERR_OK;
    for (size_t t = 0; err == WP_ERR_OK && t < n; t++) {
        wp_buf_clear(&b);
        err = wp_key(&b, tasks[t].title, tasks[t].title_len);
        if (err == WP_ERR_OK && b.len > 0) {
            uint8_t *p = wp_arena_alloc(items->arena, b.len);
            if (p == NULL)
                err = WP_ERR_NO_MEMORY;
            else {
                memcpy(p, b.data, b.len);
                tasks[t].key = p;
                tasks[t].key_len = b.len;
            }
        }
    }
    wp_buf_free(&b);
    return err;
}

/* The steps' owners and visibility (2.6), and the owners' step counts. */
static void link_steps(wp_items *items, wp_task_rec *task_recs, wp_step_rec *step_recs,
                       size_t steps)
{
    for (size_t k = 0; k < steps; k++) {
        wp_step_rec *step = &step_recs[k];
        step->task_index = wp_items_task(items, step->task, step->task_len);
        wp_task_rec *owner = step->task_index == SIZE_MAX ? NULL : &task_recs[step->task_index];
        step->visible = step->title_len > 0 && !step->deleted && owner != NULL && owner->visible;
        if (step->visible) {
            owner->steps_visible++;
            if (step->done)
                owner->steps_done++;
        }
    }
}

/* Build the records from the sorted entries (requirements 2 to 5). */
static wp_err build(wp_items *items, const char *install_id, entry *const *sorted, size_t count)
{
    size_t tasks = 0, steps = 0, segs = 0;
    for (size_t i = 0; i < count; i = group_end(sorted, count, i)) {
        wp_kind kind = wp_id_kind(sorted[i]->item, sorted[i]->item_len);
        tasks += kind == WP_KIND_TASK;
        steps += kind == WP_KIND_STEP;
        segs += kind == WP_KIND_SEGMENT;
    }
    wp_task_rec *task_recs = wp_arena_alloc(items->arena, tasks * sizeof *task_recs);
    wp_step_rec *step_recs = wp_arena_alloc(items->arena, steps * sizeof *step_recs);
    wp_seg_rec *seg_recs = wp_arena_alloc(items->arena, segs * sizeof *seg_recs);
    if (task_recs == NULL || step_recs == NULL || seg_recs == NULL)
        return WP_ERR_NO_MEMORY;

    size_t t = 0, s = 0, g = 0;
    for (size_t i = 0, j; i < count; i = j) {
        j = group_end(sorted, count, i);
        wp_kind kind = wp_id_kind(sorted[i]->item, sorted[i]->item_len);
        wp_err err = WP_ERR_OK;
        bool present = false;
        if (kind == WP_KIND_TASK)
            err = fill_task(items, sorted + i, j - i, &task_recs[t++]);
        else if (kind == WP_KIND_STEP)
            err = fill_step(items, sorted + i, j - i, &step_recs[s++]);
        else if (kind == WP_KIND_SEGMENT)
            err = fill_seg(items, sorted + i, j - i, &seg_recs[g], &present);
        else
            err = fill_budget(items, sorted + i, j - i);
        if (err != WP_ERR_OK)
            return err;
        g += present;
    }
    items->tasks = task_recs;
    items->task_count = tasks;
    items->steps = step_recs;
    items->step_count = steps;
    link_steps(items, task_recs, step_recs, steps);
    for (size_t k = 0; k < g; k++) /* E of 6.1; the `by` of a segment is 16 characters (2.3) */
        if (memcmp(seg_recs[k].by, install_id, 16) == 0 && seg_recs[k].end > items->own_last_end)
            items->own_last_end = seg_recs[k].end;
    if (g > 1)
        qsort(seg_recs, g, sizeof *seg_recs, compare_segs);
    wp_err err = measure(items, task_recs, seg_recs, g);
    return err == WP_ERR_OK ? keys(items, task_recs, tasks) : err;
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
    return build(items, store->install_id, sorted, n);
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

size_t wp_items_task(const wp_items *items, const uint8_t *id, size_t len)
{
    return find(id, len, items->task_count, sizeof(wp_task_rec), (const char *)items->tasks);
}

size_t wp_items_step(const wp_items *items, const uint8_t *id, size_t len)
{
    return find(id, len, items->step_count, sizeof(wp_step_rec), (const char *)items->steps);
}
