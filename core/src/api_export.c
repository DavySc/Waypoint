/* core/src/api_export.c: wp_export_text of waypoint.h (section 12). */
#include "core.h"
#include "export.h"
#include "ui.h"

const char *wp_export_text(wp_core *core, size_t *len)
{
    wp_store *store = &core->store;
    bool go = false;
    *len = 0;
    /* As wp_screen_now: false `go` after an exit status, out of memory, or
       a cache that cannot be read. */
    (void)wp_ui_begin(core, &go);
    if (!go)
        return NULL;
    bool ok = false;
    (void)wp_ui_items(core, &ok); /* ok only with WP_ERR_OK */
    if (!ok)
        return NULL;
    /* 12.1: no edit, no field, nothing shown: only the items are read. */
    wp_arena_reset(store->arena);
    wp_buf_clear(&core->exported);
    wp_err e = wp_export_build(&core->items, store->arena, &core->exported);
    wp_arena_reset(store->arena);
    if (e != WP_ERR_OK)
        return NULL;
    *len = core->exported.len;
    return (const char *)core->exported.data;
}
