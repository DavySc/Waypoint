#ifndef WP_EXPORT_H
#define WP_EXPORT_H

/* core/src/export.h: the export text of section 12 (12.2 to 12.4). */
#include <stddef.h>
#include <stdint.h>

#include "buf.h"
#include "items.h"

/* 12.2: the export text of the effective values in `items`, appended to
   `out` (not NUL-terminated).  Sort keys go in `arena`.  Reads nothing
   else and changes nothing.  WP_ERR_NO_MEMORY: `out` holds a part of the
   text. */
wp_err wp_export_build(const wp_items *items, wp_arena *arena, wp_buf *out);

/* 12.3: the time `t` (0 <= t < 2^53) as UTC "YYYY-MM-DD HH:MM:SS", seconds
   rounded down; a year past 9999 has more digits.  `out` gets the text and
   its NUL; 32 bytes are always enough.  Returns the length. */
#define WP_EXPORT_UTC_CAP 32
size_t wp_export_utc(int64_t t, char out[WP_EXPORT_UTC_CAP]);

/* 12.4: `field` (len bytes) appended to `out` as written: as it is, or
   quoted with every '"' doubled when it holds ',', '"', CR or LF. */
wp_err wp_export_field(wp_buf *out, const uint8_t *field, size_t len);

#endif /* WP_EXPORT_H */
