#ifndef WP_KEY_H
#define WP_KEY_H

#include <stddef.h>
#include <stdint.h>

#include "buf.h"

/* Append the key of title `in` (valid UTF-8) to `out`. */
wp_err wp_key(wp_buf *out, const uint8_t *in, size_t len);

#endif
