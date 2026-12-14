/* Checks of WO-6.01 (core/src/usually.h) against harness/vectors usually.tsv. */
// covers: 8.3, 8.4
#include "buf.h"
#include "usually.h"
#include "vec.h"
#include "vec_buf.h"

static wp_usually_note_kind kind_of(const vec_file *v, const char *s)
{
    if (strcmp(s, "none") == 0)
        return WP_USUALLY_NOTE_NONE;
    if (strcmp(s, "guess") == 0)
        return WP_USUALLY_NOTE_GUESS;
    if (strcmp(s, "amber") == 0)
        return WP_USUALLY_NOTE_AMBER;
    if (strcmp(s, "grey") == 0)
        return WP_USUALLY_NOTE_GREY;
    vec_die("%s:%ld: unknown note kind %s", v->path, v->number, s);
}

int main(int argc, char **argv)
{
    long notes = 0;
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "usually.tsv"));
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        if (strcmp(kind, "round") == 0) {
            const int64_t s[3] = {vec_int(&v, 1), vec_int(&v, 2), vec_int(&v, 3)};
            int got = wp_usually_round(s, 3);
            vec_check(got == vec_int(&v, 4), &v, "8.3",
                      "round(%lld, %lld, %lld) gave %d, want %lld", vec_int(&v, 1), vec_int(&v, 2),
                      vec_int(&v, 3), got, vec_int(&v, 4));
        } else if (strcmp(kind, "round2") == 0) { /* 8.3: m the greater of two */
            const int64_t s[3] = {vec_int(&v, 1), vec_int(&v, 2), 0};
            int got = wp_usually_round(s, 2);
            vec_check(got == vec_int(&v, 3), &v, "8.3", "round(%lld, %lld) gave %d, want %lld",
                      vec_int(&v, 1), vec_int(&v, 2), got, vec_int(&v, 3));
        } else if (strcmp(kind, "note") == 0) {
            int len = (int)vec_int(&v, 1), kept = (int)vec_int(&v, 2), u = (int)vec_int(&v, 4);
            bool has = vec_int(&v, 3) != 0;
            wp_usually_note_kind want = kind_of(&v, vec_str(&v, 5));
            wp_usually_note_kind got = wp_usually_note(len, kept, has, u);
            vec_check(got == want, &v, "8.4",
                      "note(len %d, kept %d, has %d, U %d) gave %d, want %s", len, kept, has, u,
                      (int)got, vec_str(&v, 5));
            const char *text = strcmp(vec_str(&v, 6), "-") == 0 ? "" : vec_str(&v, 6);
            /* Every room from 0 to the text's length, the allocation failing:
               either it fit, or out is unchanged (CONV-4). */
            size_t n = strlen(text);
            bool every_room = notes++ % 37 == 0;
            for (size_t room = every_room ? 0 : n; room <= n + 1; room++) {
                wp_buf b;
                vec_buf_room(&b, room);
                wp_buf_fail_after(0);
                wp_err e = wp_usually_note_text(&b, want, u);
                wp_buf_fail_after(-1);
                if (e == WP_ERR_OK)
                    vec_check(vec_buf_is(&b, text), &v, "8.4",
                              "note text for %s, U %d is wrong (want \"%s\")", vec_str(&v, 5), u,
                              text);
                else
                    vec_check(e == WP_ERR_NO_MEMORY && vec_buf_is(&b, ""), &v, "8.4",
                              "a failed note text left out changed (room %zu)", room);
                wp_buf_free(&b);
            }
            wp_buf b;
            vec_buf_room(&b, 0);
            vec_check(wp_usually_note_text(&b, want, u) == WP_ERR_OK && vec_buf_is(&b, text), &v,
                      "8.4", "note text for %s, U %d is wrong (want \"%s\")", vec_str(&v, 5), u,
                      text);
            wp_buf_free(&b);
        } else {
            vec_die("%s:%ld: unknown vector kind %s", v.path, v.number, kind);
        }
    }
    /* The median of three samples whichever one it is (8.3): a first sample between the other two
       with the third lower than it (and the reverse), so the middle one is neither a nor b. */
    {
        const int64_t up[3] = {100, 130, 60};
        const int64_t down[3] = {130, 60, 100};
        const int64_t low[3] = {60, 130, 100};
        const int64_t mid[3] = {100, 60, 130};
        vec_check(wp_usually_round(up, 3) == 100 && wp_usually_round(down, 3) == 100 &&
                      wp_usually_round(low, 3) == 100 && wp_usually_round(mid, 3) == 100,
                  NULL, "8.3", "the median of three samples is wrong");
        /* Two samples (8.3): the greater, in either order; neither the lesser nor the mean. */
        const int64_t two[3] = {30, 100, 0}, owt[3] = {100, 30, 0};
        vec_check(wp_usually_round(two, 2) == 100 && wp_usually_round(owt, 2) == 100, NULL, "8.3",
                  "the usual of two samples is not the greater");
    }
    return vec_done("usually");
}
