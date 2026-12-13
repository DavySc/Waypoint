#ifndef WP_ENTRIES_H
#define WP_ENTRIES_H

#include "cache.h"
#include "line.h" /* wp_edit, wp_stamp */

/* 1.5: apply every write of `edit`, inside the transaction the caller
   began.  An entry is stored when the cache has none for its (item,
   field) or the new (stamp, value) is greater by wp_stamp_entry_cmp; its
   item is noted in the cache's change journal (wp_cache_note) first. */
wp_err wp_entries_apply(wp_cache *cache, const wp_edit *edit);

/* The entry of (item, field): its stamp and the bytes of its value, copied
   into `arena`.  *found false when the cache has none. */
wp_err wp_entries_get(wp_cache *cache, const uint8_t *item, size_t item_len, const uint8_t *field,
                      size_t field_len, wp_arena *arena, bool *found, wp_stamp *stamp,
                      const uint8_t **value, size_t *value_len);

/* 1.11: (L, C), the greatest (l, c) of all entries; (0, 0) when none. */
wp_err wp_entries_newest(wp_cache *cache, int64_t *l, int64_t *c);

/* Every entry, in no particular order (wp_test_each_entry).  The
   pointers are valid during the callback only. */
wp_err wp_entries_each(wp_cache *cache,
                       void (*each)(void *arg, const uint8_t *item, size_t item_len,
                                    const uint8_t *field, size_t field_len, const wp_stamp *stamp,
                                    const uint8_t *value, size_t value_len),
                       void *arg);

/* The entries of one item, in no particular order. */
wp_err wp_entries_of_item(wp_cache *cache, const uint8_t *item, size_t item_len,
                          void (*each)(void *arg, const uint8_t *item, size_t item_len,
                                       const uint8_t *field, size_t field_len,
                                       const wp_stamp *stamp, const uint8_t *value,
                                       size_t value_len),
                          void *arg);

#endif /* WP_ENTRIES_H */
