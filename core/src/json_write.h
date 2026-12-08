#ifndef WP_JSON_WRITE_H
#define WP_JSON_WRITE_H

#include <stddef.h>
#include <stdint.h>

#include "buf.h"
#include "json.h"

/* The planner's interface (WO-1.08). */
wp_err wp_json_write_string(wp_buf *out, const uint8_t *s, size_t len); /* valid UTF-8 */
wp_err wp_json_write_int(wp_buf *out, int64_t v);
/* A parsed value, in the form of 1.12 step 4: no white space, strings
   re-escaped, numbers as their text.  An object whose member names are
   exactly those of an object value of section 2 (place: day, part, start,
   at; seg: task, by, start, end; run: task, start) gets its members in
   that order, at any depth; any other object keeps the document's order. */
wp_err wp_json_write_node(wp_buf *out, const wp_json_doc *doc, size_t node);

#endif
