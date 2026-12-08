#include "key.h"

#include <stdbool.h>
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
wp_err wp_key(const uint8_t *in, size_t len, wp_buf *out)
{
    wp_err err = WP_ERR_OK;
    wp_buf tmp;
    utf8proc_int32_t *cps = NULL;
    utf8proc_int32_t probe[1];
    utf8proc_ssize_t n;
    size_t p = 0;
    bool in_space = false;

    /* The key of an empty title is empty. */
    if (len == 0)
        return WP_ERR_OK;

    wp_buf_init(&tmp);

    /* This is utf8proc_map (decompose, then reencode as UTF-8), with one
       difference: utf8proc_map sizes its buffer by calling decompose with
       a NULL buffer, which UBSan reports under clang. Here the size query
       passes a real buffer of length 0. */
    n = utf8proc_decompose(in, (utf8proc_ssize_t)len, probe, 0, WP_KEY_NFC);
    WP_ASSERT(n >= 0); /* the caller passes valid UTF-8 (CONV-11) */
    cps = malloc((size_t)n * sizeof *cps + 1);
    if (cps == NULL) {
        err = WP_ERR_NO_MEMORY;
        goto done;
    }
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
    /* utf8proc allocates with malloc and has no free of its own; the
       caller frees its result with free (utf8proc.h, utf8proc_map). */
    free(cps);
    wp_buf_free(&tmp);
    return err;
}
