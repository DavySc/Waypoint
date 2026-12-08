#ifndef WP_KEY_H
#define WP_KEY_H

#include <stddef.h>
#include <stdint.h>

#include "buf.h"

/* Append the key of title `in` (valid UTF-8) to `out`. */
wp_err wp_key(const uint8_t *in, size_t len, wp_buf *out);

#endif
