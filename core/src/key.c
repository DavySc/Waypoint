#include "key.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#include <utf8proc.h>

#include "err.h"
#include "unicode.h"
#include "utf8.h"

#define WP_KEY_NFC (UTF8PROC_STABLE | UTF8PROC_COMPOSE)

/* SPEC 8.1: the key of a title is its NFC form, with each run of white
   space replaced by one U+0020, and every code point replaced by its
   simple lowercase mapping.  The Unicode data is the pinned utf8proc's
   (STACK.md), never the operating system's. */
wp_err wp_key(wp_buf *out, const uint8_t *in, size_t len)
{
    wp_err err = WP_ERR_OK;
    wp_buf tmp;
    utf8proc_int32_t *cps = NULL;
    wp_buf cps_buf;
    utf8proc_int32_t probe[1];
    utf8proc_ssize_t n;
    size_t p = 0;
    bool in_space = false;

    /* The key of an empty title is empty. */
    if (len == 0)
        return WP_ERR_OK;

    /* ASCII only (docs/PERF.md): NFC leaves it as it is, its white space is U+0009..U+000D and
       U+0020, and its simple lowercase mapping is A-Z to a-z; the same key, without utf8proc. */
    size_t ascii = 0;
    while (ascii < len && in[ascii] < 0x80)
        ascii++;
    if (ascii == len) {
        err = wp_buf_reserve(out, len);
        if (err != WP_ERR_OK)
            return err;
        for (size_t i = 0; i < len; i++) {
            const uint8_t c = in[i];
            const bool space = c == ' ' || (c >= 0x09 && c <= 0x0D);
            if (space && !in_space)
                out->data[out->len++] = ' ';
            else if (!space)
                out->data[out->len++] = (uint8_t)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
            in_space = space;
        }
        return WP_ERR_OK;
    }

    wp_buf_init(&tmp);
    wp_buf_init(&cps_buf);

    /* This is utf8proc_map (decompose, then reencode as UTF-8), with one
       difference: utf8proc_map sizes its buffer by calling decompose with
       a NULL buffer, which UBSan reports under clang. Here the size query
       passes a real buffer of length 0. */
    n = utf8proc_decompose(in, (utf8proc_ssize_t)len, probe, 0, WP_KEY_NFC);
    WP_ASSERT(n >= 0); /* the caller passes valid UTF-8 (CONV-11) */
    /* Room for n code points, through the core's buffer (CONV-5). */
    if ((size_t)n > (SIZE_MAX - 1) / sizeof *cps) {
        err = WP_ERR_NO_MEMORY;
        goto done;
    }
    err = wp_buf_reserve(&cps_buf, (size_t)n * sizeof *cps + 1);
    if (err != WP_ERR_OK)
        goto done;
    cps = (utf8proc_int32_t *)(void *)cps_buf.data;
    n = utf8proc_decompose(in, (utf8proc_ssize_t)len, cps, n, WP_KEY_NFC);
    WP_ASSERT(n >= 0);
    n = utf8proc_reencode(cps, n, WP_KEY_NFC); /* UTF-8 bytes, in place */
    WP_ASSERT(n >= 0);

    while (p < (size_t)n) {
        uint32_t cp = 0;
        size_t k = wp_utf8_decode((const uint8_t *)cps + p, (size_t)n - p, &cp);
        WP_ASSERT(k > 0); /* utf8proc returns valid UTF-8 */
        p += k;

        if (wp_unicode_is_white_space(cp)) {
            if (!in_space) {
                err = wp_buf_append_byte(&tmp, ' ');
                if (err != WP_ERR_OK)
                    goto done;
            }
            in_space = true;
            continue;
        }

        in_space = false;
        {
            uint8_t enc[4];
            size_t m = wp_utf8_encode((uint32_t)utf8proc_tolower((utf8proc_int32_t)cp), enc);
            err = wp_buf_append(&tmp, enc, m);
            if (err != WP_ERR_OK)
                goto done;
        }
    }

    err = wp_buf_append(out, tmp.data, tmp.len);

done:
    wp_buf_free(&cps_buf);
    wp_buf_free(&tmp);
    return err;
}
