#ifndef WP_TITLE_H
#define WP_TITLE_H

#include <stddef.h>
#include <stdint.h>

#include "buf.h"

/* Append the cleaned title (3.1) of valid UTF-8 `in` to `out`; it may be
   empty. */
wp_err wp_title_clean(wp_buf *out, const uint8_t *in, size_t len);

#endif
