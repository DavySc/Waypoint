#include "stamp.h"

#include <string.h>

/* Three-way compare of two integers, without subtraction (which can overflow). */
static int cmp_i64(int64_t a, int64_t b)
{
    if (a < b)
        return -1;
    if (a > b)
        return 1;
    return 0;
}

/* SPEC 1.5: by l, then c, then d (as strings). */
int wp_stamp_cmp(const wp_stamp *a, const wp_stamp *b)
{
    int r = cmp_i64(a->l, b->l);
    if (r != 0)
        return r;
    r = cmp_i64(a->c, b->c);
    if (r != 0)
        return r;
    r = strcmp(a->d, b->d);
    return (r < 0) ? -1 : (r > 0) ? 1 : 0;
}

/* SPEC 1.5 and 0.5: then the value bytes, as unsigned bytes; a prefix is
   the smaller.  memcmp is called only with a non-zero length (MEM-6). */
int wp_stamp_entry_cmp(const wp_stamp *a, const uint8_t *va, size_t va_len, const wp_stamp *b,
                       const uint8_t *vb, size_t vb_len)
{
    int r = wp_stamp_cmp(a, b);
    size_t common;

    if (r != 0)
        return r;

    common = (va_len < vb_len) ? va_len : vb_len;
    if (common > 0) {
        r = memcmp(va, vb, common);
        if (r != 0)
            return (r < 0) ? -1 : 1;
    }
    return cmp_i64((int64_t)va_len, (int64_t)vb_len);
}
