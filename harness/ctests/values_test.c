/* Checks of WO-1.16 (core/src/values.h) against harness/vectors
   values.tsv: allowed values and defaults of section 2, and partOf. */
// covers: 2.1, 2.2, 2.3, 2.4, 2.5
#include "buf.h"
#include "id.h"
#include "json.h"
#include "values.h"
#include "vec.h"

int main(int argc, char **argv)
{
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "values.tsv"));
    while (vec_next(&v)) {
        const char *what = vec_str(&v, 0);
        if (strcmp(what, "part") == 0) {
            int start = (int)vec_int(&v, 1);
            vec_check(wp_values_part_of(start) == (int)vec_int(&v, 2), &v, "2.1", "partOf(%d)",
                      start);
            continue;
        }
        size_t il, fl;
        uint8_t *item = vec_bytes(&v, 1, &il);
        uint8_t *field = vec_bytes(&v, 2, &fl);
        wp_kind kind = wp_id_kind(item, il);
        if (strcmp(what, "default") == 0) {
            const char *got = wp_values_default(kind, field, fl);
            if (strcmp(vec_str(&v, 3), "-") == 0) {
                vec_check(got == NULL, &v, "2", "default for a field section 2 does not list");
            } else {
                size_t wl;
                uint8_t *want = vec_bytes(&v, 3, &wl);
                vec_check(got && strlen(got) == wl && memcmp(got, want, wl) == 0, &v, "2",
                          "default %s", got ? got : "(null)");
                free(want);
            }
        } else {
            size_t len;
            uint8_t *in = vec_bytes(&v, 3, &len);
            bool want = vec_int(&v, 4) == 1;
            wp_json_doc doc;
            bool valid = false;
            wp_arena_reset(arena);
            if (wp_json_parse(in, len, arena, &valid, &doc) != WP_ERR_OK || !valid)
                vec_die("vector does not parse");
            vec_check(wp_values_allowed(kind, field, fl, &doc, 0) == want, &v, "2",
                      "allowed gave %d, want %d", !want, want);
            free(in);
        }
        free(item);
        free(field);
    }
    wp_arena_free(arena);
    return vec_done("values");
}
