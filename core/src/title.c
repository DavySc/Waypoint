#include "title.h"

#include "unicode.h"
#include "utf8.h"

/* SPEC 3.1: a title keeps at most this many characters (code points). */
#define WP_TITLE_MAX_CHARS 200

/* Decode the code point at `p`; a step of at least one byte is always
   returned so that the walk makes progress. */
static size_t title_step(const uint8_t *in, size_t len, size_t p, uint32_t *cp)
{
    size_t n = wp_utf8_decode(in + p, len - p, cp);
    return n == 0 ? 1 : n;
}

wp_err wp_title_clean(wp_buf *out, const uint8_t *in, size_t len)
{
    size_t start = 0;
    size_t end;
    size_t p;
    size_t count = 0;
    uint32_t cp = 0;

    /* Remove white space at the start. */
    while (start < len) {
        size_t n = title_step(in, len, start, &cp);
        if (!wp_unicode_is_white_space(cp))
            break;
        start += n;
    }

    /* Walk at most WP_TITLE_MAX_CHARS characters, remembering where the
       last non-white-space character ends; that is the cleaned end. */
    end = start;
    p = start;
    while (p < len && count < WP_TITLE_MAX_CHARS) {
        size_t n = title_step(in, len, p, &cp);
        p += n;
        count++;
        if (!wp_unicode_is_white_space(cp))
            end = p;
    }

    if (end == start)
        return WP_ERR_OK;
    return wp_buf_append(out, in + start, end - start);
}
