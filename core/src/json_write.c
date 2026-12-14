#include "json_write.h"

#include <string.h>

#include "buf.h"
#include "err.h"
#include "json.h"

/* Object values of section 2, with their member names in section 2 order
   (1.12 step 4). */
typedef struct json_template {
    const char *const *names;
    size_t count;
} json_template;

static const char *const json_place_names[] = {"day", "part", "start", "at"};
static const char *const json_seg_names[] = {"task", "by", "start", "end"};
static const char *const json_typed_names[] = {"task", "by", "start", "end", "typed"}; /* 2.3 */
static const char *const json_run_names[] = {"task", "start"};

static const json_template json_templates[] = {
    {json_place_names, sizeof json_place_names / sizeof json_place_names[0]},
    {json_seg_names, sizeof json_seg_names / sizeof json_seg_names[0]},
    {json_typed_names, sizeof json_typed_names / sizeof json_typed_names[0]},
    {json_run_names, sizeof json_run_names / sizeof json_run_names[0]},
};

/* One pending step of the walk over the node tree.  The steps live on a
   wp_buf used as a stack, so the walk needs no recursion. */
typedef enum json_step_kind {
    STEP_VALUE,  /* write the value at node */
    STEP_ARRAY,  /* write the next element, or the close, from node on */
    STEP_OBJECT, /* write the next member, or the close, from name node on */
    STEP_SECTION /* write the next member of section 2 object node */
} json_step_kind;

typedef struct json_step {
    json_step_kind kind;
    size_t node; /* the value, the next element or name, or the object */
    size_t tmpl; /* STEP_SECTION: index into json_templates */
    size_t k;    /* STEP_SECTION: next name of the template */
    bool first;  /* no member written yet */
} json_step;

static wp_err json_push(wp_buf *stack, json_step s)
{
    return wp_buf_append(stack, &s, sizeof s);
}

/* The bytes of a span of `base`; NULL when the span is empty, so that
   an empty span never forms a pointer past a NULL base. */
static const uint8_t *json_span_at(const uint8_t *base, wp_span sp)
{
    return sp.len ? base + sp.off : NULL;
}

/* Writes a string with quotes.  Only `"`, `\` and code points below
   U+0020 are escaped (1.12 step 4). */
static wp_err json_write_escaped(wp_buf *out, const uint8_t *s, size_t len)
{
    static const char hex[] = "0123456789abcdef";
    wp_err e = wp_buf_append_byte(out, '"');
    for (size_t i = 0; e == WP_ERR_OK && i < len; i++) {
        uint8_t c = s[i];
        if (c == '"' || c == '\\') {
            uint8_t pair[2] = {'\\', c};
            e = wp_buf_append(out, pair, sizeof pair);
        } else if (c < 0x20) {
            uint8_t esc[6] = {'\\', 'u', '0', '0', (uint8_t)hex[c >> 4], (uint8_t)hex[c & 0x0Fu]};
            e = wp_buf_append(out, esc, sizeof esc);
        } else {
            e = wp_buf_append_byte(out, c);
        }
    }
    if (e == WP_ERR_OK)
        e = wp_buf_append_byte(out, '"');
    return e;
}

static wp_err json_write_name(wp_buf *out, const wp_json_doc *doc, size_t name)
{
    const wp_json_node *nd = &doc->nodes[name];
    return json_write_escaped(out, json_span_at(doc->strings, nd->text), nd->text.len);
}

static bool json_name_is(const wp_json_doc *doc, size_t name, const char *key)
{
    const wp_json_node *nd = &doc->nodes[name];
    size_t len = strlen(key);
    return nd->text.len == len && memcmp(doc->strings + nd->text.off, key, len) == 0;
}

/* The next member name after the member whose name node is `name`. */
static size_t json_next_name(const wp_json_doc *doc, size_t name)
{
    size_t value = doc->nodes[name].next;
    return value == WP_JSON_NONE ? WP_JSON_NONE : doc->nodes[value].next;
}

/* The member of object `obj` whose name is `key`, or WP_JSON_NONE. */
static size_t json_find_member(const wp_json_doc *doc, size_t obj, const char *key)
{
    for (size_t m = doc->nodes[obj].first; m != WP_JSON_NONE; m = json_next_name(doc, m))
        if (json_name_is(doc, m, key))
            return m;
    return WP_JSON_NONE;
}

/* True when the object's member names are exactly those of one template:
   same count, and every member name is in the template (names are unique,
   the parser refuses duplicates). */
static bool json_section_of(const wp_json_doc *doc, size_t obj, size_t *tmpl)
{
    const wp_json_node *nd = &doc->nodes[obj];
    for (size_t t = 0; t < sizeof json_templates / sizeof json_templates[0]; t++) {
        if (json_templates[t].count != nd->count)
            continue;
        bool all = true;
        for (size_t m = nd->first; all && m != WP_JSON_NONE; m = json_next_name(doc, m)) {
            all = false;
            for (size_t k = 0; !all && k < json_templates[t].count; k++)
                all = json_name_is(doc, m, json_templates[t].names[k]);
        }
        if (all) {
            *tmpl = t;
            return true;
        }
    }
    return false;
}

/* Writes the value at `idx`; containers push their members onto the stack. */
static wp_err json_write_value(wp_buf *out, wp_buf *stack, const wp_json_doc *doc, size_t idx)
{
    const wp_json_node *nd = &doc->nodes[idx];
    wp_err e;
    switch (nd->kind) {
    case WP_JSON_NULL:
        return wp_buf_append(out, "null", 4);
    case WP_JSON_FALSE:
        return wp_buf_append(out, "false", 5);
    case WP_JSON_TRUE:
        return wp_buf_append(out, "true", 4);
    case WP_JSON_NUMBER:
        return wp_buf_append(out, doc->input + nd->raw.off, nd->raw.len);
    case WP_JSON_STRING:
        return json_write_escaped(out, json_span_at(doc->strings, nd->text), nd->text.len);
    case WP_JSON_ARRAY:
        e = wp_buf_append_byte(out, '[');
        if (e != WP_ERR_OK)
            return e;
        return json_push(stack, (json_step){STEP_ARRAY, nd->first, 0, 0, true});
    case WP_JSON_OBJECT: {
        size_t tmpl;
        e = wp_buf_append_byte(out, '{');
        if (e != WP_ERR_OK)
            return e;
        if (json_section_of(doc, idx, &tmpl))
            return json_push(stack, (json_step){STEP_SECTION, idx, tmpl, 0, true});
        return json_push(stack, (json_step){STEP_OBJECT, nd->first, 0, 0, true});
    }
    }
    WP_ASSERT(0);
    return WP_ERR_OK;
}

static wp_err json_next_element(wp_buf *out, wp_buf *stack, const wp_json_doc *doc, json_step s)
{
    if (s.node == WP_JSON_NONE)
        return wp_buf_append_byte(out, ']');
    if (!s.first) {
        wp_err e = wp_buf_append_byte(out, ',');
        if (e != WP_ERR_OK)
            return e;
    }
    wp_err e = json_push(stack, (json_step){STEP_ARRAY, doc->nodes[s.node].next, 0, 0, false});
    if (e != WP_ERR_OK)
        return e;
    return json_push(stack, (json_step){STEP_VALUE, s.node, 0, 0, false});
}

static wp_err json_next_member(wp_buf *out, wp_buf *stack, const wp_json_doc *doc, json_step s)
{
    if (s.node == WP_JSON_NONE)
        return wp_buf_append_byte(out, '}');
    if (!s.first) {
        wp_err e = wp_buf_append_byte(out, ',');
        if (e != WP_ERR_OK)
            return e;
    }
    size_t value = doc->nodes[s.node].next;
    wp_err e = json_write_name(out, doc, s.node);
    if (e == WP_ERR_OK)
        e = wp_buf_append_byte(out, ':');
    if (e != WP_ERR_OK)
        return e;
    e = json_push(stack, (json_step){STEP_OBJECT, json_next_name(doc, s.node), 0, 0, false});
    if (e != WP_ERR_OK)
        return e;
    return json_push(stack, (json_step){STEP_VALUE, value, 0, 0, false});
}

static wp_err json_next_section_member(wp_buf *out, wp_buf *stack, const wp_json_doc *doc,
                                       json_step s)
{
    const json_template *t = &json_templates[s.tmpl];
    if (s.k == t->count)
        return wp_buf_append_byte(out, '}');
    if (!s.first) {
        wp_err e = wp_buf_append_byte(out, ',');
        if (e != WP_ERR_OK)
            return e;
    }
    size_t name = json_find_member(doc, s.node, t->names[s.k]);
    WP_ASSERT(name != WP_JSON_NONE); /* the object matched the template */
    size_t value = doc->nodes[name].next;
    wp_err e = json_write_name(out, doc, name);
    if (e == WP_ERR_OK)
        e = wp_buf_append_byte(out, ':');
    if (e != WP_ERR_OK)
        return e;
    e = json_push(stack, (json_step){STEP_SECTION, s.node, s.tmpl, s.k + 1, false});
    if (e != WP_ERR_OK)
        return e;
    return json_push(stack, (json_step){STEP_VALUE, value, 0, 0, false});
}

static wp_err json_walk(wp_buf *out, wp_buf *stack, const wp_json_doc *doc)
{
    while (stack->len > 0) {
        json_step s;
        stack->len -= sizeof s;
        memcpy(&s, stack->data + stack->len, sizeof s);
        wp_err e;
        switch (s.kind) {
        case STEP_VALUE:
            e = json_write_value(out, stack, doc, s.node);
            break;
        case STEP_ARRAY:
            e = json_next_element(out, stack, doc, s);
            break;
        case STEP_OBJECT:
            e = json_next_member(out, stack, doc, s);
            break;
        case STEP_SECTION:
        default:
            e = json_next_section_member(out, stack, doc, s);
            break;
        }
        if (e != WP_ERR_OK)
            return e;
    }
    return WP_ERR_OK;
}

wp_err wp_json_write_string(wp_buf *out, const uint8_t *s, size_t len)
{
    size_t start = out->len;
    wp_err e = json_write_escaped(out, s, len);
    if (e != WP_ERR_OK)
        out->len = start;
    return e;
}

wp_err wp_json_write_int(wp_buf *out, int64_t v)
{
    char text[21]; /* "-9223372036854775808" is 20 bytes */
    size_t p = sizeof text;
    uint64_t mag = v < 0 ? (uint64_t)0 - (uint64_t)v : (uint64_t)v;
    do {
        text[--p] = (char)('0' + (int)(mag % 10u));
        mag /= 10u;
    } while (mag != 0);
    if (v < 0)
        text[--p] = '-';
    /* One append, so a failure leaves out as it was. */
    return wp_buf_append(out, text + p, sizeof text - p);
}

wp_err wp_json_write_node(wp_buf *out, const wp_json_doc *doc, size_t node)
{
    WP_ASSERT(node < doc->node_count);
    size_t start = out->len;
    wp_buf stack;
    wp_buf_init(&stack);
    wp_err e = json_push(&stack, (json_step){STEP_VALUE, node, 0, 0, false});
    if (e == WP_ERR_OK)
        e = json_walk(out, &stack, doc);
    if (e != WP_ERR_OK)
        out->len = start;
    wp_buf_free(&stack);
    return e;
}
