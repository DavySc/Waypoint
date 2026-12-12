/* Checks of WO-1.03 (core/src/utf8.h) against harness/vectors utf8.tsv. */
// covers: 1.3, 0.3
#include "utf8.h"
#include "vec.h"

int main(int argc, char **argv)
{
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "utf8.tsv"));
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        size_t len;
        uint8_t *b = vec_bytes(&v, 1, &len);
        if (strcmp(kind, "decode") == 0) {
            size_t want = (size_t)vec_int(&v, 2);
            uint32_t want_cp = (uint32_t)vec_int(&v, 3);
            uint32_t cp = 0xFFFFFFFFu;
            size_t n = wp_utf8_decode(b, len, &cp);
            vec_check(n == want && (n == 0 || cp == want_cp), &v, "1.3 b",
                      "wp_utf8_decode gave %zu U+%04lX, want %zu U+%04lX", n, (unsigned long)cp,
                      want, (unsigned long)want_cp);
            size_t wwant = (size_t)vec_int(&v, 4);
            uint32_t wwant_cp = (uint32_t)vec_int(&v, 5);
            cp = 0xFFFFFFFFu;
            n = wp_utf8_decode_wtf8(b, len, &cp);
            vec_check(n == wwant && (n == 0 || cp == wwant_cp), &v, "0.3",
                      "wp_utf8_decode_wtf8 gave %zu U+%04lX, want %zu U+%04lX", n,
                      (unsigned long)cp, wwant, (unsigned long)wwant_cp);
            if (want > 0) {
                uint8_t out[4];
                size_t m = wp_utf8_encode(want_cp, out);
                vec_check(m == want && memcmp(out, b, m) == 0, &v, "1.3 b",
                          "wp_utf8_encode(U+%04lX) differs", (unsigned long)want_cp);
            }
        } else if (strcmp(kind, "valid") == 0) {
            bool want = vec_int(&v, 2) == 1;
            vec_check(wp_utf8_valid(b, len) == want, &v, "1.3 b", "wp_utf8_valid gave %d, want %d",
                      !want, want);
        } else {
            vec_die("%s:%ld: unknown vector kind %s", v.path, v.number, kind);
        }
        free(b);
    }
    vec_check(wp_utf8_valid(NULL, 0), NULL, "1.3 b", "no bytes is valid UTF-8");
    uint32_t none = 0xFFFFFFFFu;
    vec_check(wp_utf8_decode(NULL, 0, &none) == 0 && none == 0xFFFFFFFFu, NULL, "1.3 b",
              "no bytes decode to a character");
    vec_check(wp_utf8_decode_wtf8(NULL, 0, &none) == 0 && none == 0xFFFFFFFFu, NULL, "0.3",
              "no bytes decode to a WTF-8 character");
    return vec_done("utf8");
}
