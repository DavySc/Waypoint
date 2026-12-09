/* H18 (docs/PLAN.md, "Quality evidence"): libFuzzer target for value validation (1.6 and
   section 2).  The input is split as
       byte 0      the item kind (mod the number of kinds)
       byte 1      n, the field name's length (cut to what is left)
       n bytes     the field name, arbitrary bytes
       the rest    a JSON text, arbitrary bytes
   each part copied into a buffer of exactly its size (STYLE.md TEST-3).  Any text that parses is
   asked wp_values_allowed for its root and, if it is an array or object, for every node; the
   field also gets wp_values_default and wp_values_icon_index.  Checks:
     - a field section 2 does not list for that kind has no default and allows nothing (1.6);
     - a default, when there is one, is a JSON text (some defaults, such as a segment's null,
       are not allowed values: the effective value of 1.6 then is the default itself);
     - wp_values_int agrees with 0.6: true only for a NUMBER node. */
// covers: 1.6
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "buf.h"
#include "id.h"
#include "json.h"
#include "values.h"

static void fail(const char *what)
{
    fprintf(stderr, "fuzz_values: %s\n", what);
    abort();
}

static uint8_t *copy(const uint8_t *data, size_t size)
{
    uint8_t *p = malloc(size ? size : 1);
    if (p && size)
        memcpy(p, data, size);
    return p;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 2)
        return 0;
    static const wp_kind kinds[] = {WP_KIND_OTHER, WP_KIND_TASK, WP_KIND_STEP,
                                    WP_KIND_SEGMENT, WP_KIND_RUN, WP_KIND_SETTINGS};
    wp_kind kind = kinds[data[0] % (sizeof kinds / sizeof kinds[0])];
    size_t field_len = data[1];
    if (field_len > size - 2)
        field_len = size - 2;
    size_t json_len = size - 2 - field_len;
    uint8_t *field = copy(data + 2, field_len);
    uint8_t *json = copy(data + 2 + field_len, json_len);
    wp_arena *arena = NULL;
    if (!field || !json || wp_arena_new(&arena) != WP_ERR_OK)
        goto done;

    (void)wp_values_icon_index(field, field_len);
    const char *def = wp_values_default(kind, field, field_len);
    if (def) {
        /* The default's own text, exactly sized, must parse. */
        size_t dl = strlen(def);
        uint8_t *dt = copy((const uint8_t *)def, dl);
        bool valid = false;
        wp_json_doc doc;
        if (dt && wp_json_parse(dt, dl, arena, &valid, &doc) == WP_ERR_OK) {
            if (!valid)
                fail("a default of section 2 is not a JSON text");
            (void)wp_values_allowed(kind, field, field_len, &doc, 0);
        }
        free(dt);
        wp_arena_reset(arena);
    }

    bool valid = false;
    wp_json_doc doc;
    if (wp_json_parse(json, json_len, arena, &valid, &doc) == WP_ERR_OK && valid) {
        for (size_t node = 0; node < doc.node_count; node++) {
            bool allowed = wp_values_allowed(kind, field, field_len, &doc, node);
            if (allowed && !def)
                fail("a field with no default (not in section 2) allows a value (1.6)");
            int64_t v = -1;
            if (wp_values_int(&doc, node, &v) && doc.nodes[node].kind != WP_JSON_NUMBER)
                fail("wp_values_int took a node that is not a number (0.6)");
        }
    }
done:
    wp_arena_free(arena);
    free(field);
    free(json);
    return 0;
}
