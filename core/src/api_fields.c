#include <string.h>

#include "ui.h"

wp_status wp_field_changed(wp_core *core, wp_field field, const char *content, const char *before)
{
    wp_store *store = &core->store;
    if (store->exit != WP_OK)
        return store->exit;
    if (content == NULL || !wp_ui_field_valid(&field))
        return WP_INVALID_ARGUMENT;
    bool go;
    wp_status status = wp_ui_begin(core, &go);
    if (!go)
        return status;
    const wp_field plain = wp_fields_plain(field, &core->ui);
    const size_t len = strlen(content);
    const size_t before_len = before ? strlen(before) : 0;
    bool input = false;
    bool shown = false;
    wp_err e = wp_ui_field_shown(core, plain, &shown);
    if (e != WP_ERR_OK || store->exit != WP_OK)
        return wp_ui_status(core, e);
    e = wp_fields_is_input(&core->fields, plain, (const uint8_t *)content, len, before != NULL,
                           (const uint8_t *)before, before_len, shown, &core->ui, &core->items,
                           store->arena, &input);
    if (e != WP_ERR_OK || !input)
        return wp_ui_status(core, e);
    bool go_on;
    e = wp_ui_action(core, &plain, &go_on);
    if (e != WP_ERR_OK || !go_on)
        return wp_ui_status(core, e);
    e = wp_ui_field_shown(core, plain, &shown);
    if (e != WP_ERR_OK || store->exit != WP_OK)
        return wp_ui_status(core, e);
    if (!store->unavailable && shown)
        e = wp_fields_input(&core->fields, plain, (const uint8_t *)content, len, before != NULL,
                            (const uint8_t *)before, before_len, &core->ui, &core->items,
                            store->arena);
    return wp_ui_status(core, e);
}

wp_status wp_field_enter(wp_core *core, wp_field field)
{
    wp_store *store = &core->store;
    if (store->exit != WP_OK)
        return store->exit;
    if (!wp_ui_field_valid(&field))
        return WP_INVALID_ARGUMENT;
    bool go;
    wp_status status = wp_ui_begin(core, &go);
    if (!go)
        return status;
    const wp_field plain = wp_fields_plain(field, &core->ui);
    bool go_on;
    wp_err e = wp_ui_action(core, &plain, &go_on);
    if (e != WP_ERR_OK || !go_on)
        return wp_ui_status(core, e);
    bool shown = false;
    e = wp_ui_field_shown(core, plain, &shown);
    if (e != WP_ERR_OK || store->unavailable || !shown)
        return wp_ui_status(core, e);
    /* 0.7: Enter in the fields of 6.5 and 6.6 and in the add sheet's length input does
       nothing. */
    if (plain.kind != WP_FIELD_MINUTES_SPENT && plain.kind != WP_FIELD_ADD_LENGTH &&
        plain.kind != WP_FIELD_TYPED_MINUTES) {
        bool stopped;
        e = wp_ui_commit(core, plain, &stopped);
    }
    bool ok; /* nothing follows the refresh */
    wp_err r = wp_ui_refresh(core, &ok);
    return wp_ui_status(core, e != WP_ERR_OK ? e : r);
}
