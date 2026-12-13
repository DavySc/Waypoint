#ifndef WP_CACHE_H
#define WP_CACHE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "err.h"

typedef struct wp_cache wp_cache;
struct sqlite3;

/* Injected faults (waypoint_test.h, wp_test_fail_cache), owned by the
   caller so that they outlive a cache: after `good` more transactions
   have begun, each of the next `failing` ones fails and changes nothing.
   {0, 0}: no fault. */
typedef struct wp_cache_faults {
    size_t good, failing;
} wp_cache_faults;

/* Open the cache at `path` for `install_id`.  *usable false, *cache
   untouched, when 1.9 says it must be deleted: no file, SQLite cannot
   open or read it, it is not this schema, or it records another install
   id.  Never creates a file.  WP_ERR_NO_MEMORY only when memory ran out. */
wp_err wp_cache_open(const char *path, const char install_id[17], wp_cache_faults *faults,
                     bool *usable, wp_cache **cache);
/* Make a new, empty cache at `path` (the caller deleted the old one):
   schema, install id, N = 0, a new generation.  This is one transaction
   (counted).  WP_ERR_CACHE when it fails; nothing is left open. */
wp_err wp_cache_create(const char *path, const char install_id[17], wp_cache_faults *faults,
                       wp_cache **cache);
/* A copy of the whole cache at `path` (wp_test_clone).  Not counted. */
wp_err wp_cache_copy(wp_cache *cache, const char *path, wp_cache_faults *faults, wp_cache **copy);
void wp_cache_close(wp_cache *cache); /* accepts NULL */

/* Transactions committed on this cache since wp_cache_open, wp_cache_create
   or wp_cache_copy made it: wp_cache_commit that returned WP_ERR_OK, and
   the transactions inside wp_cache_create and wp_cache_forget_positions
   that committed.  Never goes down.  A failed or rolled-back transaction
   does not count. */
uint64_t wp_cache_commits(const wp_cache *cache);

/* The change journal, so that a reader of the entries (items.c) can
   reread only the items that changed (docs/PERF.md).  wp_entries_apply
   notes the item of every entry it stores, in or out of a transaction
   that may still roll back: a note says "this item may have changed",
   never more.  wp_cache_changes counts the notes since the cache was
   made; wp_cache_changed gives note `index` (0-based), false when it was
   not made yet or is older than the last WP_CACHE_JOURNAL notes.  An id
   longer than WP_CACHE_JOURNAL_ID bytes (no task, step, segment or
   settings id is) is kept as the empty id. */
enum { WP_CACHE_JOURNAL = 1024, WP_CACHE_JOURNAL_ID = 17 };
void wp_cache_note(wp_cache *cache, const uint8_t *item, size_t len);
uint64_t wp_cache_changes(const wp_cache *cache);
bool wp_cache_changed(const wp_cache *cache, uint64_t index, const uint8_t **item, size_t *len);

/* One transaction.  begin counts it against the faults first: an
   injected failure returns WP_ERR_CACHE and starts nothing.  commit:
   WP_ERR_CACHE when it fails, and then it has rolled back. */
wp_err wp_cache_begin(wp_cache *cache);
wp_err wp_cache_commit(wp_cache *cache);
void wp_cache_rollback(wp_cache *cache);

/* The connection, for entries.c only. */
struct sqlite3 *wp_cache_db(wp_cache *cache);

/* 1.7: pos and head of a log; *found false when the cache has none.
   set: inside a transaction the caller began. */
wp_err wp_cache_position(wp_cache *cache, const char *log, bool *found, uint64_t *pos,
                         uint32_t *head);
wp_err wp_cache_set_position(wp_cache *cache, const char *log, uint64_t pos, uint32_t head);
/* 3.10 step 3: forget every log's pos and head.  One transaction. */
wp_err wp_cache_forget_positions(wp_cache *cache);

/* N of 1.9.  set: inside a transaction the caller began. */
wp_err wp_cache_damaged(wp_cache *cache, int64_t *n);
wp_err wp_cache_set_damaged(wp_cache *cache, int64_t n);

/* 1.9: no entry and no log's pos above 0. */
wp_err wp_cache_is_empty(wp_cache *cache, bool *empty);

/* waypoint_test.h wp_test_read_cache_file: read-only, also while another
   connection has the file open.  *exists false when there is no usable
   cache file. */
wp_err wp_cache_peek(const char *path, bool *exists, uint64_t *generation,
                     void (*each_log)(void *arg, const char *name, uint64_t pos, uint32_t head),
                     void *arg);

#endif /* WP_CACHE_H */
