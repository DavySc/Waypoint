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
        vec_check(wp_json_equal(&da, 0, &db, 0) == want, &v, "0.6", "a = b gave %d, want %d", !want,
                  want);
        vec_check(wp_json_equal(&db, 0, &da, 0) == want, &v, "0.6", "b = a gave %d, want %d", !want,
                  want);
        vec_check(wp_json_equal(&da, 0, &da, 0), &v, "0.6", "a value is not equal to itself");
        free(a);
        free(b);
    }
    wp_arena_free(arena);
    return vec_done("json_equal");
}
