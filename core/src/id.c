#include "id.h"

#include <stdlib.h>
#include <string.h>

#include "err.h"

static const char wp_id_hex_digits[] = "0123456789abcdef";

static bool wp_id_is_lower_hex(uint8_t c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

/* Writes 8 bytes as 16 lowercase hex digits, high nibble first. */
static void wp_id_hex(const uint8_t bytes[8], char *out)
{
    size_t i;
    for (i = 0; i < 8; i++) {
        out[2 * i] = wp_id_hex_digits[bytes[i] >> 4];
        out[2 * i + 1] = wp_id_hex_digits[bytes[i] & 0x0Fu];
    }
}

void wp_id_generate(char kind_letter, const uint8_t bytes[8], char out[18])
{
    WP_ASSERT(kind_letter == 't' || kind_letter == 's' || kind_letter == 'g');
    out[0] = kind_letter;
    wp_id_hex(bytes, out + 1);
    out[17] = '\0';
}

void wp_id_generate_install(const uint8_t bytes[8], char out[17])
{
    wp_id_hex(bytes, out);
    out[16] = '\0';
}

bool wp_id_is_hex16(const uint8_t *s, size_t len)
{
    size_t i;
    if (len != 16) {
        return false;
    }
    for (i = 0; i < 16; i++) {
        if (!wp_id_is_lower_hex(s[i])) {
            return false;
        }
    }
    return true;
}

wp_kind wp_id_kind(const uint8_t *id, size_t len)
{
    if (len == 8 && memcmp(id, "settings", 8) == 0) {
        return WP_KIND_SETTINGS;
    }
    if (len == 17 && wp_id_is_hex16(id + 1, 16)) {
        switch (id[0]) {
        case 't':
            return WP_KIND_TASK;
        case 's':
            return WP_KIND_STEP;
        case 'g':
            return WP_KIND_SEGMENT;
        case 'r':
            return WP_KIND_RUN;
        case 'd':
            return WP_KIND_DEVICE;
        default:
            break;
        }
    }
    return WP_KIND_OTHER;
}
