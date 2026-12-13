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

    /* Inputs cut inside an escape, and the byte order mark tests (RFC 8259: no BOM; \u escapes
       need four hex digits; a high surrogate needs a following low one). */
    static const struct {
        const char *text;
        size_t len;
        bool valid;
    } cases[] = {
        {"\"ab\\", 4, false},              /* backslash is the last byte */
        {"\"\\u12", 5, false},             /* \u cut after two digits */
        {"\"\\u12\"", 6, false},           /* the closing quote is not a hex digit */
        {"\"\\u0041\"", 8, true},          /* a whole escape */
        {"\"\\uD800\\uE000\"", 14, false}, /* high surrogate, then a code point above DFFF */
        {"\"\\uD800\\uDC00\"", 14, true},  /* a surrogate pair */
        {"\"\\uD800\\u0041\"", 14, false}, /* high surrogate, then a code point below DC00 */
        {"\xEF\xBB\xBF[]", 5, false},      /* byte order mark */
        {"\xEF\xBB\x41[]", 5, false},      /* EF BB but not BF */
        {"\xEF\xBC\x80", 3, false},        /* EF, then not BB */
        {"\xEF\xBB", 2, false},            /* too short for a mark */
        {"[\"\xEF\xBB\xBF\"]", 7, true},   /* U+FEFF inside a string is just text */
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        uint8_t *exact = malloc(cases[i].len);
        if (!exact)
            vec_die("out of memory");
        memcpy(exact, cases[i].text, cases[i].len);
        valid = !cases[i].valid;
        wp_arena_reset(arena);
        wp_err pe = wp_json_parse(exact, cases[i].len, arena, &valid, &doc);
        vec_check(pe == WP_ERR_OK && valid == cases[i].valid, NULL, "1.3 b",
                  "case %zu: error %d valid %d, want %d", i, (int)pe, valid, cases[i].valid);
        free(exact);
    }

    /* CONV-4: the nodes fit in the arena's block but the decoded text does not: the second
       allocation of the arena fails, and that is out of memory, not "invalid".  Every allocation
       failing in turn reaches the others. */
    static const uint8_t str[] = "\"abc\"";
    bool all_ok = false;
    for (long k = 0; k < 12 && !all_ok; k++) {
        wp_arena *fresh = NULL;
        if (wp_arena_new(&fresh) != WP_ERR_OK)
            vec_die("out of memory");
        /* Leave exactly room for one node (rounded to 16) in the first block. */
        if (!wp_arena_alloc(fresh, 65536 - ((sizeof(wp_json_node) + 15) / 16 * 16)))
            vec_die("out of memory");
        wp_buf_fail_after(k);
        valid = false;
        wp_err e = wp_json_parse(str, sizeof str - 1, fresh, &valid, &doc);
        wp_buf_fail_after(-1);
        if (e == WP_ERR_OK) {
            all_ok = true;
            vec_check(valid && doc.node_count == 1 && doc.nodes[0].text.len == 3 &&
                          memcmp(doc.strings, "abc", 3) == 0,
                      NULL, "0.6", "string parsed after %ld passing allocations", k);
        } else {
            vec_check(e == WP_ERR_NO_MEMORY, NULL, "CONV-4", "allocation %ld: error %d", k, (int)e);
        }
        wp_arena_free(fresh);
    }
    vec_check(all_ok, NULL, "CONV-4", "the string never parsed");

    wp_buf_free(&out);
    wp_arena_free(arena);
    return vec_done("json");
}
