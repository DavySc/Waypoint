/* Checks of WO-1.07 (core/src/json_equal.h) against harness/vectors
   json_equal.tsv: equality of two parsed values as 0.6 defines it. */
// covers: 0.6
#include "buf.h"
#include "json.h"
#include "json_equal.h"
#include "vec.h"

static void parse(const uint8_t *in, size_t len, wp_arena *arena, wp_json_doc *doc)
{
    bool valid = false;
    if (wp_json_parse(in, len, arena, &valid, doc) != WP_ERR_OK || !valid)
        vec_die("vector does not parse");
}

static bool equal(const wp_json_doc *a, const wp_json_doc *b)
{
    bool eq = false;
    if (wp_json_equal(a, 0, b, 0, &eq) != WP_ERR_OK)
        vec_die("out of memory");
    return eq;
}

int main(int argc, char **argv)
{
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "json_equal.tsv"));
    while (vec_next(&v)) {
        size_t la, lb;
        uint8_t *a = vec_bytes(&v, 1, &la);
        uint8_t *b = vec_bytes(&v, 2, &lb);
        bool want = vec_int(&v, 3) == 1;
        wp_json_doc da, db;
        wp_arena_reset(arena);
        parse(a, la, arena, &da);
        parse(b, lb, arena, &db);
        vec_check(equal(&da, &db) == want, &v, "0.6", "a = b gave %d, want %d", !want, want);
        vec_check(equal(&db, &da) == want, &v, "0.6", "b = a gave %d, want %d", !want, want);
        vec_check(equal(&da, &da), &v, "0.6", "a value is not equal to itself");
        free(a);
        free(b);
    }
    /* MEM-2: two 100,000-deep arrays compare without deep recursion. */
    size_t depth = 100000;
    uint8_t *deep = malloc(2 * depth);
    if (!deep)
        vec_die("out of memory");
    memset(deep, '[', depth);
    memset(deep + depth, ']', depth);
    wp_json_doc d1, d2;
    wp_arena_reset(arena);
    parse(deep, 2 * depth, arena, &d1);
    parse(deep, 2 * depth, arena, &d2);
    vec_check(equal(&d1, &d2), NULL, "0.6", "100,000-deep arrays differ");
    free(deep);

    /* CONV-4: out of memory is an error, never an answer. */
    static const uint8_t obj[] = "{\"b\":[1,{\"y\":2,\"x\":3}],\"a\":\"s\",\"c\":null}";
    wp_json_doc o1;
    wp_arena_reset(arena);
    parse(obj, sizeof obj - 1, arena, &o1);
    for (long k = 0; k < 6; k++) {
        bool eq = false;
        wp_buf_fail_after(k);
        wp_err e = wp_json_equal(&o1, 0, &o1, 0, &eq);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK ? eq : e == WP_ERR_NO_MEMORY, NULL, "CONV-4",
                  "out of memory at allocation %ld gave error %d", k, (int)e);
    }
    /* Larger values, every allocation failing in turn: the stack and the name lists grow past
       their first blocks, and each growth can fail.  The first run that succeeds says "equal". */
    static const uint8_t big_a[] =
        "{\"a\":[1,2,3,4,5,6,7,8,9,10,11,12],\"b\":2,\"c\":3,\"d\":4,\"e\":5,"
        "\"f\":6,\"g\":7,\"h\":8,\"i\":9,\"j\":10,\"k\":11,\"l\":12}";
    static const uint8_t big_b[] =
        "{\"l\":12,\"k\":11,\"j\":10,\"i\":9,\"h\":8,\"g\":7,\"f\":6,\"e\":5,"
        "\"d\":4,\"c\":3,\"b\":2,\"a\":[1,2,3,4,5,6,7,8,9,10,11,12]}";
    wp_json_doc ba, bb;
    wp_arena_reset(arena);
    parse(big_a, sizeof big_a - 1, arena, &ba);
    parse(big_b, sizeof big_b - 1, arena, &bb);
    bool finished = false;
    for (long k = 0; k < 100 && !finished; k++) {
        bool eq = false;
        wp_buf_fail_after(k);
        wp_err e = wp_json_equal(&ba, 0, &bb, 0, &eq);
        wp_buf_fail_after(-1);
        if (e == WP_ERR_OK) {
            finished = true;
            vec_check(eq, NULL, "0.6", "member order matters after %ld allocations", k);
        } else {
            vec_check(e == WP_ERR_NO_MEMORY, NULL, "CONV-4", "allocation %ld: error %d", k, (int)e);
        }
    }
    vec_check(finished, NULL, "CONV-4", "the comparison never finished");
    wp_arena_free(arena);
    return vec_done("json_equal");
}
