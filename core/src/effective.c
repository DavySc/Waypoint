#include "effective.h"

#include <string.h>

#include "entries.h"
#include "id.h"
#include "json.h"
#include "json_equal.h"
#include "values.h"

/* The stored value text parses; the cache only holds values from valid lines. */
static wp_err parse_stored(const uint8_t *text, size_t len, wp_arena *arena, wp_json_doc *doc)
{
    bool valid = false;
    wp_err err = wp_json_parse(text, len, arena, &valid, doc);
    if (err != WP_ERR_OK)
        return err;
    return valid ? WP_ERR_OK : WP_ERR_CACHE;
}

wp_err wp_effective_value(wp_cache *cache, const uint8_t *item, size_t item_len,
                          const uint8_t *field, size_t field_len, wp_arena *arena,
                          const uint8_t **json, size_t *json_len)
{
    wp_kind kind = wp_id_kind(item, item_len);
    bool found = false;
    wp_stamp stamp;
    const uint8_t *value = NULL;
    size_t value_len = 0;
    wp_err err = wp_entries_get(cache, item, item_len, field, field_len, arena, &found, &stamp,
                                &value, &value_len);
    if (err != WP_ERR_OK)
        return err;
    if (found) {
        wp_json_doc doc;
        err = parse_stored(value, value_len, arena, &doc);
        if (err != WP_ERR_OK)
            return err;
        if (wp_values_allowed(kind, field, field_len, &doc, 0)) {
            *json = value;
            *json_len = value_len;
            return WP_ERR_OK;
        }
    }
    const char *def = wp_values_default(kind, field, field_len);
    if (def == NULL) {
        *json = NULL;
        *json_len = 0;
        return WP_ERR_OK;
    }
    size_t n = strlen(def);
    uint8_t *copy = wp_arena_alloc(arena, n);
    if (copy == NULL)
        return WP_ERR_NO_MEMORY;
    memcpy(copy, def, n);
    *json = copy;
    *json_len = n;
    return WP_ERR_OK;
}

wp_err wp_effective_same(wp_cache *cache, const uint8_t *item, size_t item_len,
                         const uint8_t *field, size_t field_len, const uint8_t *value,
                         size_t value_len, wp_arena *arena, bool *same)
{
    wp_kind kind = wp_id_kind(item, item_len);
    bool found = false;
    wp_stamp stamp;
    const uint8_t *raw = NULL;
    size_t raw_len = 0;
    wp_err err = wp_entries_get(cache, item, item_len, field, field_len, arena, &found, &stamp,
                                &raw, &raw_len);
    if (err != WP_ERR_OK)
        return err;
    if (!found) {
        const char *def = wp_values_default(kind, field, field_len);
        if (def == NULL) {
            *same = false;
            return WP_ERR_OK;
        }
        raw = (const uint8_t *)def;
        raw_len = strlen(def);
    }
    wp_json_doc base_doc;
    err = parse_stored(raw, raw_len, arena, &base_doc);
    if (err != WP_ERR_OK)
        return err;
    bool valid = false;
    wp_json_doc value_doc;
    err = wp_json_parse(value, value_len, arena, &valid, &value_doc);
    if (err != WP_ERR_OK)
        return err;
    if (!valid) {
        *same = false;
        return WP_ERR_OK;
    }
    bool equal = false;
    err = wp_json_equal(&base_doc, 0, &value_doc, 0, &equal);
    if (err != WP_ERR_OK)
        return err;
    *same = equal;
    return WP_ERR_OK;
}
