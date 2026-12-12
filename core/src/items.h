#ifndef WP_ITEMS_H
#define WP_ITEMS_H

/* core/src/items.h: the effective values (1.6) of every task and step and
   the budget, decoded once and kept while the cache is unchanged
   (docs/PLAN.md D-M3-2). */
#include "record.h"
#include "store.h"

typedef struct wp_items {
    /* For the callers.  Valid until the next wp_items_get on this
       wp_items (which may reload) or wp_items_free. */
    const wp_task_rec *tasks; /* every task item (kind t, section 2) the cache has
                                 an entry for, by id ascending (bytes) */
    size_t task_count;
    const wp_step_rec *steps; /* every step item (kind s), by id ascending */
    size_t step_count;
    int budget[7]; /* 2.5, Monday first */
    /* E of 6.1: the greatest `end` among the segments whose `by` is the
       store's install id; 0 when there is none. */
    int64_t own_last_end;
    /* Private to items.c. */
    wp_arena *arena;   /* records and their strings */
    wp_arena *scratch; /* one value's parse; reset per value */
    bool loaded;
    wp_store_token token; /* the store's token when loaded */
} wp_items;

void wp_items_init(wp_items *items); /* empty, not loaded; allocates nothing */
void wp_items_free(wp_items *items); /* accepts an initialised wp_items */

/* Make `items` hold the cache's effective values now.  When it is loaded
   and wp_store_token_now(store) equals the token it was loaded at, it is
   kept as it is (no cache read, no allocation).  Otherwise it is reloaded
   from store->cache, which must be open (WP_ASSERT).  Never touches
   store->arena.  WP_ERR_CACHE: reading the cache failed (the caller
   applies 1.9).  WP_ERR_NO_MEMORY.  On any error `items` is empty (no
   tasks, no steps, the default budget) and not loaded.  After a reload
   every pointer an earlier call gave is invalid: hold ids, not record
   pointers, across a call that can reload. */
wp_err wp_items_get(wp_items *items, wp_store *store);

/* Binary search by id (bytes, `len` of them): the index in items->tasks
   or items->steps, or SIZE_MAX. */
size_t wp_items_task(const wp_items *items, const uint8_t *id, size_t len);
size_t wp_items_step(const wp_items *items, const uint8_t *id, size_t len);

#endif /* WP_ITEMS_H */
