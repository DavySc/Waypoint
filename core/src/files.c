#include "files.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* The most bytes one read of a file asks the host for (1.7: a log is read
   in pieces). */
enum { WP_FILES_READ_MAX = 65536 };

struct wp_files_list_state {
    wp_arena *arena;
    wp_buf *ptrs; /* the `const char *` of each name, in the host's order */
    wp_err err;
};

/* Copies `name` into the arena: the host's string is valid only during
   the callback. */
static void wp_files_list_each(void *arg, const char *name)
{
    struct wp_files_list_state *st = arg;
    size_t len;
    char *copy;

    if (st->err != WP_ERR_OK)
        return;
    len = strlen(name);
    copy = wp_arena_alloc(st->arena, len + 1);
    if (copy == NULL) {
        st->err = WP_ERR_NO_MEMORY;
        return;
    }
    memcpy(copy, name, len + 1);
    st->err = wp_buf_append(st->ptrs, &copy, sizeof copy);
}

wp_err wp_files_list(const wp_folder *f, const char *folder, wp_arena *arena, bool *ok,
                     const char ***names, size_t *count)
{
    wp_err err = WP_ERR_OK;
    wp_buf ptrs;
    struct wp_files_list_state st;
    const char **out;
    bool listed;

    wp_buf_init(&ptrs);
    st.arena = arena;
    st.ptrs = &ptrs;
    st.err = WP_ERR_OK;
    listed = f->list(f->ctx, folder, wp_files_list_each, &st);
    if (st.err != WP_ERR_OK) {
        err = st.err;
        goto done;
    }
    if (!listed) {
        *ok = false;
        goto done;
    }
    out = wp_arena_alloc(arena, ptrs.len);
    if (out == NULL) {
        err = WP_ERR_NO_MEMORY;
        goto done;
    }
    if (ptrs.len > 0)
        memcpy(out, ptrs.data, ptrs.len);
    *names = out;
    *count = ptrs.len / sizeof *out;
    *ok = true;

done:
    wp_buf_free(&ptrs);
    return err;
}

bool wp_files_contains(const char *const *names, size_t count, const char *name)
{
    size_t i;

    for (i = 0; i < count; i++) {
        if (strcmp(names[i], name) == 0)
            return true;
    }
    return false;
}

wp_err wp_files_read_all(const wp_folder *f, const char *folder, const char *name, wp_buf *out,
                         bool *ok)
{
    uint64_t size = 0;
    uint64_t off = 0;
    size_t total;
    size_t kept_len;
    wp_err err;

    if (!f->size(f->ctx, folder, name, &size))
        goto failed;
    if (size > (uint64_t)SIZE_MAX)
        return WP_ERR_NO_MEMORY;
    total = (size_t)size;
    /* Room for the whole file first, so that no read has to grow `out`
       (MEM-1).  Only this file's size is reserved: `out` is cleared for
       it, and put back as it was when memory runs out. */
    kept_len = out->len;
    wp_buf_clear(out);
    err = wp_buf_reserve(out, total);
    if (err != WP_ERR_OK) {
        out->len = kept_len;
        return err;
    }
    /* At least one read, also of 0 bytes: a log that cannot be read is
       found out here (1.10). */
    for (;;) {
        uint64_t rem = size - off;
        size_t want = rem > (uint64_t)WP_FILES_READ_MAX ? WP_FILES_READ_MAX : (size_t)rem;
        size_t got = 0;
        uint8_t spare = 0; /* where a read of 0 bytes goes: `out` may have no memory */

        if (!f->read(f->ctx, folder, name, off, want > 0 ? out->data + out->len : &spare, want,
                     &got) ||
            got > want)
            goto failed;
        out->len += got;
        off += (uint64_t)got;
        if (got < want || off >= size)
            break; /* the file ended: it shrank since its size was taken */
    }
    *ok = true;
    return WP_ERR_OK;

failed:
    wp_buf_clear(out);
    *ok = false;
    return WP_ERR_OK;
}

bool wp_files_append(const wp_folder *f, const char *folder, const char *name, const uint8_t *data,
                     size_t len)
{
    if (!f->append(f->ctx, folder, name, data, len))
        return false;
    if (len == 0)
        return true;
    return f->flush(f->ctx, folder, name);
}

bool wp_files_repair(const wp_folder *f, const char *folder, const char *name)
{
    static const uint8_t newline = '\n';
    uint64_t size = 0;
    uint8_t last = 0;
    size_t got = 0;

    if (!wp_files_append(f, folder, name, &newline, 0))
        return false;
    if (!f->size(f->ctx, folder, name, &size))
        return false;
    if (size == 0)
        return true;
    if (!f->read(f->ctx, folder, name, size - 1, &last, 1, &got))
        return false;
    /* got 0: the file shrank to empty since its size was taken; nothing to
       repair. */
    if (got == 0 || last == '\n')
        return true;
    return wp_files_append(f, folder, name, &newline, 1);
}
