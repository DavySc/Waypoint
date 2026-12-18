#ifndef WP_ID_H
#define WP_ID_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum wp_kind {
    WP_KIND_OTHER = 0,
    WP_KIND_TASK,
    WP_KIND_STEP,
    WP_KIND_SEGMENT,
    WP_KIND_RUN,
    WP_KIND_SETTINGS,
    WP_KIND_DEVICE /* 2.5a: `d` and an install id */
} wp_kind;

/* kind letter + 16 lowercase hex digits of the 8 bytes + NUL (0.3). */
void wp_id_generate(char kind_letter, const uint8_t bytes[8], char out[18]);
/* 16 lowercase hex digits + NUL (1.2). */
void wp_id_generate_install(const uint8_t bytes[8], char out[17]);
wp_kind wp_id_kind(const uint8_t *id, size_t len); /* section 2 */
bool wp_id_is_hex16(const uint8_t *s, size_t len); /* "16 hex" */

#endif /* WP_ID_H */
