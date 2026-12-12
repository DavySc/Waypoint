/* core/src/folds.c: the unfolded cards (10.7). */
#include "folds.h"

#include <stdint.h>
#include <string.h>

/* An id is compared by its 17 characters; the 18th byte is the NUL. */
enum { WP_FOLDS_ID = 17 };

void wp_folds_init(wp_folds *f)
{
    wp_buf_init(&f->ids);
}

void wp_folds_free(wp_folds *f)
{
    wp_buf_free(&f->ids);
}

/* The offset of `task` in f->ids, or SIZE_MAX. */
static size_t folds_find(const wp_folds *f, const wp_id *task)
{
    for (size_t at = 0; at + WP_FOLDS_ID <= f->ids.len; at += WP_FOLDS_ID) {
        if (memcmp(f->ids.data + at, task->text, WP_FOLDS_ID) == 0)
            return at;
    }
    return SIZE_MAX;
}

bool wp_folds_unfolded(const wp_folds *f, const wp_id *task)
{
    return folds_find(f, task) != SIZE_MAX;
}

wp_err wp_folds_set(wp_folds *f, const wp_id *task, bool unfolded)
{
    const size_t at = folds_find(f, task);
    if (unfolded)
        return at == SIZE_MAX ? wp_buf_append(&f->ids, task->text, WP_FOLDS_ID) : WP_ERR_OK;
    if (at != SIZE_MAX) {
        /* The last id takes its place. */
        const size_t last = f->ids.len - WP_FOLDS_ID;
        if (at != last)
            memcpy(f->ids.data + at, f->ids.data + last, WP_FOLDS_ID);
        f->ids.len = last;
    }
    return WP_ERR_OK;
}
