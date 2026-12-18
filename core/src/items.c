#include "items.h"

#include <string.h>

#include "entries.h"
#include "id.h"
#include "key.h"
#include "measured.h"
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
    entry **tail; /* where the next entry goes: rows are kept in the order read */
    size_t count;
    wp_err err; /* the first error; later entries are skipped */
} collect;

/* Copies `len` bytes to `to` and gives the byte after them. */
static uint8_t *put_bytes(uint8_t *to, const uint8_t *src, size_t len)
{
    if (len > 0)
        memcpy(to, src, len);
    return to + len;
}

/* The kinds whose records items.c keeps (section 2): tasks, steps, segments, the settings. */
static bool kept_kind(const uint8_t *item, size_t item_len)
{
    wp_kind kind = wp_id_kind(item, item_len);
    return kind == WP_KIND_TASK || kind == WP_KIND_STEP || kind == WP_KIND_SETTINGS ||
           kind == WP_KIND_SEGMENT;
}

/* Keep one entry.  `item` is copied unless `shared` (then it is already in the arena). */
static void collect_add(collect *c, const uint8_t *item, size_t item_len, bool shared,
                        const uint8_t *field, size_t field_len, const uint8_t *value,
                        size_t value_len)
{
    /* One allocation: the entry, then the bytes of its item (unless shared), field and value. */
    const size_t own = shared ? 0 : item_len;
    entry *e = wp_arena_alloc(c->arena, sizeof *e + own + field_len + value_len);
    if (e == NULL) {
        c->err = WP_ERR_NO_MEMORY;
        return;
    }
    uint8_t *bytes = (uint8_t *)(e + 1);
    e->item = shared ? item : bytes;
    bytes = put_bytes(bytes, item, own);
    e->field = bytes;
    bytes = put_bytes(bytes, field, field_len);
    e->value = bytes;
    put_bytes(bytes, value, value_len);
    e->item_len = item_len;
    e->field_len = field_len;
    e->value_len = value_len;
    e->next = NULL;
    *c->tail = e;
    c->tail = &e->next;
    c->count++;
}

static void collect_each(void *arg, const uint8_t *item, size_t item_len, const uint8_t *field,
                         size_t field_len, const wp_stamp *stamp, const uint8_t *value,
                         size_t value_len)
{
    (void)stamp;
    collect *c = arg;
    /* After an allocation failed c->err stays WP_ERR_NO_MEMORY, whatever comes after. */
    if (kept_kind(item, item_len))
        collect_add(c, item, item_len, false, field, field_len, value, value_len);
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

static size_t find(const uint8_t *id, size_t len, size_t count, size_t stride, const char *base);

/* A segment kept for the measured minutes (6.4), by segment id. */
typedef struct seg_entry {
    char id[18];
    wp_seg_rec seg;
} seg_entry;

static void make_empty(wp_items *items)
{
    /* The window stays: it is the caller's choice, not the cache's. */
    items->tasks = NULL;
    items->task_count = 0;
    items->steps = NULL;
    items->step_count = 0;
    wp_buf_clear(&items->task_buf);
    wp_buf_clear(&items->step_buf);
    wp_buf_clear(&items->seg_buf);
    wp_buf_clear(&items->sample_buf);
    wp_buf_clear(&items->by_key);
    wp_record_budget_init(items->budget);
    items->own_last_end = 0;
    items->raw_count = 0;
    items->series_count = 0;
    items->loaded = false;
}

void wp_items_init(wp_items *items)
{
    memset(items, 0, sizeof *items);
    wp_buf_init(&items->task_buf);
    wp_buf_init(&items->step_buf);
    wp_buf_init(&items->seg_buf);
    wp_buf_init(&items->sample_buf);
    wp_buf_init(&items->by_key);
    wp_buf_init(&items->spare);
    wp_json_work_init(&items->json);
    make_empty(items);
}

void wp_items_window(wp_items *items, const wp_items_range *ranges, size_t n)
{
    WP_ASSERT(n <= WP_ITEMS_RANGES);
    bool same = n == items->window_count;
    for (size_t k = 0; same && k < n; k++)
        same = ranges[k].days == items->window[k].days &&
               wp_day_compare(ranges[k].first, items->window[k].first) == 0;
    if (same)
        return;
    for (size_t k = 0; k < n; k++)
        items->window[k] = ranges[k];
    items->window_count = n;
    items->window_changed = true;
}

/* The day at `d` of range `r` of the window is in no earlier range: each
   day of the window is gone through once. */
static bool window_first_time(const wp_items *items, size_t r, wp_date day)
{
    for (size_t k = 0; k < r; k++) {
        wp_date at = items->window[k].first;
        for (size_t d = 0; d < items->window[k].days; d++) {
            if (d > 0 && !wp_day_next(at, &at))
                break;
            if (wp_day_compare(at, day) == 0)
                return false;
        }
    }
    return true;
}

void wp_items_free(wp_items *items)
{
    wp_arena_free(items->arena);
    wp_arena_free(items->scratch);
    wp_arena_free(items->rows);
    items->arena = NULL;
    items->scratch = NULL;
    items->rows = NULL;
    wp_buf_free(&items->task_buf);
    wp_buf_free(&items->step_buf);
    wp_buf_free(&items->seg_buf);
    wp_buf_free(&items->sample_buf);
    wp_buf_free(&items->by_key);
    wp_buf_free(&items->spare);
    wp_json_work_free(&items->json);
    make_empty(items);
}

/* The arrays' views of their buffers. */
static void publish(wp_items *items)
{
    items->tasks = (const wp_task_rec *)(const void *)items->task_buf.data;
    items->task_count = items->task_buf.len / sizeof(wp_task_rec);
    items->steps = (const wp_step_rec *)(const void *)items->step_buf.data;
    items->step_count = items->step_buf.len / sizeof(wp_step_rec);
}

static wp_task_rec *task_array(wp_items *items)
{
    return (wp_task_rec *)(void *)items->task_buf.data;
}

static wp_step_rec *step_array(wp_items *items)
{
    return (wp_step_rec *)(void *)items->step_buf.data;
}

static seg_entry *seg_array(wp_items *items, size_t *n)
{
    *n = items->seg_buf.len / sizeof(seg_entry);
    return (seg_entry *)(void *)items->seg_buf.data;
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
    wp_err err =
        wp_json_parse_with(e->value, e->value_len, items->scratch, &items->json, &valid, doc);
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
    task->own.title = task->title;
    task->own.title_len = task->title_len;
    task->own.created = task->created;
    task->own.icon = task->icon;
    task->own.prio = task->prio;
    task->own.len = task->len;
    task->own.kept = task->kept;
    task->own.place = task->place;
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

/* ---- Occurrences (2.7) ---------------------------------------------------

   task_buf holds the records of the cache's items first, sorted by id
   (`raw_count` of them: what load and reread keep, each with its own
   values), then the occurrences of the window's rule days that have no
   entry (the tail, `unwritten`), sorted by id.  Everything an occurrence
   has from its series, which record is a series, and the tail are worked
   out here from the records alone, at each load, patch and change of the
   window, so the indexes of the cache's records hold while none is
   added. */

/* A record of the cache as its own entries make it: no occurrence but by
   its `occ`, a series when it repeats and is on a day. */
static void own_task(wp_task_rec *t)
{
    t->title = t->own.title;
    t->title_len = t->own.title_len;
    t->created = t->own.created;
    t->icon = t->own.icon;
    t->prio = t->own.prio;
    t->len = t->own.len;
    t->kept = t->own.kept;
    t->place = t->own.place;
    t->occurrence = occ_names_itself(t);
    t->rule_day = t->occ_day;
    t->series = !t->occurrence && t->repeat.every != WP_REPEAT_NEVER && t->place.on_day;
    t->series_index = SIZE_MAX;
    t->repeat_shown = WP_REPEAT_NEVER;
}

/* 2.7: the occurrence of the series at `i` on `day`, when `day` is one of
   its rule days: the record of the cache with its id becomes that
   occurrence unless it is one by its `occ`; with no such record one is
   added to the tail. */
static wp_err add_occurrence(wp_items *items, size_t i, wp_date day)
{
    const wp_task_rec *s = &task_array(items)[i];
    if (!wp_repeat_rule_day(&s->repeat, s->place.day, day))
        return WP_ERR_OK;
    wp_id id;
    wp_repeat_occ_id(&s->id, day, &id);
    size_t k = find((const uint8_t *)id.text, 17, items->raw_count, sizeof(wp_task_rec),
                    (const char *)items->task_buf.data);
    if (k != SIZE_MAX) {
        wp_task_rec *rec = &task_array(items)[k];
        if (!rec->occurrence) {
            /* The id is occ(S, day): that occurrence, whatever its `occ`. */
            rec->occurrence = true;
            rec->series_index = i;
            rec->rule_day = day;
        }
        return WP_ERR_OK;
    }
    wp_task_rec made;
    wp_record_task_init(&made, id.text);
    made.unwritten = true;
    made.occurrence = true;
    made.occ_task = s->id;
    made.series_index = i;
    made.rule_day = day;
    return wp_buf_append(&items->task_buf, &made, sizeof made);
}

/* The tail: the occurrences of the window's rule days that have no entry. */
static wp_err add_window(wp_items *items)
{
    /* The series, once: their indexes in items->rows. */
    const size_t n = items->raw_count;
    size_t count = 0;
    for (size_t i = 0; i < n; i++)
        if (items->tasks[i].series)
            count++;
    items->series_count = count;
    if (count == 0)
        return WP_ERR_OK;
    wp_arena_reset(items->rows);
    size_t *series = wp_arena_alloc(items->rows, count * sizeof *series);
    if (series == NULL)
        return WP_ERR_NO_MEMORY;
    count = 0;
    for (size_t i = 0; i < n; i++)
        if (items->tasks[i].series)
            series[count++] = i;
    for (size_t r = 0; r < items->window_count; r++) {
        wp_date day = items->window[r].first;
        for (size_t d = 0; d < items->window[r].days; d++) {
            if (d > 0 && !wp_day_next(day, &day))
                break;
            if (!window_first_time(items, r, day))
                continue;
            for (size_t k = 0; k < count; k++) {
                wp_err err = add_occurrence(items, series[k], day);
                if (err != WP_ERR_OK)
                    return err;
            }
        }
    }
    const size_t all = items->task_buf.len / sizeof(wp_task_rec);
    if (all > n + 1)
        qsort(task_array(items) + n, all - n, sizeof(wp_task_rec), compare_tasks);
    return WP_ERR_OK;
}

/* Note in `changed` (when not NULL) a record of the cache whose key (8.1)
   is no longer `key`: its place in the order by key is found again. */
static wp_err rekey(wp_task_rec *t, const uint8_t *key, size_t key_len, wp_buf *changed)
{
    wp_err err = WP_ERR_OK;
    if (changed != NULL && !t->unwritten && compare_bytes(t->key, t->key_len, key, key_len) != 0)
        err = wp_buf_append(changed, t->id.text, 17);
    t->key = key;
    t->key_len = key_len;
    return err;
}

/* 2.7: an occurrence's fields from its series, its derived place, and
   whether it is visible; a series is not visible (2.6). */
static wp_err resolve_task(wp_items *items, wp_task_rec *t, wp_buf *changed)
{
    if (!t->occurrence) {
        t->visible = t->title_len > 0 && !t->deleted && !t->series;
        return rekey(t, t->own.key, t->own.key_len, changed);
    }
    if (t->series_index == SIZE_MAX) /* by its `occ`; of the window: known */
        t->series_index = find((const uint8_t *)t->occ_task.text, 17, items->raw_count,
                               sizeof(wp_task_rec), (const char *)items->task_buf.data);
    const wp_task_rec *s = t->series_index == SIZE_MAX ? NULL : &items->tasks[t->series_index];
    if (s == NULL || !s->series) {
        t->series_index = SIZE_MAX;
        t->visible = false;
        return rekey(t, t->own.key, t->own.key_len, changed);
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
    }
    const bool rule_day = wp_repeat_rule_day(&s->repeat, s->place.day, t->rule_day);
    t->visible = s->title_len > 0 && !s->deleted && rule_day && !t->deleted;
    t->repeat_shown = s->repeat.has_until && wp_day_compare(s->repeat.until, t->rule_day) <= 0
                          ? WP_REPEAT_NEVER
                          : s->repeat.every;
    return rekey(t, s->own.key, s->own.key_len, changed);
}

/* 2.7 over every record: which are occurrences and series, the tail of
   the window, and each occurrence's fields from its series.  Needs the own
   key of every record of the cache (keys).  The ids of the cache's records
   whose key changed by it are added to `changed` (NULL: not wanted). */
static wp_err occurrences(wp_items *items, wp_buf *changed)
{
    items->task_buf.len = items->raw_count * sizeof(wp_task_rec); /* the old tail goes */
    publish(items);
    wp_task_rec *recs = task_array(items);
    for (size_t k = 0; k < items->raw_count; k++)
        own_task(&recs[k]);
    wp_err err = add_window(items);
    publish(items);
    recs = task_array(items);
    for (size_t k = 0; err == WP_ERR_OK && k < items->task_count; k++)
        err = resolve_task(items, &recs[k], changed);
    return err;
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
    const wp_seg_rec *a = *(const wp_seg_rec *const *)pa, *b = *(const wp_seg_rec *const *)pb;
    return compare_bytes(a->task, a->task_len, b->task, b->task_len);
}

/* The index in `list` (task indexes, by id ascending, `k` of them) of the task with id `id`
   (17 bytes), or SIZE_MAX. */
static size_t find_in(const wp_task_rec *tasks, const size_t *list, size_t k, const uint8_t *id)
{
    size_t lo = 0, hi = k;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = memcmp(tasks[list[mid]].id.text, id, 17);
        if (c == 0)
            return mid;
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return SIZE_MAX;
}

/* 6.4: the measured minutes of the tasks from index `lo` to before `hi`
   (one run of items->tasks, so by id) that are marked in `want` (all of
   them when `want` is NULL), from every kept segment.  The others keep
   theirs. */
static wp_err measure(wp_items *items, const bool *want, size_t lo, size_t hi)
{
    if (lo == hi)
        return WP_ERR_OK;
    size_t n;
    seg_entry *segs = seg_array(items, &n);
    wp_task_rec *tasks = task_array(items);
    wp_arena_reset(items->rows);
    const wp_seg_rec **by_task = wp_arena_alloc(items->rows, n * sizeof *by_task);
    wp_interval *iv = wp_arena_alloc(items->rows, n * sizeof *iv);
    size_t *wanted = wp_arena_alloc(items->rows, (hi - lo) * sizeof *wanted);
    if (by_task == NULL || iv == NULL || wanted == NULL)
        return WP_ERR_NO_MEMORY;
    size_t k_wanted = 0;
    for (size_t t = lo; t < hi; t++) {
        if (want == NULL || want[t]) {
            tasks[t].measured = 0;
            tasks[t].timed = false;
            wanted[k_wanted++] = t;
        }
    }
    size_t m = 0;
    for (size_t k = 0; k < n; k++) {
        /* Only a 17-byte `task` can be a task id (2.4).  The tasks wanted are by id, as the run is. */
        if (segs[k].seg.task_len == 17 &&
            find_in(tasks, wanted, k_wanted, segs[k].seg.task) != SIZE_MAX)
            by_task[m++] = &segs[k].seg;
    }
    if (m > 1)
        qsort(by_task, m, sizeof *by_task, compare_segs);
    for (size_t i = 0, j; i < m; i = j) {
        j = i + 1;
        while (j < m && compare_segs(&by_task[i], &by_task[j]) == 0)
            j++;
        for (size_t k = i; k < j; k++)
            iv[k - i] = (wp_interval){by_task[k]->start, by_task[k]->end};
        wp_task_rec *t = &tasks[wp_items_task(items, by_task[i]->task, by_task[i]->task_len)];
        t->measured = wp_measured_minutes(iv, j - i);
        t->timed = true;
    }
    return WP_ERR_OK;
}

/* 8.1: the key of the task's own title, in the arena. */
static wp_err task_key(wp_items *items, wp_task_rec *task, wp_buf *b)
{
    wp_buf_clear(b);
    wp_err err = wp_key(b, task->own.title, task->own.title_len);
    if (err == WP_ERR_OK && b->len > 0) {
        uint8_t *p = wp_arena_alloc(items->arena, b->len);
        if (p == NULL)
            return WP_ERR_NO_MEMORY;
        memcpy(p, b->data, b->len);
        task->own.key = p;
        task->own.key_len = b->len;
    }
    return err;
}

/* 8.1: the own keys of the cache's records marked in `want` (all of them
   when NULL); `occurrences` then gives each task its key. */
static wp_err keys(wp_items *items, const bool *want)
{
    wp_buf b;
    wp_buf_init(&b);
    wp_err err = WP_ERR_OK;
    wp_task_rec *tasks = task_array(items);
    for (size_t t = 0; err == WP_ERR_OK && t < items->raw_count; t++)
        if (want == NULL || want[t])
            err = task_key(items, &tasks[t], &b);
    wp_buf_free(&b);
    return err;
}

/* The steps' owners and visibility (2.6), and the owners' step counts,
   for every step.  The owner is looked up for every step when `all`, else
   only for the steps that have none (made or reread since, or ownerless)
   or whose owner was in the tail (2.7): the others keep theirs, which
   holds while no record of the cache was added. */
static void link_steps(wp_items *items, bool all)
{
    wp_task_rec *task_recs = task_array(items);
    wp_step_rec *step_recs = step_array(items);
    for (size_t t = 0; t < items->task_count; t++) {
        task_recs[t].steps_visible = 0;
        task_recs[t].steps_done = 0;
    }
    for (size_t k = 0; k < items->step_count; k++) {
        wp_step_rec *step = &step_recs[k];
        if (all || step->task_index >= items->raw_count) /* SIZE_MAX too */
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
    for (size_t k = 0; k < items->task_count; k++) {
        wp_task_rec *rec = &task_recs[k];
        if (!rec->occurrence || rec->series_index == SIZE_MAX)
            continue;
        rec->steps_visible = task_recs[rec->series_index].steps_visible;
        rec->steps_done = 0;
        for (size_t j = 0; j < rec->tick_count; j++) {
            size_t si = wp_items_step(items, (const uint8_t *)rec->ticks[j].text, 17);
            if (si != SIZE_MAX && step_recs[si].visible &&
                step_recs[si].task_index == rec->series_index)
                rec->steps_done++;
        }
    }
}

/* A task in a sort: its record and index. */
typedef struct task_ref {
    const wp_task_rec *task;
    size_t index;
} task_ref;

static int compare_keys(const wp_task_rec *a, const wp_task_rec *b)
{
    return compare_bytes(a->key, a->key_len, b->key, b->key_len);
}

/* The order of by_key: key, then id. */
static int compare_key_id(const wp_task_rec *a, const wp_task_rec *b)
{
    int c = compare_keys(a, b);
    return c != 0 ? c : strcmp(a->id.text, b->id.text);
}

static int compare_key_refs(const void *pa, const void *pb)
{
    return compare_key_id(((const task_ref *)pa)->task, ((const task_ref *)pb)->task);
}

/* The order of 8.2: `done` descending, then id. */
static int compare_samples(const void *pa, const void *pb)
{
    const wp_task_rec *a = ((const task_ref *)pa)->task, *b = ((const task_ref *)pb)->task;
    if (a->done_at != b->done_at)
        return a->done_at > b->done_at ? -1 : 1;
    return strcmp(a->id.text, b->id.text);
}

/* The tasks marked in `want` (every task when NULL), sorted by key then id, in items->rows. */
static wp_err sorted_refs(wp_items *items, const bool *want, task_ref **out, size_t *count)
{
    const wp_task_rec *tasks = items->tasks;
    wp_arena_reset(items->rows);
    task_ref *refs = wp_arena_alloc(items->rows, items->task_count * sizeof *refs);
    if (refs == NULL)
        return WP_ERR_NO_MEMORY;
    size_t m = 0;
    for (size_t t = 0; t < items->task_count; t++)
        if (want == NULL || want[t])
            refs[m++] = (task_ref){&tasks[t], t};
    if (m > 1)
        qsort(refs, m, sizeof *refs, compare_key_refs);
    *out = refs;
    *count = m;
    return WP_ERR_OK;
}

/* by_key and every key_rank, sorting every task. */
static wp_err order_all(wp_items *items)
{
    task_ref *refs;
    size_t m;
    wp_err err = sorted_refs(items, NULL, &refs, &m);
    wp_buf_clear(&items->by_key);
    if (err == WP_ERR_OK)
        err = wp_buf_reserve(&items->by_key, m * sizeof(size_t));
    if (err != WP_ERR_OK)
        return err;
    size_t *order = (size_t *)(void *)items->by_key.data;
    wp_task_rec *tasks = task_array(items);
    for (size_t k = 0; k < m; k++) {
        order[k] = refs[k].index;
        tasks[refs[k].index].key_rank = k;
    }
    items->by_key.len = m * sizeof(size_t);
    return WP_ERR_OK;
}

/* by_key and every key_rank after a patch: the tasks marked in `want` (those reread, the
   ones added, those whose key changed with their series, and the whole tail) leave the old
   order and go back in at their place, the others keep theirs.  The old order's indexes from
   `old_raw` on were the old tail: they go.  `added` marks the cache's records that were not
   there before; when there are any, the old order's indexes are moved up past them first. */
static wp_err order_patch(wp_items *items, const bool *want, const bool *added, bool any_added,
                          size_t old_raw)
{
    const size_t n = items->task_count;
    size_t old_count = items->by_key.len / sizeof(size_t);
    size_t *old = (size_t *)(void *)items->by_key.data;
    size_t kept = 0;
    for (size_t k = 0; k < old_count; k++)
        if (old[k] < old_raw)
            old[kept++] = old[k];
    old_count = kept;
    if (any_added) {
        /* Old index o became the o-th task that was not added. */
        wp_buf_clear(&items->spare);
        wp_err err = wp_buf_reserve(&items->spare, n * sizeof(size_t));
        if (err != WP_ERR_OK)
            return err;
        size_t *map = (size_t *)(void *)items->spare.data;
        size_t o = 0;
        for (size_t t = 0; t < items->raw_count; t++)
            if (!added[t])
                map[o++] = t;
        for (size_t k = 0; k < old_count; k++)
            old[k] = map[old[k]];
    }
    task_ref *moved;
    size_t m;
    wp_err err = sorted_refs(items, want, &moved, &m);
    wp_buf_clear(&items->spare);
    if (err == WP_ERR_OK)
        err = wp_buf_reserve(&items->spare, n * sizeof(size_t));
    if (err != WP_ERR_OK)
        return err;
    /* Merge the old order, less the moved tasks, with the moved ones. */
    const wp_task_rec *tasks = items->tasks;
    size_t *next = (size_t *)(void *)items->spare.data;
    size_t out = 0, j = 0;
    for (size_t k = 0; k < old_count; k++) {
        if (want[old[k]])
            continue;
        while (j < m && compare_key_id(moved[j].task, &tasks[old[k]]) < 0)
            next[out++] = moved[j++].index;
        next[out++] = old[k];
    }
    while (j < m)
        next[out++] = moved[j++].index;
    WP_ASSERT(out == n);
    items->spare.len = n * sizeof(size_t);
    wp_buf swap = items->by_key;
    items->by_key = items->spare;
    items->spare = swap;
    wp_task_rec *recs = task_array(items);
    for (size_t k = 0; k < n; k++)
        recs[next[k]].key_rank = k;
    return WP_ERR_OK;
}

/* Every task's `samples` (record.h), from by_key: for each run of one key, the tasks of it that
   count as samples (8.2: visible, done, measured >= 1) in the order of 8.2; each task points at
   the run of its key.  Needs the keys, the measured minutes and by_key. */
static wp_err sample_lists(wp_items *items)
{
    static const size_t none[1] = {0};
    wp_task_rec *tasks = task_array(items);
    const size_t n = items->task_count;
    const size_t *order = (const size_t *)(const void *)items->by_key.data;
    wp_arena_reset(items->rows);
    task_ref *run = wp_arena_alloc(items->rows, n * sizeof *run);
    size_t *start = wp_arena_alloc(items->rows, n * sizeof *start);
    wp_buf_clear(&items->sample_buf);
    wp_err err = run == NULL || start == NULL
                     ? WP_ERR_NO_MEMORY
                     : wp_buf_reserve(&items->sample_buf, n * sizeof(size_t));
    if (err != WP_ERR_OK)
        return err;
    size_t *list = (size_t *)(void *)items->sample_buf.data;
    size_t m = 0;
    for (size_t i = 0, j; i < n; i = j) {
        /* The run [i, j) of one key; its samples go to list[m...]. */
        size_t r = 0;
        for (j = i; j < n && compare_keys(&tasks[order[j]], &tasks[order[i]]) == 0; j++) {
            const wp_task_rec *t = &tasks[order[j]];
            if (t->visible && t->done && t->measured >= 1)
                run[r++] = (task_ref){t, order[j]};
        }
        if (r > 1)
            qsort(run, r, sizeof *run, compare_samples);
        for (size_t k = 0; k < r; k++)
            list[m + k] = run[k].index;
        for (size_t k = i; k < j; k++) {
            start[order[k]] = m;
            tasks[order[k]].sample_count = r;
        }
        m += r;
    }
    items->sample_buf.len = m * sizeof(size_t);
    for (size_t t = 0; t < n; t++)
        tasks[t].samples = tasks[t].sample_count > 0 ? list + start[t] : none;
    return WP_ERR_OK;
}

/* The record of one item from its entries `group` (n > 0, all of one item), added to the
   arrays: a task, a step, a segment whose `seg` is not null, or the budget.  The groups come in
   the order of the item ids. */
static wp_err add_group(wp_items *items, entry *const *group, size_t n)
{
    wp_kind kind = wp_id_kind(group[0]->item, group[0]->item_len);
    if (kind == WP_KIND_TASK) {
        wp_task_rec task;
        wp_err err = fill_task(items, group, n, &task);
        return err == WP_ERR_OK ? wp_buf_append(&items->task_buf, &task, sizeof task) : err;
    }
    if (kind == WP_KIND_STEP) {
        wp_step_rec step;
        wp_err err = fill_step(items, group, n, &step);
        return err == WP_ERR_OK ? wp_buf_append(&items->step_buf, &step, sizeof step) : err;
    }
    if (kind == WP_KIND_SEGMENT) {
        seg_entry seg;
        memcpy(seg.id, group[0]->item, 17);
        seg.id[17] = '\0';
        bool present = false;
        wp_err err = fill_seg(items, group, n, &seg.seg, &present);
        return err == WP_ERR_OK && present ? wp_buf_append(&items->seg_buf, &seg, sizeof seg) : err;
    }
    return fill_budget(items, group, n);
}

/* E of 6.1: whether `seg` counts for E: the store's own (its `by` is the install id; an
   allowed `by` is 16 characters, 2.3) and not typed (6.6). */
static bool own_seg(const wp_seg_rec *seg, const char *install_id)
{
    return !seg->typed && memcmp(seg->by, install_id, 16) == 0;
}

/* E of 6.1 from every kept segment. */
static void own_last_end(wp_items *items, const char *install_id)
{
    size_t n;
    const seg_entry *segs = seg_array(items, &n);
    items->own_last_end = 0;
    for (size_t k = 0; k < n; k++)
        if (own_seg(&segs[k].seg, install_id) && segs[k].seg.end > items->own_last_end)
            items->own_last_end = segs[k].seg.end;
}

/* The derived values once every record is in (requirements 2 to 5). */
static wp_err finish(wp_items *items, const char *install_id)
{
    items->raw_count = items->task_buf.len / sizeof(wp_task_rec);
    publish(items);
    own_last_end(items, install_id);
    wp_err err = keys(items, NULL);
    if (err == WP_ERR_OK)
        err = occurrences(items, NULL);
    if (err != WP_ERR_OK)
        return err;
    link_steps(items, true);
    err = measure(items, NULL, 0, items->raw_count);
    if (err == WP_ERR_OK)
        err = measure(items, NULL, items->raw_count, items->task_count);
    if (err == WP_ERR_OK)
        err = order_all(items);
    return err == WP_ERR_OK ? sample_lists(items) : err;
}

/* Reading the entries as they come, one item at a time (docs/PERF.md): SQLite gives the rows in
   the order of the key (item, field), which for the BLOBs the core writes is the order of the
   item's bytes.  Only an item that comes before the one before it (a cache with other types in
   it) stops this: `in_order` false, and load() reads it all and sorts. */
typedef struct stream {
    wp_items *items;
    collect rows; /* the current item's entries, in items->rows */
    bool in_order;
    wp_err err;
} stream;

/* The current item's record from its entries. */
static wp_err stream_flush(stream *st)
{
    if (st->rows.count == 0)
        return WP_ERR_OK;
    entry **group = wp_arena_alloc(st->items->rows, st->rows.count * sizeof *group);
    if (group == NULL)
        return WP_ERR_NO_MEMORY;
    size_t k = 0;
    for (entry *e = st->rows.head; e != NULL; e = e->next)
        group[k++] = e;
    return add_group(st->items, group, k);
}

static void stream_each(void *arg, const uint8_t *item, size_t item_len, const uint8_t *field,
                        size_t field_len, const wp_stamp *stamp, const uint8_t *value,
                        size_t value_len)
{
    (void)stamp;
    stream *st = arg;
    if (st->err != WP_ERR_OK || !st->in_order)
        return;
    const entry *cur = st->rows.head;
    int c = cur == NULL ? 1 : compare_bytes(item, item_len, cur->item, cur->item_len);
    if (c == 0) {
        /* Another field of the current item: its id is kept already. */
        collect_add(&st->rows, cur->item, item_len, true, field, field_len, value, value_len);
        st->err = st->rows.err;
        return;
    }
    if (!kept_kind(item, item_len))
        return;
    if (c < 0) {
        st->in_order = false;
        return;
    }
    /* A new item: the one before is complete. */
    st->err = stream_flush(st);
    wp_arena_reset(st->items->rows);
    st->rows = (collect){st->items->rows, NULL, NULL, 0, WP_ERR_OK};
    st->rows.tail = &st->rows.head;
    if (st->err == WP_ERR_OK)
        collect_add(&st->rows, item, item_len, false, field, field_len, value, value_len);
    if (st->err == WP_ERR_OK)
        st->err = st->rows.err;
}

static wp_err load(wp_items *items, wp_store *store)
{
    wp_arena **arenas[3] = {&items->arena, &items->scratch, &items->rows};
    for (size_t k = 0; k < 3; k++) {
        if (*arenas[k] == NULL) {
            wp_err err = wp_arena_new(arenas[k]);
            if (err != WP_ERR_OK)
                return err;
        }
    }
    wp_arena_reset(items->arena);
    make_empty(items);
    items->reread = 0;

    wp_arena_reset(items->rows);
    stream st = {items, {items->rows, NULL, NULL, 0, WP_ERR_OK}, true, WP_ERR_OK};
    st.rows.tail = &st.rows.head;
    wp_err err = wp_entries_each(store->cache, stream_each, &st);
    if (err == WP_ERR_OK)
        err = st.err;
    if (err == WP_ERR_OK && st.in_order)
        err = stream_flush(&st);
    if (err != WP_ERR_OK)
        return err;
    if (st.in_order)
        return finish(items, store->install_id);

    /* Out of order: every entry, sorted by item. */
    wp_arena_reset(items->arena);
    make_empty(items);
    collect c = {items->arena, NULL, NULL, 0, WP_ERR_OK};
    c.tail = &c.head;
    err = wp_entries_each(store->cache, collect_each, &c);
    if (err == WP_ERR_OK)
        err = c.err;
    entry **sorted =
        err == WP_ERR_OK ? wp_arena_alloc(items->arena, c.count * sizeof *sorted) : NULL;
    if (err == WP_ERR_OK && sorted == NULL)
        err = WP_ERR_NO_MEMORY;
    if (err != WP_ERR_OK)
        return err;
    size_t n = 0;
    for (entry *e = c.head; e != NULL; e = e->next)
        sorted[n++] = e;
    qsort(sorted, n, sizeof *sorted, compare_entries);
    for (size_t i = 0, j; err == WP_ERR_OK && i < n; i = j) {
        j = group_end(sorted, n, i);
        err = add_group(items, sorted + i, j - i);
    }
    return err == WP_ERR_OK ? finish(items, store->install_id) : err;
}

/* ---- Rereading only the items that changed ----------------------------- */

/* One item's entries, read into items->rows in the order of `collect`. */
static wp_err item_rows(wp_items *items, wp_cache *cache, const uint8_t *id, size_t len,
                        entry ***rows, size_t *n)
{
    wp_arena_reset(items->rows);
    collect c = {items->rows, NULL, NULL, 0, WP_ERR_OK};
    c.tail = &c.head;
    wp_err err = wp_entries_of_item(cache, id, len, collect_each, &c);
    if (err == WP_ERR_OK)
        err = c.err;
    entry **list = err == WP_ERR_OK ? wp_arena_alloc(items->rows, c.count * sizeof *list) : NULL;
    if (err == WP_ERR_OK && list == NULL)
        err = WP_ERR_NO_MEMORY;
    if (err != WP_ERR_OK)
        return err;
    size_t k = 0;
    for (entry *e = c.head; e != NULL; e = e->next)
        list[k++] = e;
    *rows = list;
    *n = k;
    return WP_ERR_OK;
}

/* Put `rec` (of `size` bytes, its id first) into the sorted array of `buf`:
   in place of the record with its id, or inserted (*inserted).  *at: its index. */
static wp_err put_sorted(wp_buf *buf, size_t size, const void *rec, size_t *at, bool *inserted)
{
    *inserted = false;
    const wp_id *id = rec;
    size_t count = buf->len / size;
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = strcmp(((const wp_id *)(const void *)(buf->data + mid * size))->text, id->text);
        if (c == 0) {
            memcpy(buf->data + mid * size, rec, size);
            *at = mid;
            return WP_ERR_OK;
        }
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    wp_err err = wp_buf_reserve(buf, size);
    if (err != WP_ERR_OK)
        return err;
    memmove(buf->data + (lo + 1) * size, buf->data + lo * size, (count - lo) * size);
    memcpy(buf->data + lo * size, rec, size);
    buf->len += size;
    *at = lo;
    *inserted = true;
    return WP_ERR_OK;
}

/* Mark task id `task` (`len` bytes) in `changed`: the caller computes its
   key and measured minutes again.  A string that is no task id is not. */
static wp_err mark(wp_buf *changed, const uint8_t *task, size_t len)
{
    return len == 17 ? wp_buf_append(changed, task, 17) : WP_ERR_OK;
}

/* Reread item `id` (`len` bytes) into the records.  Tasks whose key or
   measured minutes may have changed are marked in `changed`, and tasks that
   were not there before also in `added`.  A segment of the install `install_id`
   that is added raises items->own_last_end; *own_rescan is set when one whose
   end was it changes or goes (E of 6.1 is then worked out from every segment). */
static wp_err reread(wp_items *items, wp_cache *cache, const uint8_t *id, size_t len,
                     wp_buf *changed, wp_buf *added, const char *install_id, bool *own_rescan)
{
    wp_kind kind = wp_id_kind(id, len);
    if (kind != WP_KIND_TASK && kind != WP_KIND_STEP && kind != WP_KIND_SEGMENT &&
        kind != WP_KIND_SETTINGS)
        return WP_ERR_OK;
    entry **rows = NULL;
    size_t n = 0;
    wp_err err = item_rows(items, cache, id, len, &rows, &n);
    /* No entry: the note of a transaction that rolled back; nothing changed. */
    if (err != WP_ERR_OK || n == 0)
        return err;
    items->reread++;
    size_t at = 0;
    bool inserted = false;
    if (kind == WP_KIND_SETTINGS) {
        wp_record_budget_init(items->budget);
        return fill_budget(items, rows, n);
    }
    if (kind == WP_KIND_TASK) {
        wp_task_rec task;
        err = fill_task(items, rows, n, &task);
        if (err == WP_ERR_OK)
            err = put_sorted(&items->task_buf, sizeof task, &task, &at, &inserted);
        if (err == WP_ERR_OK && inserted)
            err = mark(added, id, len);
        return err == WP_ERR_OK ? mark(changed, id, len) : err;
    }
    if (kind == WP_KIND_STEP) {
        wp_step_rec step;
        err = fill_step(items, rows, n, &step);
        return err == WP_ERR_OK ? put_sorted(&items->step_buf, sizeof step, &step, &at, &inserted)
                                : err;
    }
    /* A segment: the task it had and the task it has get their minutes again. */
    seg_entry seg;
    memcpy(seg.id, id, 17);
    seg.id[17] = '\0';
    bool present = false;
    err = fill_seg(items, rows, n, &seg.seg, &present);
    size_t count;
    seg_entry *segs = seg_array(items, &count);
    size_t old = find(id, len, count, sizeof *segs, (const char *)segs);
    if (err == WP_ERR_OK && old != SIZE_MAX) {
        if (own_seg(&segs[old].seg, install_id) && segs[old].seg.end == items->own_last_end)
            *own_rescan = true;
        err = mark(changed, segs[old].seg.task, segs[old].seg.task_len);
        memmove(&segs[old], &segs[old + 1], (count - old - 1) * sizeof *segs);
        items->seg_buf.len -= sizeof *segs;
    }
    if (err == WP_ERR_OK && present) {
        if (own_seg(&seg.seg, install_id) && seg.seg.end > items->own_last_end)
            items->own_last_end = seg.seg.end;
        err = put_sorted(&items->seg_buf, sizeof seg, &seg, &at, &inserted);
    }
    return err == WP_ERR_OK && present ? mark(changed, seg.seg.task, seg.seg.task_len) : err;
}

/* The tasks of the ids in `ids` (17 bytes each), as marks per task index in `out` (room for
   every task). */
static void marks(const wp_items *items, const wp_buf *ids, bool *out)
{
    memset(out, 0, items->task_count * sizeof *out);
    for (size_t k = 0; k + 17 <= ids->len; k += 17) {
        size_t t = wp_items_task(items, ids->data + k, 17);
        if (t != SIZE_MAX)
            out[t] = true;
    }
}

/* Reread the items noted in the cache's journal from items->seen to
   `upto`, then the derived values: the steps' owners and counts (2.6), the
   key (8.1) and measured minutes (6.4) of the tasks marked, the order by key
   and the samples.  On an error the records are half done: the caller loads
   them all. */
static wp_err patch(wp_items *items, wp_cache *cache, const char *install_id, uint64_t upto)
{
    wp_buf changed, added, flags;
    wp_buf_init(&changed);
    wp_buf_init(&added);
    wp_buf_init(&flags);
    wp_err err = WP_ERR_OK;
    const uint8_t *last = NULL;
    size_t last_len = 0;
    bool own_rescan = false;
    /* The tail goes (2.7): reread puts records among the cache's. */
    const size_t old_raw = items->raw_count;
    items->task_buf.len = old_raw * sizeof(wp_task_rec);
    for (uint64_t k = items->seen; err == WP_ERR_OK && k < upto; k++) {
        const uint8_t *id = NULL;
        size_t len = 0;
        wp_cache_changed(cache, k, &id, &len);
        /* The writes of one edit to one item are noted one after another. */
        if (last != NULL && len == last_len && memcmp(id, last, len) == 0)
            continue;
        err = reread(items, cache, id, len, &changed, &added, install_id, &own_rescan);
        last = id;
        last_len = len;
    }
    items->raw_count = items->task_buf.len / sizeof(wp_task_rec);
    publish(items);
    if (own_rescan)
        own_last_end(items, install_id);
    /* The own keys of the records reread, then 2.7 over all of them: the
       tail, and the tasks whose key changed with their series. */
    if (err == WP_ERR_OK)
        err = wp_buf_reserve(&flags, items->raw_count * sizeof(bool) + 1);
    if (err == WP_ERR_OK) {
        bool *reread_now = (bool *)(void *)flags.data;
        marks(items, &changed, reread_now);
        err = keys(items, reread_now);
    }
    if (err == WP_ERR_OK)
        err = occurrences(items, &changed);
    const size_t n = items->task_count;
    wp_buf_clear(&flags);
    if (err == WP_ERR_OK)
        err = wp_buf_reserve(&flags, 2 * n * sizeof(bool) + 1);
    if (err == WP_ERR_OK) {
        bool *want = (bool *)(void *)flags.data;
        bool *is_new = want + n;
        marks(items, &changed, want);
        marks(items, &added, is_new);
        for (size_t t = items->raw_count; t < n; t++)
            want[t] = true;
        /* The cache's records are never taken out: none added means every
           index of theirs held. */
        link_steps(items, added.len > 0);
        err = measure(items, want, 0, items->raw_count);
        if (err == WP_ERR_OK)
            err = measure(items, NULL, items->raw_count, n);
        if (err == WP_ERR_OK)
            err = order_patch(items, want, is_new, added.len > 0, old_raw);
        if (err == WP_ERR_OK)
            err = sample_lists(items);
    }
    wp_buf_free(&changed);
    wp_buf_free(&added);
    wp_buf_free(&flags);
    return err;
}

wp_err wp_items_get(wp_items *items, wp_store *store)
{
    wp_store_token now = wp_store_token_now(store);
    if (items->loaded && wp_store_token_equal(now, items->token)) {
        /* With no series the window has no occurrence: nothing to work out again. */
        if (items->window_changed && items->series_count == 0)
            items->window_changed = false;
        if (!items->window_changed)
            return WP_ERR_OK;
    }
    WP_ASSERT(store->cache != NULL);
    uint64_t upto = wp_cache_changes(store->cache);
    /* The same cache (its serial), every note since still in the journal,
       and fewer records reread since the whole load than there are. */
    if (items->loaded && now.serial == items->token.serial &&
        upto - items->seen <= WP_CACHE_JOURNAL &&
        items->reread <= items->task_count + items->step_count &&
        patch(items, store->cache, store->install_id, upto) == WP_ERR_OK) {
        items->token = now;
        items->seen = upto;
        items->window_changed = false;
        return WP_ERR_OK;
    }
    wp_err err = load(items, store);
    if (err != WP_ERR_OK) {
        if (items->arena != NULL)
            wp_arena_reset(items->arena);
        make_empty(items);
        return err;
    }
    items->loaded = true;
    items->window_changed = false;
    items->token = now;
    items->seen = upto;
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
    /* The cache's records, then the tail (2.7): each by id. */
    const size_t raw = items->raw_count < items->task_count ? items->raw_count : items->task_count;
    size_t at = find(id, len, raw, sizeof(wp_task_rec), (const char *)items->tasks);
    if (at != SIZE_MAX || raw == items->task_count)
        return at;
    at = find(id, len, items->task_count - raw, sizeof(wp_task_rec),
              (const char *)(items->tasks + raw));
    return at == SIZE_MAX ? SIZE_MAX : raw + at;
}

size_t wp_items_step(const wp_items *items, const uint8_t *id, size_t len)
{
    return find(id, len, items->step_count, sizeof(wp_step_rec), (const char *)items->steps);
}

size_t wp_items_key_task(const wp_items *items, const uint8_t *key, size_t key_len)
{
    const size_t *order = (const size_t *)(const void *)items->by_key.data;
    size_t lo = 0, hi = items->by_key.len / sizeof(size_t);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const wp_task_rec *t = &items->tasks[order[mid]];
        if (compare_bytes(t->key, t->key_len, key, key_len) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo == items->by_key.len / sizeof(size_t))
        return SIZE_MAX;
    const wp_task_rec *t = &items->tasks[order[lo]];
    return compare_bytes(t->key, t->key_len, key, key_len) == 0 ? order[lo] : SIZE_MAX;
}
