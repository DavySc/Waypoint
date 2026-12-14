#ifndef WP_JSON_H
#define WP_JSON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "buf.h"

typedef enum wp_json_kind {
    WP_JSON_NULL,
    WP_JSON_FALSE,
    WP_JSON_TRUE,
    WP_JSON_NUMBER,
    WP_JSON_STRING,
    WP_JSON_ARRAY,
    WP_JSON_OBJECT
} wp_json_kind;

#define WP_JSON_NONE SIZE_MAX

typedef struct wp_json_node {
    wp_json_kind kind;
    wp_span raw;  /* the value's bytes in the input, as they appear */
    wp_span text; /* STRING: decoded UTF-8 in doc->strings;
                            NUMBER: same as raw */
    size_t first; /* ARRAY: first element; OBJECT: first member
                            name (a STRING node, whose next is its value);
                            else WP_JSON_NONE */
    size_t next;  /* next element, or next name after a value */
    size_t count; /* ARRAY: elements; OBJECT: members */
} wp_json_node;

typedef struct wp_json_doc {
    const uint8_t *input;
    wp_json_node *nodes;
    size_t node_count;      /* node 0 is the root */
    const uint8_t *strings; /* decoded strings */
} wp_json_doc;

/* Parse all of `in` as one JSON text.  *valid is false when it is not a
   JSON text by RFC 8259 with the extra rules below; the doc is then
   unspecified.  Nodes and strings live in `arena`; doc->input is `in`
   itself, and raw spans (numbers, value texts) are read from it, so the
   caller keeps `in` alive and unchanged as long as the doc is used. */
wp_err wp_json_parse(const uint8_t *in, size_t len, wp_arena *arena, bool *valid, wp_json_doc *doc);

/* The parser's own buffers, kept by a caller that parses many texts so that their room is
   reused (STYLE.md MEM-7, docs/PERF.md).  wp_json_parse_with is wp_json_parse with them. */
typedef struct wp_json_work {
    wp_buf nodes, strings, frames, names;
} wp_json_work;
void wp_json_work_init(wp_json_work *work);
void wp_json_work_free(wp_json_work *work);
wp_err wp_json_parse_with(const uint8_t *in, size_t len, wp_arena *arena, wp_json_work *work,
                          bool *valid, wp_json_doc *doc);

#endif
