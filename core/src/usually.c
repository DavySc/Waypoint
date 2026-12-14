#include "usually.h"

#include <stdbool.h>
#include <stdint.h>

#include "buf.h"
#include "err.h"
#include "fmt.h"

enum { WP_USUALLY_DAY = 1440, WP_USUALLY_MIN = 5, WP_USUALLY_NEAR = 10 };

int wp_usually_round(const int64_t samples[3], size_t count)
{
    WP_ASSERT(count == 2 || count == 3);
    int64_t a = samples[0], b = samples[1], c = count == 3 ? samples[2] : 0;
    int64_t m = 0;
    if (count == 2) /* the greater of two */
        m = a > b ? a : b;
    else if ((a <= b && b <= c) || (c <= b && b <= a))
        m = b;
    else if ((b <= a && a <= c) || (c <= a && a <= b))
        m = a;
    else
        m = c;
    /* Every m >= 1440 gives 1440, so clamp first: m + 2 cannot overflow. */
    if (m > WP_USUALLY_DAY)
        m = WP_USUALLY_DAY;
    int64_t u = (m + 2) / 5 * 5;
    if (u < WP_USUALLY_MIN)
        u = WP_USUALLY_MIN;
    return (int)u; /* at most (1440 + 2) / 5 * 5 = 1440 */
}

wp_usually_note_kind wp_usually_note(int len, int kept, bool has_usual, int usual)
{
    if (!has_usual) /* "guess" only for a task with a length */
        return len > 0 ? WP_USUALLY_NOTE_GUESS : WP_USUALLY_NOTE_NONE;
    int diff = usual - len;
    if (diff < 0)
        diff = -diff;
    if (diff < WP_USUALLY_NEAR)
        return WP_USUALLY_NOTE_NONE;
    return kept != usual ? WP_USUALLY_NOTE_AMBER : WP_USUALLY_NOTE_GREY;
}

wp_err wp_usually_note_text(wp_buf *out, wp_usually_note_kind kind, int usual)
{
    if (kind == WP_USUALLY_NOTE_NONE)
        return WP_ERR_OK;
    if (kind == WP_USUALLY_NOTE_GUESS)
        return wp_buf_append_str(out, "guess");
    /* On failure, cut the text back so out is as it was on entry (CONV-4). */
    size_t old_len = out->len;
    wp_err e = wp_buf_append_str(out, "usually ");
    if (e == WP_ERR_OK)
        e = wp_fmt_minutes(out, usual);
    if (e != WP_ERR_OK)
        out->len = old_len;
    return e;
}
