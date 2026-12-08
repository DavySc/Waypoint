/* Checks of WO-1.14 (core/src/numfield.h) against harness/vectors numfield.tsv. */
// covers: 0.7
#include "numfield.h"
#include "vec.h"

int main(int argc, char **argv)
{
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "numfield.tsv"));
    while (vec_next(&v)) {
        size_t len;
        uint8_t *in = vec_bytes(&v, 1, &len);
        const char *want = vec_str(&v, 2);
        if (strcmp(want, "-") == 0)
            want = "";
        char out[5];
        memset(out, 'x', sizeof out);
        wp_numfield_filter(in, len, out);
        vec_check(memchr(out, '\0', sizeof out) != NULL && strcmp(out, want) == 0, &v, "0.7",
                  "content \"%.5s\", want \"%s\"", out, want);
        int value = -1;
        bool has = wp_numfield_value(out, &value);
        if (strcmp(vec_str(&v, 3), "-") == 0)
            vec_check(!has, &v, "0.7", "an empty field has a value");
        else
            vec_check(has && value == (int)vec_int(&v, 3), &v, "0.7", "value %d, want %s", value,
                      vec_str(&v, 3));
        free(in);
    }
    return vec_done("numfield");
}
