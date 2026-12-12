/* Checks of WO-1.02 (core/src/buf.h, err.h): growth, failure without
   change, zero lengths, arena alignment and reuse.  No rule of SPEC.md:
   STYLE MEM-1, MEM-2, MEM-6, MEM-7, CONV-4, CONV-5. */
#include <stddef.h>

#include "buf.h"
#include "vec.h"

static void growth(void)
{
    wp_buf b;
    wp_buf_init(&b);
    vec_check(b.len == 0 && b.cap == 0, NULL, "MEM-7", "init allocates");
    /* MEM-6: no bytes from NULL is allowed and changes nothing. */
    vec_check(wp_buf_append(&b, NULL, 0) == WP_ERR_OK && b.len == 0, NULL, "MEM-6",
              "append of 0 bytes from NULL");
    uint8_t chunk[1000];
    for (size_t i = 0; i < sizeof chunk; i++)
        chunk[i] = (uint8_t)(i * 7);
    size_t total = 0;
    while (total < (size_t)1 << 20) {
        size_t n = (total % 997) + 1;
        if (wp_buf_append(&b, chunk, n) != WP_ERR_OK)
            vec_die("out of memory");
        total += n;
    }
    vec_check(b.len == total && b.cap >= b.len, NULL, "MEM-2", "len %zu, want %zu", b.len, total);
    size_t at = 0, n = 1;
    bool same = true;
    while (at < total) {
        size_t k = n < total - at ? n : total - at;
        same = same && memcmp(b.data + at, chunk, k) == 0;
        at += n;
        n = (at % 997) + 1;
    }
    vec_check(same, NULL, "MEM-2", "bytes changed while growing");
    size_t cap = b.cap;
    wp_buf_clear(&b);
    vec_check(b.len == 0 && b.cap == cap, NULL, "MEM-7", "clear gave back memory");
    vec_check(wp_buf_append_byte(&b, 'a') == WP_ERR_OK &&
                  wp_buf_append_str(&b, "bc") == WP_ERR_OK && wp_buf_terminate(&b) == WP_ERR_OK,
              NULL, "CONV-4", "small appends");
    vec_check(b.len == 3 && memcmp(b.data, "abc", 4) == 0, NULL, "CONV-5", "terminate");
    wp_buf_free(&b);
    wp_buf_free(&b); /* after free the buffer is initialised and empty again */
}

static void failures(void)
{
    /* Each of the first allocations of a growing buffer made to fail in
       turn: the buffer is unchanged.  Growth doubles (MEM-2), so 1 MiB
       takes about 15 allocations; k stays below that. */
    for (long k = 0; k < 10; k++) {
        wp_buf b;
        wp_buf_init(&b);
        bool seen_failure = false;
        uint8_t chunk[1000];
        memset(chunk, 'x', sizeof chunk);
        wp_buf_fail_after(k);
        while (b.len < (size_t)1 << 20) {
            uint8_t *data = b.data;
            size_t len = b.len, cap = b.cap;
            wp_err e = wp_buf_append(&b, chunk, sizeof chunk);
            if (e != WP_ERR_OK) {
                seen_failure = true;
                vec_check(e == WP_ERR_NO_MEMORY, NULL, "CONV-4", "error %d", (int)e);
                vec_check(b.data == data && b.len == len && b.cap == cap, NULL, "CONV-4",
                          "failed append changed the buffer (k=%ld)", k);
                break;
            }
        }
        wp_buf_fail_after(-1);
        vec_check(seen_failure, NULL, "CONV-4", "fail hook %ld never fired", k);
        wp_buf_free(&b);
    }
    {
        wp_arena *a = NULL;
        wp_buf_fail_after(0);
        wp_err e = wp_arena_new(&a);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_NO_MEMORY && a == NULL, NULL, "CONV-4",
                  "wp_arena_new does not report a failed allocation");
        wp_arena_free(a);
    }

    /* MEM-2: a size that would overflow is refused, not wrapped. */
    wp_buf b;
    wp_buf_init(&b);
    if (wp_buf_append(&b, "x", 1) != WP_ERR_OK)
        vec_die("out of memory");
    vec_check(wp_buf_reserve(&b, SIZE_MAX) == WP_ERR_NO_MEMORY && b.len == 1, NULL, "MEM-2",
              "reserve of SIZE_MAX");
    vec_check(wp_buf_reserve(&b, SIZE_MAX - 1) == WP_ERR_NO_MEMORY, NULL, "MEM-2",
              "reserve of SIZE_MAX - 1");
    wp_buf_free(&b);
    /* wp_buf_terminate needs one byte past len: with the buffer full and the allocation failing it
       reports the error and leaves the buffer as it was. */
    wp_buf full;
    wp_buf_init(&full);
    if (wp_buf_reserve(&full, 64) != WP_ERR_OK)
        vec_die("out of memory");
    uint8_t fill[64];
    memset(fill, 'f', sizeof fill);
    if (wp_buf_append(&full, fill, sizeof fill) != WP_ERR_OK)
        vec_die("out of memory");
    uint8_t *data = full.data;
    wp_buf_fail_after(0);
    wp_err te = wp_buf_terminate(&full);
    wp_buf_fail_after(-1);
    vec_check(te == WP_ERR_NO_MEMORY && full.len == 64 && full.cap == 64 && full.data == data, NULL,
              "CONV-4", "terminate of a full buffer under a failing allocation");
    wp_buf_free(&full);
}

/* The strictest alignment a C11 object can need (max_align_t is missing
   from some C runtimes). */
typedef union strictest {
    long double ld;
    long long ll;
    double d;
    void *p;
    void (*fp)(void);
} strictest;

static void arena(void)
{
    wp_arena *a = NULL;
    if (wp_arena_new(&a) != WP_ERR_OK || !a)
        vec_die("out of memory");
    void *zero = wp_arena_alloc(a, 0);
    vec_check(zero != NULL, NULL, "CONV-5", "alloc of 0 gave NULL");
    for (size_t size = 1; size < 70000; size = size * 3 + 1) {
        unsigned char *p = wp_arena_alloc(a, size);
        vec_check(p != NULL, NULL, "CONV-5", "alloc %zu", size);
        if (!p)
            break;
        vec_check((uintptr_t)p % _Alignof(strictest) == 0, NULL, "CONV-5", "alignment of %zu",
                  size);
        memset(p, 0xab, size); /* ASan reports an overflow here */
    }
    unsigned char *big = wp_arena_alloc(a, (size_t)4 << 20);
    vec_check(big != NULL, NULL, "CONV-5", "large alloc");
    if (big)
        memset(big, 1, (size_t)4 << 20);
    vec_check(wp_arena_alloc(a, SIZE_MAX) == NULL, NULL, "MEM-2", "alloc of SIZE_MAX");
    /* Small enough to be rounded, too big to add the block header to. */
    vec_check(wp_arena_alloc(a, SIZE_MAX - sizeof(strictest)) == NULL, NULL, "MEM-2",
              "alloc that cannot hold a block header");
    wp_arena_reset(a);
    for (int i = 0; i < 1000; i++) {
        char *p = wp_arena_alloc(a, 100);
        if (p)
            memset(p, i & 0xff, 100);
    }
    wp_buf_fail_after(0);
    wp_arena_reset(a);
    /* MEM-7: after a reset, earlier blocks are reused without allocating. */
    vec_check(wp_arena_alloc(a, 100) != NULL, NULL, "MEM-7", "reset did not keep its blocks");
    wp_buf_fail_after(-1);
    wp_arena_free(a);
    wp_arena_free(NULL);
    wp_arena_reset(NULL); /* accepts NULL like free */
    wp_buf_free(NULL);    /* accepts NULL */
}

int main(void)
{
    growth();
    failures();
    arena();
    return vec_done("buf");
}
