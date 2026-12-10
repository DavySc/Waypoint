#include "labels.h"

#include <stddef.h>
#include <stdint.h>

#include "buf.h"
#include "err.h"

const char *wp_labels_part(int part)
{
    static const char *const names[4] = {"Anytime", "Morning", "Afternoon", "Evening"};
    WP_ASSERT(part >= 0 && part <= 3);
    return names[part];
}

const char *wp_labels_group(int prio)
{
    static const char *const names[4] = {"No priority", "Low", "Medium", "High"};
    WP_ASSERT(prio >= 0 && prio <= 3);
    return names[prio];
}

const char *wp_labels_done_group(void)
{
    return "Done";
}

const char *wp_labels_priority(int prio)
{
    static const char *const names[4] = {NULL, "Low", "Medium", "High"};
    WP_ASSERT(prio >= 0 && prio <= 3);
    return names[prio];
}

/* Writes v in plain decimal at s[*len..]. */
static void put_decimal(char *s, size_t *len, uint64_t v)
{
    char tmp[24];
    size_t n = 0;
    do {
        tmp[n++] = (char)('0' + (int)(v % 10));
        v /= 10;
    } while (v != 0);
    while (n > 0)
        s[(*len)++] = tmp[--n];
}

wp_err wp_labels_steps(wp_buf *out, size_t done, size_t total)
{
    /* Two decimal size_t values (at most 20 digits each) and the "/". */
    char text[64];
    size_t len = 0;
    put_decimal(text, &len, (uint64_t)done);
    text[len++] = '/';
    put_decimal(text, &len, (uint64_t)total);
    /* One append, so a failed allocation leaves `out` as it was. */
    return wp_buf_append(out, text, len);
}
