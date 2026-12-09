#include "input.h"

#include "utf8.h"

/* 0.3: code points below U+0020 and U+007F..U+009F become U+0020. */
static uint32_t wp_input_printable(uint32_t cp)
{
    if (cp < 0x20u || (cp >= 0x7Fu && cp <= 0x9Fu)) {
        return 0x20u;
    }
    return cp;
}

wp_err wp_input_clean(wp_buf *out, const uint8_t *in, size_t len)
{
    size_t old_len = out->len;
    size_t i = 0;
    wp_err err = wp_buf_reserve(out, len);

    /* The output is never longer than the input, so one reserve is enough. */
    if (err != WP_ERR_OK) {
        return err;
    }
    while (i < len) {
        uint32_t cp = 0;
        size_t n = wp_utf8_decode_wtf8(in + i, len - i, &cp);
        uint8_t enc[4];
        size_t k;

        if (n == 0 && len - i >= 2 && in[i] == 0xC0u && in[i + 1] == 0x80u) {
            /* waypoint.h wp_field_changed: C0 80 is U+0000 (modified UTF-8). */
            n = 2;
            cp = 0;
        }

        if (n == 0) {
            /* CONV-11: a byte that starts no valid sequence is dropped. */
            i++;
            continue;
        }
        i += n;
        if (cp >= 0xD800u && cp <= 0xDBFFu) {
            /* High surrogate: joined only with a low surrogate right after it. */
            uint32_t lo = 0;
            size_t m = i < len ? wp_utf8_decode_wtf8(in + i, len - i, &lo) : 0;
            if (m == 0 || lo < 0xDC00u || lo > 0xDFFFu) {
                continue;
            }
            i += m;
            cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
        } else if (cp >= 0xD800u && cp <= 0xDFFFu) {
            /* Lone low surrogate: dropped. */
            continue;
        }
        k = wp_utf8_encode(wp_input_printable(cp), enc);
        err = wp_buf_append(out, enc, k);
        if (err != WP_ERR_OK) {
            out->len = old_len;
            return err;
        }
    }
    return WP_ERR_OK;
}
