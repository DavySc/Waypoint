#ifndef WP_INPUT_H
#define WP_INPUT_H

#include <stddef.h>
#include <stdint.h>

#include "buf.h"

/* Append to `out` the cleaned text (0.3): surrogate pairs joined, lone
   surrogates and invalid bytes dropped, code points below U+0020 and U+007F..U+009F replaced by
   U+0020.  The result is valid UTF-8. */
wp_err wp_input_clean(const uint8_t *in, size_t len, wp_buf *out);

#endif
