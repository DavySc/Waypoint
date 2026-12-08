#include "json_equal.h"

#include <string.h>

#include "buf.h"

/* A pair of nodes still to compare: a's node and b's node. */
typedef struct pair {
    size_t a, b;
} pair;

static wp_err push(wp_buf *stack, size_t a, size_t b)
{
    pair p;
    p.a = a;
    p.b = b;
    return wp_buf_append(stack, &p, sizeof p);
}

static pair pop(wp_buf *stack)
{
    pair p;
    stack->len -= sizeof p;
    memcpy(&p, stack->data + stack->len, sizeof p);
    return p;
}

/* Byte spans of the two documents' texts are equal. */
static bool span_equal(const uint8_t *x, wp_span sx, const uint8_t *y, wp_span sy)
{
    if (sx.len != sy.len)
        return false;
    if (sx.len == 0)
        return true;
    return memcmp(x + sx.off, y + sy.off, sx.len) == 0;
}

/* Orders two STRING names of one document by their decoded bytes. */
static int name_cmp(const wp_json_doc *d, size_t x, size_t y)
{
    wp_span sx = d->nodes[x].text;
    wp_span sy = d->nodes[y].text;
    size_t n = sx.len < sy.len ? sx.len : sy.len;
    int c = 0;
    if (n > 0)
        c = memcmp(d->strings + sx.off, d->strings + sy.off, n);
    if (c != 0)
        return c;
    return (sx.len > sy.len) - (sx.len < sy.len);
}

static void sift(const wp_json_doc *d, size_t *a, size_t root, size_t n)
{
    for (;;) {
        size_t child = 2 * root + 1;
        if (child >= n)
            break;
        if (child + 1 < n && name_cmp(d, a[child], a[child + 1]) < 0)
            child++;
        if (name_cmp(d, a[root], a[child]) >= 0)
            break;
        size_t t = a[root];
        a[root] = a[child];
        a[child] = t;
        root = child;
    }
}

/* Heap sort: O(n log n) and no allocation, so an object of any size costs
   the same per member (PERF-2). */
static void sort_names(const wp_json_doc *d, size_t *a, size_t n)
{
    if (n < 2)
        return;
    for (size_t i = n / 2; i-- > 0;)
        sift(d, a, i, n);
    for (size_t end = n - 1; end > 0; end--) {
        size_t t = a[0];
        a[0] = a[end];
        a[end] = t;
        sift(d, a, 0, end);
    }
}

/* Appends the member name nodes of object `obj` to `out`, in member order. */
static wp_err collect_names(const wp_json_doc *d, size_t obj, wp_buf *out)
{
    size_t cur = d->nodes[obj].first;
    while (cur != WP_JSON_NONE) {
        wp_err e = wp_buf_append(out, &cur, sizeof cur);
        if (e != WP_ERR_OK)
            return e;
        /* A name's next is its value; the value's next is the next name. */
        cur = d->nodes[d->nodes[cur].next].next;
    }
    return WP_ERR_OK;
}

static wp_err compare_arrays(const wp_json_doc *a, const wp_json_node *na, const wp_json_doc *b,
                             const wp_json_node *nb, wp_buf *stack, bool *equal)
{
    if (na->count != nb->count) {
        *equal = false;
        return WP_ERR_OK;
    }
    size_t ca = na->first;
    size_t cb = nb->first;
    while (ca != WP_JSON_NONE && cb != WP_JSON_NONE) {
        wp_err e = push(stack, ca, cb);
        if (e != WP_ERR_OK)
            return e;
        ca = a->nodes[ca].next;
        cb = b->nodes[cb].next;
    }
    return WP_ERR_OK;
}

static wp_err compare_objects(const wp_json_doc *a, size_t x, const wp_json_doc *b, size_t y,
                              wp_buf *stack, wp_buf *names_a, wp_buf *names_b, bool *equal)
{
    if (a->nodes[x].count != b->nodes[y].count) {
        *equal = false;
        return WP_ERR_OK;
    }
    wp_buf_clear(names_a);
    wp_buf_clear(names_b);
    wp_err e = collect_names(a, x, names_a);
    if (e != WP_ERR_OK)
        return e;
    e = collect_names(b, y, names_b);
    if (e != WP_ERR_OK)
        return e;

    /* No buffer grows below, so these pointers stay valid. */
    size_t n = names_a->len / sizeof(size_t);
    size_t *sa = (size_t *)(void *)names_a->data;
    size_t *sb = (size_t *)(void *)names_b->data;
    if (names_b->len / sizeof(size_t) != n) {
        *equal = false;
        return WP_ERR_OK;
    }
    sort_names(a, sa, n);
    sort_names(b, sb, n);

    for (size_t i = 0; i < n; i++) {
        const wp_json_node *ka = &a->nodes[sa[i]];
        const wp_json_node *kb = &b->nodes[sb[i]];
        if (!span_equal(a->strings, ka->text, b->strings, kb->text)) {
            *equal = false;
            return WP_ERR_OK;
        }
    }
    for (size_t i = 0; i < n; i++) {
        e = push(stack, a->nodes[sa[i]].next, b->nodes[sb[i]].next);
        if (e != WP_ERR_OK)
            return e;
    }
    return WP_ERR_OK;
}

/* Compares one pair of nodes. Children are pushed on `stack`, not
   recursed into, so nesting depth costs heap, not call stack. */
static wp_err compare(const wp_json_doc *a, size_t x, const wp_json_doc *b, size_t y, wp_buf *stack,
                      wp_buf *names_a, wp_buf *names_b, bool *equal)
{
    const wp_json_node *na = &a->nodes[x];
    const wp_json_node *nb = &b->nodes[y];
    if (na->kind != nb->kind) {
        *equal = false;
        return WP_ERR_OK;
    }
    switch (na->kind) {
    case WP_JSON_NULL:
    case WP_JSON_FALSE:
    case WP_JSON_TRUE:
        return WP_ERR_OK;
    case WP_JSON_NUMBER:
        /* Same characters, so 1 and 1.0 differ (0.6). */
        *equal = span_equal(a->input, na->raw, b->input, nb->raw);
        return WP_ERR_OK;
    case WP_JSON_STRING:
        *equal = span_equal(a->strings, na->text, b->strings, nb->text);
        return WP_ERR_OK;
    case WP_JSON_ARRAY:
        return compare_arrays(a, na, b, nb, stack, equal);
    case WP_JSON_OBJECT:
        return compare_objects(a, x, b, y, stack, names_a, names_b, equal);
    }
    return WP_ERR_OK;
}

wp_err wp_json_equal(const wp_json_doc *a, size_t node_a, const wp_json_doc *b, size_t node_b,
                     bool *result)
{
    wp_buf stack, names_a, names_b;
    bool equal = true;
    wp_buf_init(&stack);
    wp_buf_init(&names_a);
    wp_buf_init(&names_b);

    wp_err err = push(&stack, node_a, node_b);
    while (err == WP_ERR_OK && equal && stack.len > 0) {
        pair p = pop(&stack);
        err = compare(a, p.a, b, p.b, &stack, &names_a, &names_b, &equal);
    }

    wp_buf_free(&stack);
    wp_buf_free(&names_a);
    wp_buf_free(&names_b);
    if (err == WP_ERR_OK)
        *result = equal;
    return err;
}
