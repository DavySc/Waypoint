#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "buf.h"
#include "err.h"
#include "fmt.h"
#include "timertext.h"

#define WP_TIMERTEXT_MINUTE 60000

/* now - start, wrapping instead of overflowing (no undefined behaviour). */
static int64_t diff_ms(int64_t now, int64_t start)
{
    return (int64_t)((uint64_t)now - (uint64_t)start);
}

/* Appends N as text (0.4) followed by tail. */
static wp_err put_minutes(wp_buf *out, int64_t n, const char *tail)
{
    wp_err e = wp_fmt_minutes(out, n);
    if (e == WP_ERR_OK)
        e = wp_buf_append_str(out, tail);
    return e;
}

int64_t wp_timertext_elapsed(int64_t now, int64_t start)
{
    if (now <= start)
        return 0;
    return (int64_t)(((uint64_t)now - (uint64_t)start) / WP_TIMERTEXT_MINUTE);
}

wp_err wp_timertext_now(wp_buf *out, int len, int64_t elapsed, bool *amber)
{
    size_t start = out->len;
    bool over = false;
    wp_err e = wp_buf_append_str(out, "Now \xc2\xb7 ");
    if (e == WP_ERR_OK) {
        if (len > 0 && elapsed < len)
            e = put_minutes(out, len - elapsed, " left");
        else if (len > 0 && elapsed == len)
            e = wp_buf_append_str(out, "time is up");
        else if (len > 0) {
            over = true;
            e = put_minutes(out, elapsed - len, " over");
        } else
            e = wp_fmt_minutes(out, elapsed);
    }
    if (e != WP_ERR_OK) {
        out->len = start;
        return e;
    }
    *amber = over;
    return WP_ERR_OK;
}

wp_err wp_timertext_display(wp_buf *out, int len, int64_t now, int64_t start)
{
    int64_t gone = diff_ms(now, start);
    int64_t total = (int64_t)len * WP_TIMERTEXT_MINUTE;
    if (len > 0 && total - gone > 0)
        return wp_fmt_timer(out, total - gone);
    return wp_fmt_timer(out, gone > 0 ? gone : 0);
}

wp_err wp_timertext_took(wp_buf *out, int len, int64_t measured)
{
    size_t start = out->len;
    wp_err e = WP_ERR_OK;
    if (len > 0) {
        e = wp_fmt_minutes(out, len);
        if (e == WP_ERR_OK)
            e = wp_buf_append_str(out, " \xc2\xb7 took ");
    } else {
        e = wp_buf_append_str(out, "took ");
    }
    if (e == WP_ERR_OK)
        e = wp_fmt_minutes(out, measured);
    if (e != WP_ERR_OK)
        out->len = start;
    return e;
}
