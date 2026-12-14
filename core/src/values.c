#include "values.h"

#include <string.h>

#include "day.h"
#include "err.h"
#include "id.h"
#include "repeat.h"
#include "stamp.h"
#include "unicode.h"
#include "utf8.h"

#define WP_TITLE_MAX 200
#define WP_MINUTES_MAX 1440
#define WP_BUDGET_DAYS 7

typedef enum value_type {
    VT_ANY_STRING,
    VT_TITLE,
    VT_ICON,
    VT_DAY,
    VT_HEX16,
    VT_TIME,
    VT_TIME_OR_NULL,
    VT_MINUTES, /* 0..1440 */
    VT_TIME_OF_DAY_OR_NULL,
    VT_PART, /* 0..3 */
    VT_PRIO, /* 0..3 */
    VT_BOOL,
    VT_TRUE,   /* true only (2.3: "typed") */
    VT_PLACE,  /* null or object */
    VT_SEG,    /* object */
    VT_RUN,    /* null or object */
    VT_BUDGET, /* array of 7 */
    VT_REPEAT, /* null or object (2.1, 2.7) */
    VT_OCC,    /* null or object (2.1, 2.7) */
    VT_DAY_OR_NULL,
    VT_EVERY,  /* "day", "weekday", "week", "month" */
    VT_TASK_ID /* "t" + 16 hex */
} value_type;

typedef struct member_spec {
    const char *name;
    value_type type;
} member_spec;

typedef struct field_spec {
    const char *name;
    value_type type;
    const char *default_text;
} field_spec;

static const char *const icon_names[] = {"task", "code",  "cards", "ask",  "run",    "home",
                                         "mail", "phone", "shop",  "book", "health", "people"};
_Static_assert(sizeof(icon_names) / sizeof(icon_names[0]) == WP_ICON_COUNT,
               "one icon name per WP_ICON_COUNT");

static const member_spec place_members[] = {
    {"day", VT_DAY}, {"part", VT_PART}, {"start", VT_TIME_OF_DAY_OR_NULL}, {"at", VT_TIME}};
static const member_spec seg_members[] = {{"task", VT_ANY_STRING},
                                          {"by", VT_HEX16},
                                          {"start", VT_TIME},
                                          {"end", VT_TIME},
                                          {"typed", VT_TRUE}};
static const member_spec run_members[] = {{"task", VT_ANY_STRING}, {"start", VT_TIME}};
static const member_spec repeat_members[] = {{"every", VT_EVERY}, {"until", VT_DAY_OR_NULL}};
static const member_spec occ_members[] = {{"task", VT_TASK_ID}, {"day", VT_DAY}};
/* 2.1: a field of a task named by a step id, a step's tick on an occurrence (2.7). */
static const field_spec tick_field = {"", VT_BOOL, "false"};

static const field_spec task_fields[] = {
    {"title", VT_TITLE, "\"\""},   {"created", VT_TIME, "0"},         {"icon", VT_ICON, "\"task\""},
    {"prio", VT_PRIO, "0"},        {"place", VT_PLACE, "null"},       {"pos", VT_TIME, "0"},
    {"len", VT_MINUTES, "0"},      {"done", VT_TIME_OR_NULL, "null"}, {"kept", VT_MINUTES, "0"},
    {"deleted", VT_BOOL, "false"}, {"repeat", VT_REPEAT, "null"},     {"occ", VT_OCC, "null"}};
static const field_spec step_fields[] = {
    {"task", VT_ANY_STRING, "\"\""}, {"title", VT_TITLE, "\"\""}, {"icon", VT_ICON, "\"task\""},
    {"pos", VT_TIME, "0"},           {"done", VT_BOOL, "false"},  {"deleted", VT_BOOL, "false"}};
static const field_spec segment_fields[] = {{"seg", VT_SEG, "null"}};
static const field_spec run_fields[] = {{"run", VT_RUN, "null"}};
static const field_spec settings_fields[] = {
    {"budget", VT_BUDGET, "[480,480,480,480,480,480,480]"}};

typedef struct kind_spec {
    wp_kind kind;
    const field_spec *fields;
    size_t count;
} kind_spec;

#define SPECS(a) a, sizeof(a) / sizeof((a)[0])
static const kind_spec kind_specs[] = {{WP_KIND_TASK, SPECS(task_fields)},
                                       {WP_KIND_STEP, SPECS(step_fields)},
                                       {WP_KIND_SEGMENT, SPECS(segment_fields)},
                                       {WP_KIND_RUN, SPECS(run_fields)},
                                       {WP_KIND_SETTINGS, SPECS(settings_fields)}};

static bool name_is(const char *name, const uint8_t *s, size_t len)
{
    return strlen(name) == len && (len == 0 || memcmp(name, s, len) == 0);
}

static const field_spec *find_field(wp_kind kind, const uint8_t *field, size_t field_len)
{
    if (kind == WP_KIND_TASK && wp_id_kind(field, field_len) == WP_KIND_STEP)
        return &tick_field;
    for (size_t k = 0; k < sizeof(kind_specs) / sizeof(kind_specs[0]); k++) {
        if (kind_specs[k].kind != kind)
            continue;
        for (size_t i = 0; i < kind_specs[k].count; i++) {
            if (name_is(kind_specs[k].fields[i].name, field, field_len))
                return &kind_specs[k].fields[i];
        }
    }
    return NULL;
}

int wp_values_part_of(int start)
{
    if (start < 720)
        return 1;
    if (start < 1080)
        return 2;
    return 3;
}

const char *wp_values_default(wp_kind kind, const uint8_t *field, size_t field_len)
{
    const field_spec *f = find_field(kind, field, field_len);
    return f == NULL ? NULL : f->default_text;
}

/* The one place a number text becomes a value (MEM-4): a non-negative
   integer text (digits only, no sign, fraction or exponent) below `limit`. */
static bool number_value(const wp_json_doc *doc, size_t node, uint64_t limit, uint64_t *out)
{
    const wp_json_node *n = &doc->nodes[node];
    if (n->kind != WP_JSON_NUMBER || n->text.len == 0 || n->text.len > 16)
        return false;
    const uint8_t *t = doc->input + n->text.off;
    uint64_t v = 0;
    for (size_t i = 0; i < n->text.len; i++) {
        if (t[i] < '0' || t[i] > '9')
            return false;
        v = v * 10 + (uint64_t)(t[i] - '0');
    }
    if (v >= limit)
        return false;
    *out = v;
    return true;
}

static const uint8_t *string_bytes(const wp_json_doc *doc, size_t node, size_t *len)
{
    const wp_json_node *n = &doc->nodes[node];
    if (n->kind != WP_JSON_STRING)
        return NULL;
    *len = n->text.len;
    return doc->strings + n->text.off;
}

static bool title_allowed(const uint8_t *s, size_t len)
{
    size_t chars = 0;
    size_t pos = 0;
    uint32_t first = 0, last = 0;
    while (pos < len) {
        uint32_t cp;
        size_t n = wp_utf8_decode_wtf8(s + pos, len - pos, &cp);
        if (n == 0)
            return false;
        if (chars == 0)
            first = cp;
        last = cp;
        chars++;
        if (chars > WP_TITLE_MAX)
            return false;
        pos += n;
    }
    return chars >= 1 && !wp_unicode_is_white_space(first) && !wp_unicode_is_white_space(last);
}

static bool value_ok(value_type type, const wp_json_doc *doc, size_t node);

/* An object with exactly the members of `spec`, each allowed.  The
   member values are left in `values` (indexed like spec). */
static bool object_ok(const member_spec *spec, size_t count, const wp_json_doc *doc, size_t node,
                      size_t values[])
{
    const wp_json_node *o = &doc->nodes[node];
    if (o->kind != WP_JSON_OBJECT || o->count != count)
        return false;
    bool seen[5] = {false, false, false, false, false};
    size_t name = o->first;
    for (size_t m = 0; m < count; m++) {
        if (name == WP_JSON_NONE)
            return false;
        size_t len;
        const uint8_t *s = string_bytes(doc, name, &len);
        size_t value = doc->nodes[name].next;
        if (s == NULL || value == WP_JSON_NONE)
            return false;
        size_t i = 0;
        while (i < count && !name_is(spec[i].name, s, len))
            i++;
        if (i == count || seen[i])
            return false;
        seen[i] = true;
        values[i] = value;
        if (!value_ok(spec[i].type, doc, value))
            return false;
        name = doc->nodes[value].next;
    }
    return true;
}

static bool place_ok(const wp_json_doc *doc, size_t node)
{
    size_t v[4];
    if (!object_ok(place_members, 4, doc, node, v))
        return false;
    uint64_t part, start;
    if (!number_value(doc, v[1], 4, &part))
        return false;
    if (doc->nodes[v[2]].kind == WP_JSON_NULL)
        return true;
    return number_value(doc, v[2], WP_MINUTES_MAX, &start) &&
           (uint64_t)wp_values_part_of((int)start) == part;
}

static bool seg_ok(const wp_json_doc *doc, size_t node)
{
    /* 2.3: the four members, or the same with a fifth, "typed": true (6.6). */
    size_t v[5];
    const size_t count =
        doc->nodes[node].kind == WP_JSON_OBJECT && doc->nodes[node].count == 5 ? 5 : 4;
    if (!object_ok(seg_members, count, doc, node, v))
        return false;
    uint64_t start, end;
    return number_value(doc, v[2], (uint64_t)WP_INT_LIMIT, &start) &&
           number_value(doc, v[3], (uint64_t)WP_INT_LIMIT, &end) && end > start;
}

static bool budget_ok(const wp_json_doc *doc, size_t node)
{
    const wp_json_node *a = &doc->nodes[node];
    if (a->kind != WP_JSON_ARRAY || a->count != WP_BUDGET_DAYS)
        return false;
    size_t e = a->first;
    for (size_t i = 0; i < WP_BUDGET_DAYS; i++) {
        uint64_t v;
        if (e == WP_JSON_NONE || !number_value(doc, e, WP_MINUTES_MAX + 1, &v))
            return false;
        e = doc->nodes[e].next;
    }
    return true;
}

static bool value_ok(value_type type, const wp_json_doc *doc, size_t node)
{
    const wp_json_node *n = &doc->nodes[node];
    uint64_t v;
    size_t len = 0;
    const uint8_t *s;
    switch (type) {
    case VT_ANY_STRING:
        return n->kind == WP_JSON_STRING;
    case VT_TITLE:
        s = string_bytes(doc, node, &len);
        return s != NULL && title_allowed(s, len);
    case VT_ICON:
        s = string_bytes(doc, node, &len);
        return s != NULL && wp_values_icon_index(s, len) >= 0;
    case VT_DAY:
        s = string_bytes(doc, node, &len);
        if (s == NULL)
            return false;
        {
            wp_date d;
            return wp_day_parse(s, len, &d);
        }
    case VT_HEX16:
        s = string_bytes(doc, node, &len);
        return s != NULL && wp_id_is_hex16(s, len);
    case VT_TIME:
        return number_value(doc, node, (uint64_t)WP_INT_LIMIT, &v);
    case VT_TIME_OR_NULL:
        return n->kind == WP_JSON_NULL || number_value(doc, node, (uint64_t)WP_INT_LIMIT, &v);
    case VT_MINUTES:
        return number_value(doc, node, WP_MINUTES_MAX + 1, &v);
    case VT_TIME_OF_DAY_OR_NULL:
        return n->kind == WP_JSON_NULL || number_value(doc, node, WP_MINUTES_MAX, &v);
    case VT_PART:
    case VT_PRIO:
        return number_value(doc, node, 4, &v);
    case VT_BOOL:
        return n->kind == WP_JSON_TRUE || n->kind == WP_JSON_FALSE;
    case VT_TRUE:
        return n->kind == WP_JSON_TRUE;
    case VT_PLACE:
        return n->kind == WP_JSON_NULL || place_ok(doc, node);
    case VT_SEG:
        return seg_ok(doc, node);
    case VT_RUN: {
        size_t vals[2];
        return n->kind == WP_JSON_NULL || object_ok(run_members, 2, doc, node, vals);
    }
    case VT_BUDGET:
        return budget_ok(doc, node);
    case VT_REPEAT: {
        size_t vals[2];
        return n->kind == WP_JSON_NULL || object_ok(repeat_members, 2, doc, node, vals);
    }
    case VT_OCC: {
        size_t vals[2];
        return n->kind == WP_JSON_NULL || object_ok(occ_members, 2, doc, node, vals);
    }
    case VT_DAY_OR_NULL:
        return n->kind == WP_JSON_NULL || value_ok(VT_DAY, doc, node);
    case VT_EVERY:
        s = string_bytes(doc, node, &len);
        return s != NULL && wp_repeat_every_of(s, len) != WP_REPEAT_NEVER;
    case VT_TASK_ID:
        s = string_bytes(doc, node, &len);
        return s != NULL && wp_id_kind(s, len) == WP_KIND_TASK;
    }
    return false;
}

bool wp_values_allowed(wp_kind kind, const uint8_t *field, size_t field_len, const wp_json_doc *doc,
                       size_t node)
{
    const field_spec *f = find_field(kind, field, field_len);
    return f != NULL && value_ok(f->type, doc, node);
}

const char *wp_values_icon_name(int index)
{
    WP_ASSERT(index >= 0 && index < WP_ICON_COUNT);
    return icon_names[index];
}

int wp_values_icon_index(const uint8_t *name, size_t len)
{
    for (int i = 0; i < WP_ICON_COUNT; i++) {
        if (name_is(icon_names[i], name, len))
            return i;
    }
    return -1;
}

bool wp_values_int(const wp_json_doc *doc, size_t node, int64_t *v)
{
    uint64_t u;
    if (!number_value(doc, node, (uint64_t)WP_INT_LIMIT, &u))
        return false;
    *v = (int64_t)u;
    return true;
}
