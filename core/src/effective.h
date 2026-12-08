#ifndef WP_EFFECTIVE_H
#define WP_EFFECTIVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "buf.h"
#include "cache.h"

/* 1.6: the effective value of (item, field) as JSON text in `arena`: the
   cache value when it is allowed (wp_values_allowed for wp_id_kind(item)),
   otherwise the default (wp_values_default).  *json NULL when neither
   exists (a field this version does not know). */
wp_err wp_effective_value(wp_cache *cache, const uint8_t *item, size_t item_len,
                          const uint8_t *field, size_t field_len, wp_arena *arena,
                          const uint8_t **json, size_t *json_len);

/* 1.12 step 1: *same true when `value` (JSON text) equals (0.6) the raw
   cache value of (item, field), or its default when the cache has no
   entry.  A field with no entry and no default is never the same. */
wp_err wp_effective_same(wp_cache *cache, const uint8_t *item, size_t item_len,
                         const uint8_t *field, size_t field_len, const uint8_t *value,
                         size_t value_len, wp_arena *arena, bool *same);

#endif /* WP_EFFECTIVE_H */
