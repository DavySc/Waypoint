#include "numfield.h"

#include "utf8.h"

void wp_numfield_filter(const uint8_t *in, size_t len, char out[5])
{
    size_t i = 0;
    size_t n = 0;

    while (i < len && n < 4) {
        uint32_t cp = 0;
        size_t take = wp_utf8_decode(in + i, len - i, &cp);
        if (take == 0) {
            /* Not expected: input is valid UTF-8. Skip one byte. */
            take = 1;
        } else if (cp >= 0x30u && cp <= 0x39u) {
            out[n] = (char)cp;
            n++;
        }
        i += take;
    }
    out[n] = '\0';
}

bool wp_numfield_value(const char content[5], int *value)
{
    size_t i;
    int v = 0;

    if (content[0] == '\0') {
        return false;
    }
    for (i = 0; i < 4 && content[i] != '\0'; i++) {
        v = v * 10 + (content[i] - '0');
    }
    *value = v;
    return true;
}
