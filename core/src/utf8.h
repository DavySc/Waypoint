#ifndef WP_UTF8_H
#define WP_UTF8_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Decode one code point at the start of `s` (`len` > 0).  Returns the
   number of bytes it takes, 1 to 4, or 0 when the bytes there are not a
   valid UTF-8 encoding of a Unicode scalar value. */
size_t wp_utf8_decode(const uint8_t *s, size_t len, uint32_t *cp);
/* True when all of `s` is valid UTF-8 of scalar values. */
bool wp_utf8_valid(const uint8_t *s, size_t len);
/* Encode a scalar value; returns 1 to 4. */
size_t wp_utf8_encode(uint32_t cp, uint8_t out[4]);
/* Like wp_utf8_decode, but also accepts the 3-byte encodings of
   U+D800..U+DFFF (WTF-8, CONV-11); returns them as is. */
size_t wp_utf8_decode_wtf8(const uint8_t *s, size_t len, uint32_t *cp);

#endif
