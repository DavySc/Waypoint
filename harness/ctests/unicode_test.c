/* Check of core/src/unicode.c (docs/PLAN.md H3): White_Space for every
   code point, against the reference model's set. */
// covers: 0.5
#include "unicode.h"
#include "vec.h"

int main(int argc, char **argv)
{
    static bool white[0x110000];
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "unicode.tsv"));
    while (vec_next(&v))
        white[vec_int(&v, 1)] = true;
    for (uint32_t cp = 0; cp < 0x110000; cp++)
        vec_check(wp_unicode_is_white_space(cp) == white[cp], NULL, "0.5", "U+%04lX",
                  (unsigned long)cp);
    vec_check(!wp_unicode_is_white_space(0x110000) && !wp_unicode_is_white_space(0xFFFFFFFFu), NULL,
              "0.5", "beyond U+10FFFF");
    return vec_done("unicode");
}
