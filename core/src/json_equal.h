#ifndef WP_JSON_EQUAL_H
#define WP_JSON_EQUAL_H

#include <stdbool.h>
#include <stddef.h>

#include "json.h"

/* *equal says whether the two values are equal by 0.6.  The
   comparison needs memory (CONV-4): WP_ERR_NO_MEMORY leaves *equal
   unspecified. */
wp_err wp_json_equal(const wp_json_doc *a, size_t node_a, const wp_json_doc *b, size_t node_b,
                     bool *equal);

#endif
