#ifndef WP_CRC32_H
#define WP_CRC32_H

#include <stddef.h>
#include <stdint.h>

uint32_t wp_crc32(const uint8_t *data, size_t len);
/* Continue a CRC: wp_crc32_update(wp_crc32(a), b) == wp_crc32(a + b).
   `crc` 0 starts a new one; the CRC of no bytes is 0 (SPEC 1.7). */
uint32_t wp_crc32_update(uint32_t crc, const uint8_t *data, size_t len);

#endif /* WP_CRC32_H */
