/*
 * Out-of-memory checks for functions that append to a wp_buf (CONV-4: on
 * WP_ERR_NO_MEMORY the buffer is as it was).  Not part of the core.
 *
 * vec_buf_room makes a buffer that holds `prefix` bytes '>' and has room
 * for exactly `room` more, so the first append that goes past the room
 * has to allocate; with wp_buf_fail_after(0) that allocation fails.
 * Trying every room from 0 to the length of the expected text fails the
 * call at every point where it can grow the buffer.
 */
#ifndef WP_TEST_VEC_BUF_H
#define WP_TEST_VEC_BUF_H

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "buf.h"
#include "vec.h"

#define VEC_BUF_PREFIX 3

static inline void vec_buf_room(wp_buf *b, size_t room)
{
    wp_buf_init(b);
    b->cap = VEC_BUF_PREFIX + room;
    b->data = malloc(b->cap);
    if (!b->data)
        vec_die("out of memory");
    memset(b->data, '>', VEC_BUF_PREFIX);
    b->len = VEC_BUF_PREFIX;
}

/* True when `b` holds the prefix and then exactly `want` (NUL-terminated). */
static inline bool vec_buf_is(const wp_buf *b, const char *want)
{
    size_t n = strlen(want);
    for (size_t i = 0; i < VEC_BUF_PREFIX; i++)
        if (b->len < VEC_BUF_PREFIX || b->data[i] != '>')
            return false;
    return b->len == VEC_BUF_PREFIX + n &&
           (n == 0 || memcmp(b->data + VEC_BUF_PREFIX, want, n) == 0);
}

#endif
