#include "buf.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

enum { WP_BUF_MIN_CAP = 64, WP_ARENA_BLOCK = 65536 };

/* The strictest alignment a C11 object can need. */
/* MSVC's C mode has no max_align_t: take the alignment of a union of the
   widest scalar types instead (a power of two on every compiler). */
typedef union wp_align {
    long double ld;
    long long ll;
    double d;
    void *p;
    void (*fp)(void);
} wp_align;

#define WP_ALIGN (_Alignof(wp_align))

static long g_fail_after = -1;

/* True when the allocation hook says this allocation must fail. */
static bool hook_fails(void)
{
    if (g_fail_after < 0)
        return false;
    if (g_fail_after == 0) {
        g_fail_after = -1;
        return true;
    }
    g_fail_after--;
    return false;
}

void wp_buf_fail_after(long n)
{
    g_fail_after = n;
}

static void *wp_malloc(size_t size)
{
    if (hook_fails())
        return NULL;
    return malloc(size);
}

/* Never called with size 0; on failure the old block stays valid. */
static void *wp_realloc(void *p, size_t size)
{
    if (hook_fails())
        return NULL;
    return realloc(p, size);
}

void wp_buf_init(wp_buf *b)
{
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

void wp_buf_free(wp_buf *b)
{
    if (!b)
        return;
    free(b->data);
    wp_buf_init(b);
}

void wp_buf_clear(wp_buf *b)
{
    b->len = 0;
}

wp_err wp_buf_reserve(wp_buf *b, size_t extra)
{
    if (extra > SIZE_MAX - b->len)
        return WP_ERR_NO_MEMORY;
    size_t need = b->len + extra;
    if (need <= b->cap)
        return WP_ERR_OK;
    size_t cap = b->cap < WP_BUF_MIN_CAP ? WP_BUF_MIN_CAP : b->cap;
    while (cap < need) {
        if (cap > SIZE_MAX / 2)
            return WP_ERR_NO_MEMORY;
        cap *= 2;
    }
    uint8_t *p = wp_realloc(b->data, cap);
    if (!p)
        return WP_ERR_NO_MEMORY;
    b->data = p;
    b->cap = cap;
    return WP_ERR_OK;
}

wp_err wp_buf_append(wp_buf *b, const void *data, size_t len)
{
    if (len == 0)
        return WP_ERR_OK;
    WP_ASSERT(data != NULL);
    wp_err e = wp_buf_reserve(b, len);
    if (e != WP_ERR_OK)
        return e;
    memcpy(b->data + b->len, data, len);
    b->len += len;
    return WP_ERR_OK;
}

wp_err wp_buf_append_byte(wp_buf *b, uint8_t byte)
{
    return wp_buf_append(b, &byte, 1);
}

wp_err wp_buf_append_str(wp_buf *b, const char *s)
{
    WP_ASSERT(s != NULL);
    return wp_buf_append(b, s, strlen(s));
}

wp_err wp_buf_terminate(wp_buf *b)
{
    wp_err e = wp_buf_reserve(b, 1);
    if (e != WP_ERR_OK)
        return e;
    b->data[b->len] = 0;
    return WP_ERR_OK;
}

typedef struct wp_block {
    struct wp_block *next;
    size_t cap;
    size_t used;
} wp_block;

#define WP_BLOCK_HDR ((sizeof(wp_block) + WP_ALIGN - 1) / WP_ALIGN * WP_ALIGN)

struct wp_arena {
    wp_block *head, *tail, *cur;
};

wp_err wp_arena_new(wp_arena **a)
{
    wp_arena *n = wp_malloc(sizeof *n);
    if (!n)
        return WP_ERR_NO_MEMORY;
    n->head = NULL;
    n->tail = NULL;
    n->cur = NULL;
    *a = n;
    return WP_ERR_OK;
}

void wp_arena_free(wp_arena *a)
{
    if (!a)
        return;
    wp_block *blk = a->head;
    while (blk) {
        wp_block *next = blk->next;
        free(blk);
        blk = next;
    }
    free(a);
}

void wp_arena_reset(wp_arena *a)
{
    if (!a)
        return;
    for (wp_block *blk = a->head; blk; blk = blk->next)
        blk->used = 0;
    a->cur = a->head;
}

static wp_block *block_new(size_t cap)
{
    if (cap > SIZE_MAX - WP_BLOCK_HDR)
        return NULL;
    wp_block *blk = wp_malloc(WP_BLOCK_HDR + cap);
    if (!blk)
        return NULL;
    blk->next = NULL;
    blk->cap = cap;
    blk->used = 0;
    return blk;
}

void *wp_arena_alloc(wp_arena *a, size_t size)
{
    if (size > SIZE_MAX - WP_ALIGN)
        return NULL;
    size_t rounded = (size + WP_ALIGN - 1) / WP_ALIGN * WP_ALIGN;
    if (rounded == 0)
        rounded = WP_ALIGN;
    while (a->cur && rounded > a->cur->cap - a->cur->used)
        a->cur = a->cur->next;
    if (!a->cur) {
        wp_block *blk = block_new(rounded > WP_ARENA_BLOCK ? rounded : WP_ARENA_BLOCK);
        if (!blk)
            return NULL;
        if (a->tail)
            a->tail->next = blk;
        else
            a->head = blk;
        a->tail = blk;
        a->cur = blk;
    }
    void *p = (uint8_t *)a->cur + WP_BLOCK_HDR + a->cur->used;
    a->cur->used += rounded;
    return p;
}
