#include <stddef.h>
#include <stdint.h>

#include "buf.h"
#include "err.h"
#include "fmt.h"

/* Longest text made here: a decimal int64 plus a few words. */
#define WP_FMT_MAX 64

/* Writes v in plain decimal at s[len..]; returns the new length. */
static size_t put_decimal(char *s, size_t len, uint64_t v)
{
    char tmp[24];
    size_t n = 0;
    do {
        tmp[n++] = (char)('0' + (int)(v % 10));
        v /= 10;
    } while (v != 0);
    while (n > 0)
        s[len++] = tmp[--n];
    return len;
}

/* Writes a NUL-free string at s[len..]; returns the new length. */
static size_t put_str(char *s, size_t len, const char *text)
{
    while (*text != '\0')
        s[len++] = *text++;
    return len;
}

/* Writes v as exactly two decimal digits, 0..99. */
static size_t put_two_digits(char *s, size_t len, int v)
{
    s[len++] = (char)('0' + v / 10);
    s[len++] = (char)('0' + v % 10);
    return len;
}

/* Out-of-range input is clamped to the nearest valid value (MEM-4). */
static int clamp_int(int v, int lo, int hi)
{
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

wp_err wp_fmt_minutes(wp_buf *out, int64_t minutes)
{
    char s[WP_FMT_MAX];
    size_t len = 0;
    uint64_t m = (uint64_t)(minutes < 0 ? 0 : minutes); /* MEM-4 */
    if (m < 60) {
        len = put_decimal(s, len, m);
        len = put_str(s, len, " min");
    } else if (m % 60 == 0) {
        len = put_decimal(s, len, m / 60);
        len = put_str(s, len, " h");
    } else {
        len = put_decimal(s, len, m / 60);
        len = put_str(s, len, " h ");
        len = put_decimal(s, len, m % 60);
    }
    return wp_buf_append(out, s, len);
}

wp_err wp_fmt_time_of_day(wp_buf *out, int t)
{
    char s[WP_FMT_MAX];
    size_t len = 0;
    int v = clamp_int(t, 0, 1439);
    len = put_two_digits(s, len, v / 60);
    s[len++] = ':';
    len = put_two_digits(s, len, v % 60);
    return wp_buf_append(out, s, len);
}

wp_err wp_fmt_timer(wp_buf *out, int64_t ms)
{
    char s[WP_FMT_MAX];
    size_t len = 0;
    uint64_t total = (uint64_t)(ms < 0 ? 0 : ms);
    uint64_t secs = total / 1000;
    len = put_decimal(s, len, secs / 60);
    s[len++] = ':';
    len = put_two_digits(s, len, (int)(secs % 60));
    return wp_buf_append(out, s, len);
}

wp_err wp_fmt_damaged(wp_buf *out, int64_t n)
{
    char s[WP_FMT_MAX];
    size_t len = 0;
    if (n == 1) {
        len = put_str(s, len, "1 damaged line skipped");
    } else {
        len = put_decimal(s, len, (uint64_t)(n < 0 ? 0 : n));
        len = put_str(s, len, " damaged lines skipped");
    }
    return wp_buf_append(out, s, len);
}

wp_err wp_fmt_conflicts(wp_buf *out, uint64_t n)
{
    char s[WP_FMT_MAX];
    size_t len = put_decimal(s, 0, n);
    len =
        put_str(s, len, n == 1 ? " conflict copy in the folder" : " conflict copies in the folder");
    return wp_buf_append(out, s, len);
}

wp_err wp_fmt_last_change(wp_buf *out, int64_t l, int64_t start)
{
    char s[WP_FMT_MAX];
    size_t len = put_str(s, 0, "last change ");
    if (l >= start) {
        len = put_str(s, len, "today");
    } else {
        const uint64_t back = (uint64_t)(start - l);
        const uint64_t days = (back + 86399999u) / 86400000u; /* >= 1 */
        if (days == 1) {
            len = put_str(s, len, "yesterday");
        } else {
            len = put_decimal(s, len, days);
            len = put_str(s, len, " days ago");
        }
    }
    return wp_buf_append(out, s, len);
}
