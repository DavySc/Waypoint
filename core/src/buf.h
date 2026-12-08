#ifndef WP_BUF_H
#define WP_BUF_H

#include <stddef.h>
#include <stdint.h>

#include "err.h"

typedef struct wp_span {
    size_t off, len;
} wp_span;

typedef struct wp_buf {
    uint8_t *data;
    size_t len, cap;
} wp_buf;
void wp_buf_init(wp_buf *b);                    /* empty, no allocation */
void wp_buf_free(wp_buf *b);                    /* accepts an initialised empty buffer */
void wp_buf_clear(wp_buf *b);                   /* len = 0, keeps cap (MEM-7) */
wp_err wp_buf_reserve(wp_buf *b, size_t extra); /* cap >= len + extra */
wp_err wp_buf_append(wp_buf *b, const void *data, size_t len);
wp_err wp_buf_append_byte(wp_buf *b, uint8_t byte);
wp_err wp_buf_append_str(wp_buf *b, const char *s); /* without the NUL */
wp_err wp_buf_terminate(wp_buf *b);                 /* writes a NUL after len, len unchanged */

typedef struct wp_arena wp_arena; /* defined in buf.c */
wp_err wp_arena_new(wp_arena **a);
void wp_arena_free(wp_arena *a);  /* accepts NULL */
void wp_arena_reset(wp_arena *a); /* frees nothing; reuses its blocks */
/* Memory aligned for any type, valid until reset or free. size 0 gives a
   valid non-NULL pointer.  NULL only on out of memory. */
void *wp_arena_alloc(wp_arena *a, size_t size);

/* Allocation hook for tests: the n-th allocation from now fails. */
void wp_buf_fail_after(long n); /* -1: never (default) */

#endif
