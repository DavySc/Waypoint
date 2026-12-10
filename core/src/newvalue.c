#include "newvalue.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "buf.h"
#include "day.h"
#include "err.h"
#include "json_write.h"
#include "stamp.h"  /* WP_INT_LIMIT: 2^53 */
#include "values.h" /* wp_values_part_of */

int wp_newvalue_minutes(int64_t minutes)
{
    if (minutes < 0)
        return 0;
    if (minutes > 1440)
        return 1440;
    return (int)minutes;
}

void wp_newvalue_put_on_day(const wp_place *place, wp_date day, int part, int64_t now, bool *same,
                            wp_place *out)
{
    if (place->on_day && wp_day_compare(place->day, day) == 0 && place->part == part) {
        *same = true;
        return;
    }
    /* 3.6: the start stays only when its part is the target part. */
    int start = -1;
    if (place->on_day && place->start != -1 && wp_values_part_of(place->start) == part)
        start = place->start;
    *same = false;
    out->on_day = true;
    out->day = day;
    out->part = part;
    out->start = start;
    out->at = now;
}

wp_place wp_newvalue_start(const wp_place *place, int start)
{
    wp_place out = *place;
    out.start = start;
    if (start != -1)
        out.part = wp_values_part_of(start);
    return out;
}

wp_err wp_newvalue_place_json(wp_buf *out, const wp_place *place)
{
    size_t before = out->len;
    wp_err e = WP_ERR_OK;
    if (!place->on_day) {
        e = wp_buf_append_str(out, "null");
    } else {
        char day[11];
        wp_day_format(place->day, day);
        e = wp_buf_append_str(out, "{\"day\":");
        if (e == WP_ERR_OK)
            e = wp_json_write_string(out, (const uint8_t *)day, 10);
        if (e == WP_ERR_OK)
            e = wp_buf_append_str(out, ",\"part\":");
        if (e == WP_ERR_OK)
            e = wp_json_write_int(out, place->part);
        if (e == WP_ERR_OK)
            e = wp_buf_append_str(out, ",\"start\":");
        if (e == WP_ERR_OK)
            e = place->start == -1 ? wp_buf_append_str(out, "null")
                                   : wp_json_write_int(out, place->start);
        if (e == WP_ERR_OK)
            e = wp_buf_append_str(out, ",\"at\":");
        if (e == WP_ERR_OK)
            e = wp_json_write_int(out, place->at);
        if (e == WP_ERR_OK)
            e = wp_buf_append_byte(out, '}');
    }
    if (e != WP_ERR_OK)
        out->len = before; /* CONV-4: out is as it was on entry */
    return e;
}

wp_err wp_newvalue_budget_json(wp_buf *out, const int budget[7])
{
    size_t before = out->len;
    wp_err e = wp_buf_append_byte(out, '[');
    for (size_t i = 0; e == WP_ERR_OK && i < 7; i++) {
        if (i > 0)
            e = wp_buf_append_byte(out, ',');
        if (e == WP_ERR_OK)
            e = wp_json_write_int(out, budget[i]);
    }
    if (e == WP_ERR_OK)
        e = wp_buf_append_byte(out, ']');
    if (e != WP_ERR_OK)
        out->len = before; /* CONV-4: out is as it was on entry */
    return e;
}

int64_t wp_newvalue_step_pos(const int64_t *pos, size_t n)
{
    if (n == 0)
        return 1;
    int64_t largest = pos[0];
    for (size_t i = 1; i < n; i++) {
        if (pos[i] > largest)
            largest = pos[i];
    }
    /* 1 + largest, capped at 2^53 - 1; the test avoids overflowing. */
    if (largest >= WP_INT_LIMIT - 1)
        return WP_INT_LIMIT - 1;
    return largest + 1;
}

bool wp_newvalue_step_order(size_t n, size_t from, size_t before, size_t *order)
{
    WP_ASSERT(from < n);
    WP_ASSERT(before <= n);
    /* Remove `from`, insert it before `before` (or at the end). */
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        if (i == before)
            order[k++] = from;
        if (i != from)
            order[k++] = i;
    }
    if (before == n)
        order[k++] = from;
    /* The new order is the old one when every index stayed in place. */
    for (size_t i = 0; i < n; i++) {
        if (order[i] != i)
            return true;
    }
    return false;
}

bool wp_newvalue_hand_order(size_t n, const bool *hand, size_t self, size_t before, size_t *order,
                            size_t *count)
{
    WP_ASSERT(self <= n);
    WP_ASSERT(before <= n);
    /* The task goes after the cards of its hand list shown before `before`. */
    size_t k = 0;
    for (size_t i = 0; i < before; i++) {
        if (i != self && hand[i])
            k++;
    }
    size_t m = 0;
    size_t seen = 0;
    for (size_t i = 0; i < n; i++) {
        if (i == self || !hand[i])
            continue;
        if (seen == k)
            order[m++] = n;
        order[m++] = i;
        seen++;
    }
    if (seen == k)
        order[m++] = n;
    *count = m;
    if (self == n)
        return true;
    /* The old list: the hand cards and the task's own, as shown. */
    size_t j = 0;
    for (size_t i = 0; i < n; i++) {
        if (i != self && !hand[i])
            continue;
        if (order[j++] != (i == self ? n : i))
            return true;
    }
    return false;
}
