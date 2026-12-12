/* Checks of core/src/folds.h (docs/PLAN.md D-S-1): the unfolded cards of 10.7, kept per task in
   memory.  Direct checks, no vectors: none unfolded at first (10.1), unfold and fold any order of
   tasks, the same task twice, an id compared by all its 17 characters, and an allocation that
   fails (nothing changed).  What a card shows and when a control acts are checked in
   screen_test.c and api_ui_test.c on the reference's vectors.
   folds_test VECTOR_DIR */
// covers: 10.1, 10.7
#include "folds.h"
#include "vec.h"

static wp_id task(int n)
{
    wp_id id;
    memset(&id, 0, sizeof id);
    snprintf(id.text, sizeof id.text, "t%016x", (unsigned)n);
    return id;
}

/* The tasks 0..n-1 unfolded exactly as `want` says (bit k: task k). */
static bool exactly(const wp_folds *f, int n, unsigned want)
{
    for (int k = 0; k < n; k++) {
        wp_id id = task(k);
        if (wp_folds_unfolded(f, &id) != ((want >> k) & 1u))
            return false;
    }
    return true;
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    wp_folds f;
    wp_folds_init(&f);
    vec_check(exactly(&f, 12, 0), NULL, "10.1", "a card is unfolded at the start");
    /* Every subset of 12 tasks is reached from the last by one unfold or fold, in a Gray code. */
    unsigned want = 0;
    for (unsigned i = 1; i < 4096; i++) {
        unsigned gray = i ^ (i >> 1);
        unsigned changed = gray ^ want;
        int k = 0;
        while (!((changed >> k) & 1u))
            k++;
        wp_id id = task(k);
        vec_check(wp_folds_set(&f, &id, (gray >> k) & 1u) == WP_ERR_OK, NULL, "10.7", "set failed");
        want = gray;
        vec_check(exactly(&f, 12, want), NULL, "10.7", "after step %u: not %x", i, want);
    }
    /* Twice the same: no change, nothing added. */
    wp_id t3 = task(3);
    wp_folds_set(&f, &t3, true);
    size_t len = f.ids.len;
    vec_check(wp_folds_set(&f, &t3, true) == WP_ERR_OK && f.ids.len == len, NULL, "10.7",
              "unfolded twice");
    wp_folds_set(&f, &t3, false);
    vec_check(wp_folds_set(&f, &t3, false) == WP_ERR_OK && !wp_folds_unfolded(&f, &t3), NULL,
              "10.7", "folded twice");
    /* Another id that shares 16 characters is another task. */
    wp_id near = t3;
    near.text[16] = 'f';
    wp_folds_set(&f, &near, true);
    vec_check(!wp_folds_unfolded(&f, &t3), NULL, "10.7", "a near id unfolds the task");
    wp_folds_free(&f);

    /* An allocation that fails: WP_ERR_NO_MEMORY, nothing changed; then it works. */
    wp_folds g;
    wp_folds_init(&g);
    wp_id t0 = task(0);
    wp_buf_fail_after(0);
    wp_err e = wp_folds_set(&g, &t0, true);
    wp_buf_fail_after(-1);
    vec_check(e == WP_ERR_NO_MEMORY && !wp_folds_unfolded(&g, &t0) && g.ids.len == 0, NULL, "10.7",
              "a failed unfold: error %d", (int)e);
    vec_check(wp_folds_set(&g, &t0, true) == WP_ERR_OK && wp_folds_unfolded(&g, &t0), NULL, "10.7",
              "unfold after the failure");
    wp_folds_free(&g);
    return vec_done("folds");
}
