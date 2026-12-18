#ifndef WP_ITEMS_H
#define WP_ITEMS_H

/* core/src/items.h: the effective values (1.6) of every task and step and
   the budget, decoded once and kept while the cache is unchanged
   (docs/PLAN.md D-M3-2). */
#include "record.h"
#include "store.h"

/* Days in a row: `first` and the days after it, `days` in all (fewer
   where they would pass 9999-12-31). */
typedef struct wp_items_range {
    wp_date first;
    size_t days;
} wp_items_range;

#define WP_ITEMS_RANGES 3

typedef struct wp_items {
    /* For the callers.  Valid until the next wp_items_get on this
       wp_items (which may reload) or wp_items_free. */
    const wp_task_rec *tasks; /* every task item (kind t, section 2) the cache has
                                 an entry for, by id ascending (bytes); then the
                                 occurrences of the window that have none (2.7,
                                 `unwritten`), by id ascending */
    size_t task_count;
    const wp_step_rec *steps; /* every step item (kind s), by id ascending */
    size_t step_count;
    int budget[7]; /* 2.5, Monday first */
    /* 2.7: the days whose occurrences that have no entry are in `tasks`
       too (wp_items_window); the other occurrences are there by their
       entries.  0 days: none. */
    wp_items_range window[WP_ITEMS_RANGES];
    size_t window_count;
    /* E of 6.1: the greatest `end` among the segments that are not typed
       (6.6) and whose `by` is the store's install id; 0 when there is none. */
    int64_t own_last_end;
    /* Private to items.c. */
    wp_arena *arena;   /* the records' strings and keys */
    wp_arena *scratch; /* one value's parse; reset per value */
    wp_arena *rows;    /* one item's entries while it is reread; reset per item */
    wp_buf task_buf;   /* the arrays behind tasks and steps */
    wp_buf step_buf;
    wp_buf seg_buf;      /* the segments whose `seg` is not null, by segment id */
    wp_buf sample_buf;   /* the tasks' `samples` lists, one after another (record.h) */
    wp_buf by_key;       /* every task's index, by key (8.1) then id: the order of key_rank */
    wp_buf spare;        /* room for the next by_key while it is merged; and the marks of a patch */
    wp_json_work json;   /* the parser's buffers, reused per value */
    size_t raw_count;    /* the first records of task_buf: those of the cache's items */
    bool window_changed; /* since the occurrences were last worked out */
    size_t series_count; /* the series (2.7) when the occurrences were last worked out */
    bool loaded;
    wp_store_token token; /* the store's token when loaded or patched */
    uint64_t seen;        /* wp_cache_changes when loaded or patched */
    size_t reread;        /* records reread since the last whole load */
} wp_items;

void wp_items_init(wp_items *items); /* empty, not loaded; allocates nothing */
void wp_items_free(wp_items *items); /* accepts an initialised wp_items */

/* Make `items` hold the cache's effective values now.  When it is loaded
   and wp_store_token_now(store) equals the token it was loaded at, it is
   kept as it is (no cache read, no allocation).  Otherwise it is reloaded
   from store->cache, which must be open (WP_ASSERT): when the cache is the
   same one and its change journal (wp_cache_changed) still holds every
   item noted since, only those items are reread (docs/PERF.md); else, or
   when that fails, or when the records reread since the last whole load
   outnumber the records, the whole cache is read.  Both ways give the
   same records.  Never touches
   store->arena.  WP_ERR_CACHE: reading the cache failed (the caller
   applies 1.9).  WP_ERR_NO_MEMORY.  On any error `items` is empty (no
   tasks, no steps, the default budget) and not loaded.  After a reload
   every pointer an earlier call gave is invalid: hold ids, not record
   pointers, across a call that can reload. */
wp_err wp_items_get(wp_items *items, wp_store *store);

/* The occurrences of the rule days in `ranges` (`n` of them, at most
   WP_ITEMS_RANGES, which may overlap: the days shown and the day after
   the last, docs/PLAN.md D-R-5; the days of the glance, 10.8; the Month
   view's grid, 10.9) are in the snapshot from the next wp_items_get on.
   The occurrences of other days are there only when the cache has an
   entry for them.  A window that changed reads nothing from the cache:
   the occurrences are worked out again from the records. */
void wp_items_window(wp_items *items, const wp_items_range *ranges, size_t n);

/* 4.3 on an occurrence (2.7): the task whose steps the task at `task`
   shows (its series for an occurrence, else itself), and whether the step
   at `step` is ticked on it (its tick on an occurrence, else `done`). */
size_t wp_items_step_owner(const wp_items *items, size_t task);
bool wp_items_step_ticked(const wp_items *items, size_t task, size_t step);

/* Binary search by id (bytes, `len` of them): the index in items->tasks
   (in its two runs) or items->steps, or SIZE_MAX. */
size_t wp_items_task(const wp_items *items, const uint8_t *id, size_t len);
size_t wp_items_step(const wp_items *items, const uint8_t *id, size_t len);

/* 8.1: the index in items->tasks of a task whose key is `key` (key_len
   bytes; its `samples` are the key's, record.h), or SIZE_MAX when no task
   has it.  A binary search of the order by key. */
size_t wp_items_key_task(const wp_items *items, const uint8_t *key, size_t key_len);

#endif /* WP_ITEMS_H */
