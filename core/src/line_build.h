#ifndef WP_LINE_BUILD_H
#define WP_LINE_BUILD_H

#include <stddef.h>
#include <stdint.h>

#include "buf.h"
#include "line.h"

typedef struct wp_out_write {
    const uint8_t *item;
    size_t item_len; /* valid UTF-8 */
    const uint8_t *field;
    size_t field_len; /* valid UTF-8 */
    const uint8_t *value;
    size_t value_len; /* canonical JSON, by wp_json_write_* */
} wp_out_write;

/* Append the line, including its final '\n', to `out`. */
wp_err wp_line_build(wp_buf *out, const wp_stamp *stamp, const wp_out_write *writes, size_t count);

#endif /* WP_LINE_BUILD_H */
