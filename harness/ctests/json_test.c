/* Checks of WO-1.06 (core/src/json.h) against harness/vectors json.tsv:
   validity, every node's kind, raw span, decoded string and count; deep
   nesting without recursion; out of memory. */
// covers: 0.6, 1.3
#include "buf.h"
#include "json.h"
#include "vec.h"

static void dump(const wp_json_doc *doc, size_t node, wp_buf *out);

static void add(wp_buf *out, const char *s)
{
    if (wp_buf_append_str(out, s) != WP_ERR_OK)
        vec_die("out of memory");
}

static void dump_node(const wp_json_doc *doc, size_t i, wp_buf *out)
{
    const wp_json_node *n = &doc->nodes[i];
    static const char kinds[] = "zftnsao";
    char head[64];
    snprintf(head, sizeof head, "%s%c%zu+%zu", out->len ? "," : "", kinds[n->kind], n->raw.off,
             n->raw.len);
    add(out, head);
    if (n->kind == WP_JSON_STRING) {
        add(out, "=");
        for (size_t k = 0; k < n->text.len; k++) {
            char h[3];
            snprintf(h, sizeof h, "%02x", doc->strings[n->text.off + k]);
            add(out, h);
        }
    } else if (n->kind == WP_JSON_ARRAY || n->kind == WP_JSON_OBJECT) {
        snprintf(head, sizeof head, "#%zu", n->count);
        add(out, head);
    }
}

/* Preorder, iteratively: the check itself must not recurse on deep input. */
static void dump(const wp_json_doc *doc, size_t root, wp_buf *out)
{
    size_t *stack = malloc(sizeof(size_t) * (doc->node_count + 1));
    if (!stack)
        vec_die("out of memory");
    size_t top = 0;
    stack[top++] = root;
    while (top) {
        size_t i = stack[--top];
        dump_node(doc, i, out);
        const wp_json_node *n = &doc->nodes[i];
        if (n->kind != WP_JSON_ARRAY && n->kind != WP_JSON_OBJECT)
            continue;
        /* Push children in reverse: collect them first. */
        size_t first = top;
        for (size_t c = n->first; c != WP_JSON_NONE; c = doc->nodes[c].next)
            stack[top++] = c;
        for (size_t a = first, z = top; a + 1 < z; a++, z--) {
            size_t t = stack[a];
            stack[a] = stack[z - 1];
            stack[z - 1] = t;
        }
    }
    free(stack);
}

int main(int argc, char **argv)
{
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    wp_buf out;
    wp_buf_init(&out);
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "json.tsv"));
    while (vec_next(&v)) {
        size_t len;
        uint8_t *in = vec_bytes(&v, 1, &len);
        bool want = vec_int(&v, 2) == 1;
        wp_json_doc doc;
        bool valid = !want;
        wp_arena_reset(arena);
        wp_err e = wp_json_parse(in, len, arena, &valid, &doc);
        vec_check(e == WP_ERR_OK, &v, "1.3 b", "error %d", (int)e);
        vec_check(valid == want, &v, "1.3 b", "valid %d, want %d", valid, want);
        if (e == WP_ERR_OK && valid && want) {
            vec_check(doc.input == in, &v, "1.3 b", "doc.input is not the input");
            wp_buf_clear(&out);
            dump(&doc, 0, &out);
            if (wp_buf_terminate(&out) != WP_ERR_OK)
                vec_die("out of memory");
            vec_check(strcmp((const char *)out.data, vec_str(&v, 3)) == 0, &v, "0.6",
                      "nodes %s, want %s", (const char *)out.data, vec_str(&v, 3));
        }
        free(in);
    }

    /* MEM-2: 100,000 nested arrays parse; one more '[' than ']' does not. */
    size_t depth = 100000;
    uint8_t *deep = malloc(2 * depth + 1);
    if (!deep)
        vec_die("out of memory");
    memset(deep, '[', depth);
    memset(deep + depth, ']', depth);
    wp_json_doc doc;
    bool valid = false;
    wp_arena_reset(arena);
    vec_check(wp_json_parse(deep, 2 * depth, arena, &valid, &doc) == WP_ERR_OK && valid &&
                  doc.node_count == depth,
              NULL, "1.3 b", "100,000 nested arrays");
    deep[2 * depth - 1] = '[';
    wp_arena_reset(arena);
    vec_check(wp_json_parse(deep, 2 * depth, arena, &valid, &doc) == WP_ERR_OK && !valid, NULL,
              "1.3 b", "unbalanced deep arrays accepted");
    free(deep);

    /* CONV-4: out of memory is an error, never "invalid". */
    static const uint8_t big[] = "[{\"a\":[1,2,3,\"xyz\"],\"b\":{\"c\":null}},\"long string "
                                 "that needs some room in the arena\"]";
    for (long k = 0; k < 6; k++) {
        wp_arena *fresh = NULL;
        if (wp_arena_new(&fresh) != WP_ERR_OK)
            vec_die("out of memory");
        wp_buf_fail_after(k);
        valid = false;
        wp_err e = wp_json_parse(big, sizeof big - 1, fresh, &valid, &doc);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK ? valid : e == WP_ERR_NO_MEMORY, NULL, "CONV-4",
                  "out of memory at allocation %ld gave error %d valid %d", k, (int)e, valid);
        wp_arena_free(fresh);
    }

    wp_buf_free(&out);
    wp_arena_free(arena);
    return vec_done("json");
}
