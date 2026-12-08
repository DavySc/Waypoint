#ifndef WP_STAMP_H
#define WP_STAMP_H

#include <stddef.h>
#include <stdint.h>

#include "line.h"

/* <0, 0, >0 as a is less than, equal to, greater than b, by l, then c,
   then d as strings. */
int wp_stamp_cmp(const wp_stamp *a, const wp_stamp *b);
/* As wp_stamp_cmp, then by the bytes of the values' JSON text as it
   appeared in the line; a byte string that is a prefix of another is the
   smaller (0.5). */
int wp_entry_cmp(const wp_stamp *a, const uint8_t *va, size_t va_len, const wp_stamp *b,
                 const uint8_t *vb, size_t vb_len);

#endif /* WP_STAMP_H */
