#include "utf8.h"
#include "err.h"

/* Decodes the sequence at s[0..len).  Returns its length, or 0 when the
   bytes are not a valid encoding.  Surrogates are rejected unless
   `surrogates` is true (WTF-8).  *cp is written only on success. */
static size_t wp_utf8_seq(const uint8_t *s, size_t len, bool surrogates, uint32_t *cp)
{
    size_t n;
    size_t i;
    uint32_t v;

    if (len == 0) {
        return 0;
    }
    if (s[0] < 0x80) {
        *cp = s[0];
        return 1;
    }
    if (s[0] < 0xC2) {
        return 0;
    }
    if (s[0] < 0xE0) {
        n = 2;
        v = s[0] & 0x1Fu;
    } else if (s[0] < 0xF0) {
        n = 3;
        v = s[0] & 0x0Fu;
    } else if (s[0] < 0xF5) {
        n = 4;
        v = s[0] & 0x07u;
    } else {
        return 0;
    }
    if (len < n) {
        return 0;
    }
    for (i = 1; i < n; i++) {
        if (s[i] < 0x80 || s[i] > 0xBF) {
            return 0;
        }
        v = (v << 6) | (s[i] & 0x3Fu);
    }
    if ((n == 3 && v < 0x800u) || (n == 4 && v < 0x10000u)) {
        return 0;
    }
    if (v > 0x10FFFFu) {
        return 0;
    }
    if (!surrogates && v >= 0xD800u && v <= 0xDFFFu) {
        return 0;
    }
    *cp = v;
    return n;
}

size_t wp_utf8_decode(const uint8_t *s, size_t len, uint32_t *cp)
{
    return wp_utf8_seq(s, len, false, cp);
}

bool wp_utf8_valid(const uint8_t *s, size_t len)
{
    size_t i = 0;
    uint32_t cp;

    while (i < len) {
        /* ASCII, most of every line, without the call (docs/PERF.md). */
        if (s[i] < 0x80) {
            i++;
            continue;
        }
        size_t n = wp_utf8_seq(s + i, len - i, false, &cp);
        if (n == 0) {
            return false;
        }
        i += n;
    }
    return true;
}

size_t wp_utf8_encode(uint32_t cp, uint8_t out[4])
{
    WP_ASSERT(cp <= 0x10FFFFu);
    WP_ASSERT(cp < 0xD800u || cp > 0xDFFFu);
    if (cp < 0x80u) {
        out[0] = (uint8_t)cp;
        return 1;
    }
    if (cp < 0x800u) {
        out[0] = (uint8_t)(0xC0u | (cp >> 6));
        out[1] = (uint8_t)(0x80u | (cp & 0x3Fu));
        return 2;
    }
    if (cp < 0x10000u) {
        out[0] = (uint8_t)(0xE0u | (cp >> 12));
        out[1] = (uint8_t)(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = (uint8_t)(0x80u | (cp & 0x3Fu));
        return 3;
    }
    out[0] = (uint8_t)(0xF0u | (cp >> 18));
    out[1] = (uint8_t)(0x80u | ((cp >> 12) & 0x3Fu));
    out[2] = (uint8_t)(0x80u | ((cp >> 6) & 0x3Fu));
    out[3] = (uint8_t)(0x80u | (cp & 0x3Fu));
    return 4;
}

size_t wp_utf8_decode_wtf8(const uint8_t *s, size_t len, uint32_t *cp)
{
    return wp_utf8_seq(s, len, true, cp);
}
