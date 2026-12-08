#ifndef WP_LINE_H
#define WP_LINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "buf.h"
#include "json.h"

typedef struct wp_stamp {
    int64_t l, c;
    char d[17];
} wp_stamp; /* d: 16 hex + NUL */

typedef struct wp_write {
    size_t item, field, value; /* nodes of edit->doc: item and field are STRING nodes */
} wp_write;

typedef struct wp_edit {
    wp_stamp stamp;
    wp_json_doc doc;  /* the parsed J */
    wp_write *writes; /* in the order of the line */
    size_t write_count;
} wp_edit;

/* `line` is the bytes up to and including its '\n'.  On WP_ERR_OK,
   *valid says whether the line is valid; if it is, *edit is filled and
   its memory lives in `arena`; edit->doc reads value texts from `line`,
   so `line` must outlive the edit.  WP_ERR_NO_MEMORY: nothing is filled. */
wp_err wp_line_parse(const uint8_t *line, size_t len, wp_arena *arena, bool *valid, wp_edit *edit);

#endif /* WP_LINE_H */
