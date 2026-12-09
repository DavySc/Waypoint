#ifndef WP_VALUES_H
#define WP_VALUES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "id.h"
#include "json.h"

/* True when the value `node` of `doc` is allowed for `field` of an item
   of `kind` (section 2).  A field that section 2 does not list for that
   kind is never allowed (its writes are kept and never used). */
bool wp_values_allowed(wp_kind kind, const uint8_t *field, size_t field_len, const wp_json_doc *doc,
                       size_t node);
/* The default's canonical JSON text, or NULL for an unknown field. */
const char *wp_values_default(wp_kind kind, const uint8_t *field, size_t field_len);
/* partOf of 2.1: 1 for 0-719, 2 for 720-1079, 3 for 1080-1439. */
int wp_values_part_of(int start);

#define WP_ICON_COUNT 12
/* The icon names of 10.6 in their order there: 0 "task" ... 11 "people".
   Static strings. */
const char *wp_values_icon_name(int index); /* 0 <= index < WP_ICON_COUNT */
/* The index of the icon name of `len` bytes, or -1 when it is not one. */
int wp_values_icon_index(const uint8_t *name, size_t len);
/* The value of `node` when it is an integer of 0.6 with 0 <= v < 2^53:
   true and *v; otherwise false and *v untouched. */
bool wp_values_int(const wp_json_doc *doc, size_t node, int64_t *v);

#endif /* WP_VALUES_H */
