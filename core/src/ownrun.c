#include "ownrun.h"

#include <string.h>

#include "effective.h"
#include "err.h"
#include "json.h"
#include "values.h"

/* The value node of member `name` of the object `node`, or WP_JSON_NONE. */
static size_t wp_ownrun_member(const wp_json_doc *doc, size_t node, const char *name)
{
    size_t key = doc->nodes[node].first;
    while (key != WP_JSON_NONE) {
        const wp_span text = doc->nodes[key].text;
        const size_t value = doc->nodes[key].next;
        if (text.len == strlen(name) && memcmp(doc->strings + text.off, name, text.len) == 0)
            return value;
        key = doc->nodes[value].next;
    }
    return WP_JSON_NONE;
}

/* The decoded string of `node` copied into `arena`; an empty string points
   to a static "" and allocates nothing (MEM-6). */
static wp_err wp_ownrun_copy(const wp_json_doc *doc, size_t node, wp_arena *arena,
                             const uint8_t **out, size_t *out_len)
{
    const wp_span text = doc->nodes[node].text;
    if (text.len == 0) {
        *out = (const uint8_t *)"";
        *out_len = 0;
        return WP_ERR_OK;
    }
    uint8_t *p = wp_arena_alloc(arena, text.len);
    if (p == NULL)
        return WP_ERR_NO_MEMORY;
    memcpy(p, doc->strings + text.off, text.len);
    *out = p;
    *out_len = text.len;
    return WP_ERR_OK;
}

wp_err wp_ownrun_get(wp_store *store, wp_arena *arena, bool *running, const uint8_t **task,
                     size_t *task_len, int64_t *start)
{
    if (store->cache == NULL)
        return WP_ERR_CACHE;
    uint8_t item[17]; /* "r" + the 16 characters of the install id; not NUL-terminated */
    item[0] = 'r';
    memcpy(item + 1, store->install_id, 16);

    const uint8_t *json = NULL;
    size_t json_len = 0;
    wp_err err = wp_effective_value(store->cache, item, sizeof item, (const uint8_t *)"run", 3,
                                    arena, &json, &json_len);
    if (err != WP_ERR_OK)
        return err;
    /* `run` is a field of version 1, so it always has a value (its default at least). */
    WP_ASSERT(json != NULL);

    wp_json_doc doc;
    bool valid = false;
    err = wp_json_parse(json, json_len, arena, &valid, &doc);
    if (err != WP_ERR_OK)
        return err;
    WP_ASSERT(valid);

    if (doc.nodes[0].kind == WP_JSON_NULL) {
        *running = false;
        return WP_ERR_OK;
    }
    /* The effective value is allowed (2.4): an object with `task` and `start`. */
    const size_t task_node = wp_ownrun_member(&doc, 0, "task");
    const size_t start_node = wp_ownrun_member(&doc, 0, "start");
    WP_ASSERT(task_node != WP_JSON_NONE && start_node != WP_JSON_NONE);
    int64_t when = 0;
    const bool is_int = wp_values_int(&doc, start_node, &when);
    WP_ASSERT(is_int);

    const uint8_t *text = NULL;
    size_t text_len = 0;
    err = wp_ownrun_copy(&doc, task_node, arena, &text, &text_len);
    if (err != WP_ERR_OK)
        return err;
    *task = text;
    *task_len = text_len;
    *start = when;
    *running = true;
    return WP_ERR_OK;
}
