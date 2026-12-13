#include "json.h"

#include <string.h>

#include "utf8.h"

typedef struct frame {
    size_t node;        /* the container's node index */
    size_t last;        /* its last child so far, or WP_JSON_NONE */
    size_t names_start; /* objects: where its names begin on the names stack */
    bool is_object;
} frame;

enum { R_OK, R_INVALID, R_NOMEM };

typedef struct parser {
    const uint8_t *in;
    size_t len, pos;
    wp_buf nodes;   /* wp_json_node */
    wp_buf strings; /* decoded bytes */
    wp_buf frames;  /* frame */
    wp_buf names;   /* size_t node indices of the open objects' names */
} parser;

static wp_json_node *node_at(parser *p, size_t i)
{
    return (wp_json_node *)(void *)p->nodes.data + i;
}

static frame *frame_at(parser *p, size_t i)
{
    return (frame *)(void *)p->frames.data + i;
}

static size_t frame_count(const parser *p)
{
    return p->frames.len / sizeof(frame);
}

static void skip_ws(parser *p)
{
    while (p->pos < p->len) {
        uint8_t c = p->in[p->pos];
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r')
            break;
        p->pos++;
    }
}

/* Appends a node and links it into the open container. */
static int add_node(parser *p, wp_json_kind kind, size_t off, size_t len, bool is_name, size_t *idx)
{
    size_t n = p->nodes.len / sizeof(wp_json_node);
    wp_json_node nd;
    nd.kind = kind;
    nd.raw.off = off;
    nd.raw.len = len;
    nd.text.off = 0;
    nd.text.len = 0;
    nd.first = WP_JSON_NONE;
    nd.next = WP_JSON_NONE;
    nd.count = 0;
    size_t fc = frame_count(p);
    if (is_name && wp_buf_reserve(&p->names, sizeof(size_t)) != WP_ERR_OK)
        return R_NOMEM;
    if (wp_buf_append(&p->nodes, &nd, sizeof nd) != WP_ERR_OK)
        return R_NOMEM;
    if (fc) {
        frame *f = frame_at(p, fc - 1);
        if (f->last == WP_JSON_NONE)
            node_at(p, f->node)->first = n;
        else
            node_at(p, f->last)->next = n;
        f->last = n;
        if (!f->is_object || is_name)
            node_at(p, f->node)->count++;
        if (is_name) {
            (void)wp_buf_append(&p->names, &n, sizeof n); /* reserved above */
        }
    }
    *idx = n;
    return R_OK;
}

static int hex4(const uint8_t *s, uint32_t *v)
{
    uint32_t r = 0;
    for (int i = 0; i < 4; i++) {
        uint8_t c = s[i];
        uint32_t d;
        if (c >= '0' && c <= '9')
            d = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f')
            d = (uint32_t)(c - 'a') + 10;
        else if (c >= 'A' && c <= 'F')
            d = (uint32_t)(c - 'A') + 10;
        else
            return 0;
        r = r * 16 + d;
    }
    *v = r;
    return 1;
}

/* p->pos is at the opening quote. */
static int parse_string(parser *p, bool is_name)
{
    size_t start = p->pos, i = start + 1;
    size_t dstart = p->strings.len;
    const uint8_t *in = p->in;
    for (;;) {
        size_t run = i;
        while (i < p->len && in[i] != '"' && in[i] != '\\' && in[i] >= 0x20)
            i++;
        if (i > run && wp_buf_append(&p->strings, in + run, i - run) != WP_ERR_OK)
            return R_NOMEM;
        if (i >= p->len || in[i] < 0x20)
            return R_INVALID;
        if (in[i] == '"')
            break;
        /* backslash */
        if (i + 1 >= p->len)
            return R_INVALID;
        uint8_t e = in[i + 1];
        uint8_t out[4];
        size_t n = 1;
        i += 2;
        switch (e) {
        case '"':
            out[0] = '"';
            break;
        case '\\':
            out[0] = '\\';
            break;
        case '/':
            out[0] = '/';
            break;
        case 'b':
            out[0] = '\b';
            break;
        case 'f':
            out[0] = '\f';
            break;
        case 'n':
            out[0] = '\n';
            break;
        case 'r':
            out[0] = '\r';
            break;
        case 't':
            out[0] = '\t';
            break;
        case 'u': {
            uint32_t cp;
            if (i + 4 > p->len || !hex4(in + i, &cp))
                return R_INVALID;
            i += 4;
            if (cp >= 0xDC00 && cp <= 0xDFFF)
                return R_INVALID;
            if (cp >= 0xD800 && cp <= 0xDBFF) {
                uint32_t lo;
                if (i + 6 > p->len || in[i] != '\\' || in[i + 1] != 'u' || !hex4(in + i + 2, &lo) ||
                    lo < 0xDC00 || lo > 0xDFFF)
                    return R_INVALID;
                i += 6;
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
            }
            n = wp_utf8_encode(cp, out);
            break;
        }
        default:
            return R_INVALID;
        }
        if (wp_buf_append(&p->strings, out, n) != WP_ERR_OK)
            return R_NOMEM;
    }
    i++; /* closing quote */
    size_t idx;
    int r = add_node(p, WP_JSON_STRING, start, i - start, is_name, &idx);
    if (r != R_OK)
        return r;
    node_at(p, idx)->text.off = dstart;
    node_at(p, idx)->text.len = p->strings.len - dstart;
    p->pos = i;
    return R_OK;
}

static size_t digits(const parser *p, size_t i)
{
    while (i < p->len && p->in[i] >= '0' && p->in[i] <= '9')
        i++;
    return i;
}

static int parse_number(parser *p)
{
    size_t start = p->pos, i = start;
    if (i < p->len && p->in[i] == '-')
        i++;
    if (i >= p->len)
        return R_INVALID;
    if (p->in[i] == '0')
        i++;
    else if (p->in[i] >= '1' && p->in[i] <= '9')
        i = digits(p, i);
    else
        return R_INVALID;
    if (i < p->len && p->in[i] == '.') {
        size_t j = digits(p, i + 1);
        if (j == i + 1)
            return R_INVALID;
        i = j;
    }
    if (i < p->len && (p->in[i] == 'e' || p->in[i] == 'E')) {
        size_t j = i + 1;
        if (j < p->len && (p->in[j] == '+' || p->in[j] == '-'))
            j++;
        size_t k = digits(p, j);
        if (k == j)
            return R_INVALID;
        i = k;
    }
    size_t idx;
    int r = add_node(p, WP_JSON_NUMBER, start, i - start, false, &idx);
    if (r != R_OK)
        return r;
    node_at(p, idx)->text = node_at(p, idx)->raw;
    p->pos = i;
    return R_OK;
}

static int parse_literal(parser *p, const char *word, wp_json_kind kind)
{
    size_t n = strlen(word);
    if (p->len - p->pos < n || memcmp(p->in + p->pos, word, n) != 0)
        return R_INVALID;
    size_t idx;
    int r = add_node(p, kind, p->pos, n, false, &idx);
    if (r != R_OK)
        return r;
    p->pos += n;
    return R_OK;
}

/* Order of two name nodes by decoded bytes. */
static int name_cmp(parser *p, size_t a, size_t b)
{
    wp_span x = node_at(p, a)->text, y = node_at(p, b)->text;
    size_t m = x.len < y.len ? x.len : y.len;
    int c = m ? memcmp(p->strings.data + x.off, p->strings.data + y.off, m) : 0;
    if (c)
        return c;
    return x.len < y.len ? -1 : (x.len > y.len ? 1 : 0);
}

static void sift(parser *p, size_t *a, size_t start, size_t n)
{
    size_t root = start;
    for (;;) {
        size_t child = 2 * root + 1;
        if (child >= n)
            return;
        if (child + 1 < n && name_cmp(p, a[child], a[child + 1]) < 0)
            child++;
        if (name_cmp(p, a[root], a[child]) >= 0)
            return;
        size_t t = a[root];
        a[root] = a[child];
        a[child] = t;
        root = child;
    }
}

/* True when two of the sorted names are equal. */
static bool has_duplicate(parser *p, size_t *a, size_t n)
{
    for (size_t i = n / 2; i-- > 0;)
        sift(p, a, i, n);
    for (size_t e = n; e > 1; e--) {
        size_t t = a[0];
        a[0] = a[e - 1];
        a[e - 1] = t;
        sift(p, a, 0, e - 1);
    }
    for (size_t i = 1; i < n; i++)
        if (name_cmp(p, a[i - 1], a[i]) == 0)
            return true;
    return false;
}

/* p->pos is just past the closing bracket. */
static int close_frame(parser *p)
{
    size_t fc = frame_count(p);
    frame f = *frame_at(p, fc - 1);
    wp_json_node *nd = node_at(p, f.node);
    nd->raw.len = p->pos - nd->raw.off;
    if (f.is_object) {
        size_t n = p->names.len / sizeof(size_t) - f.names_start;
        /* MEM-6: an empty object may have no name buffer at all. */
        size_t *names = n ? (size_t *)(void *)p->names.data + f.names_start : NULL;
        if (n > 1 && has_duplicate(p, names, n))
            return R_INVALID;
        p->names.len = f.names_start * sizeof(size_t);
    }
    p->frames.len -= sizeof(frame);
    return R_OK;
}

static int open_container(parser *p, bool is_object)
{
    size_t idx;
    int r = add_node(p, is_object ? WP_JSON_OBJECT : WP_JSON_ARRAY, p->pos, 0, false, &idx);
    if (r != R_OK)
        return r;
    frame f;
    f.node = idx;
    f.last = WP_JSON_NONE;
    f.names_start = p->names.len / sizeof(size_t);
    f.is_object = is_object;
    if (wp_buf_append(&p->frames, &f, sizeof f) != WP_ERR_OK)
        return R_NOMEM;
    p->pos++;
    return R_OK;
}

/* Reads `"name" :` of an object member. */
static int parse_member_head(parser *p)
{
    skip_ws(p);
    if (p->pos >= p->len || p->in[p->pos] != '"')
        return R_INVALID;
    int r = parse_string(p, true);
    if (r != R_OK)
        return r;
    skip_ws(p);
    if (p->pos >= p->len || p->in[p->pos] != ':')
        return R_INVALID;
    p->pos++;
    return R_OK;
}

static int parse_all(parser *p)
{
    int r;
    for (;;) {
        /* A value. */
        skip_ws(p);
        if (p->pos >= p->len)
            return R_INVALID;
        uint8_t c = p->in[p->pos];
        bool done_value = true;
        if (c == '[' || c == '{') {
            bool obj = c == '{';
            r = open_container(p, obj);
            if (r != R_OK)
                return r;
            skip_ws(p);
            if (p->pos < p->len && p->in[p->pos] == (obj ? '}' : ']')) {
                p->pos++;
                r = close_frame(p);
                if (r != R_OK)
                    return r;
            } else {
                if (obj) {
                    r = parse_member_head(p);
                    if (r != R_OK)
                        return r;
                }
                done_value = false;
            }
        } else if (c == '"') {
            r = parse_string(p, false);
        } else if (c == 't') {
            r = parse_literal(p, "true", WP_JSON_TRUE);
        } else if (c == 'f') {
            r = parse_literal(p, "false", WP_JSON_FALSE);
        } else if (c == 'n') {
            r = parse_literal(p, "null", WP_JSON_NULL);
        } else {
            r = parse_number(p);
        }
        if (done_value && c != '[' && c != '{' && r != R_OK)
            return r;
        if (!done_value)
            continue;
        /* After a complete value. */
        for (;;) {
            size_t fc = frame_count(p);
            skip_ws(p);
            if (!fc)
                return p->pos == p->len ? R_OK : R_INVALID;
            if (p->pos >= p->len)
                return R_INVALID;
            bool obj = frame_at(p, fc - 1)->is_object;
            c = p->in[p->pos];
            if (c == ',') {
                p->pos++;
                if (obj) {
                    r = parse_member_head(p);
                    if (r != R_OK)
                        return r;
                }
                break;
            }
            if (c == (obj ? '}' : ']')) {
                p->pos++;
                r = close_frame(p);
                if (r != R_OK)
                    return r;
                continue;
            }
            return R_INVALID;
        }
    }
}

void wp_json_work_init(wp_json_work *work)
{
    wp_buf_init(&work->nodes);
    wp_buf_init(&work->strings);
    wp_buf_init(&work->frames);
    wp_buf_init(&work->names);
}

void wp_json_work_free(wp_json_work *work)
{
    wp_buf_free(&work->nodes);
    wp_buf_free(&work->strings);
    wp_buf_free(&work->frames);
    wp_buf_free(&work->names);
}

/* The kind of a lone scalar that needs no parser (docs/PERF.md): null, true, false, an integer
   in its plain form, or a string with no escape and no control character; WP_JSON_ARRAY for
   anything else (the parser then reads it). */
static wp_json_kind plain_scalar(const uint8_t *in, size_t len)
{
    if (len == 4 && memcmp(in, "null", 4) == 0)
        return WP_JSON_NULL;
    if (len == 4 && memcmp(in, "true", 4) == 0)
        return WP_JSON_TRUE;
    if (len == 5 && memcmp(in, "false", 5) == 0)
        return WP_JSON_FALSE;
    size_t i = len > 0 && in[0] == '-' ? 1 : 0;
    if (i < len && in[i] >= '0' && in[i] <= '9') {
        /* -?(0|[1-9][0-9]*) and nothing after it. */
        size_t j = i + 1;
        while (in[i] != '0' && j < len && in[j] >= '0' && in[j] <= '9')
            j++;
        return j == len ? WP_JSON_NUMBER : WP_JSON_ARRAY;
    }
    if (len < 2 || in[0] != '"' || in[len - 1] != '"')
        return WP_JSON_ARRAY;
    for (size_t k = 1; k + 1 < len; k++)
        if (in[k] == '"' || in[k] == '\\' || in[k] < 0x20)
            return WP_JSON_ARRAY;
    return WP_JSON_STRING;
}

/* The one node the parser makes for such a scalar of kind `kind`. */
static wp_err parse_plain(const uint8_t *in, size_t len, wp_json_kind kind, wp_arena *arena,
                          bool *valid, wp_json_doc *doc)
{
    const bool string = kind == WP_JSON_STRING;
    /* A string's bytes are UTF-8 (1.3 b); the other kinds are ASCII by their form. */
    if (string && !wp_utf8_valid(in, len)) {
        *valid = false;
        return WP_ERR_OK;
    }
    wp_json_node *node = wp_arena_alloc(arena, sizeof *node);
    uint8_t *strings = wp_arena_alloc(arena, string ? len - 2 : 0);
    if (node == NULL || strings == NULL)
        return WP_ERR_NO_MEMORY;
    node->kind = kind;
    node->raw = (wp_span){0, len};
    node->text = kind == WP_JSON_NUMBER ? node->raw : (wp_span){0, string ? len - 2 : 0};
    node->first = WP_JSON_NONE;
    node->next = WP_JSON_NONE;
    node->count = 0;
    if (string && len > 2)
        memcpy(strings, in + 1, len - 2);
    doc->input = in;
    doc->nodes = node;
    doc->node_count = 1;
    doc->strings = strings;
    *valid = true;
    return WP_ERR_OK;
}

wp_err wp_json_parse_with(const uint8_t *in, size_t len, wp_arena *arena, wp_json_work *work,
                          bool *valid, wp_json_doc *doc)
{
    const wp_json_kind plain = plain_scalar(in, len);
    if (plain != WP_JSON_ARRAY)
        return parse_plain(in, len, plain, arena, valid, doc);

    wp_err err = WP_ERR_OK;
    bool ok = false;
    parser p;
    memset(&p, 0, sizeof p);
    p.in = in;
    p.len = len;
    /* The work's buffers, emptied; given back with their room at the end (MEM-7). */
    p.nodes = work->nodes;
    p.strings = work->strings;
    p.frames = work->frames;
    p.names = work->names;
    wp_buf_clear(&p.nodes);
    wp_buf_clear(&p.strings);
    wp_buf_clear(&p.frames);
    wp_buf_clear(&p.names);

    if (len >= 3 && in[0] == 0xEF && in[1] == 0xBB && in[2] == 0xBF) {
        /* invalid: byte order mark */
    } else if (!wp_utf8_valid(in, len)) {
        /* invalid */
    } else {
        int r = parse_all(&p);
        if (r == R_NOMEM) {
            err = WP_ERR_NO_MEMORY;
        } else if (r == R_OK) {
            wp_json_node *nodes = wp_arena_alloc(arena, p.nodes.len);
            uint8_t *strings = wp_arena_alloc(arena, p.strings.len);
            if (!nodes || !strings) {
                err = WP_ERR_NO_MEMORY;
            } else {
                if (p.nodes.len)
                    memcpy(nodes, p.nodes.data, p.nodes.len);
                if (p.strings.len)
                    memcpy(strings, p.strings.data, p.strings.len);
                doc->input = in;
                doc->nodes = nodes;
                doc->node_count = p.nodes.len / sizeof(wp_json_node);
                doc->strings = strings;
                ok = true;
            }
        }
    }
    work->nodes = p.nodes;
    work->strings = p.strings;
    work->frames = p.frames;
    work->names = p.names;
    if (err == WP_ERR_OK)
        *valid = ok;
    return err;
}

wp_err wp_json_parse(const uint8_t *in, size_t len, wp_arena *arena, bool *valid, wp_json_doc *doc)
{
    wp_json_work work;
    wp_json_work_init(&work);
    wp_err err = wp_json_parse_with(in, len, arena, &work, valid, doc);
    wp_json_work_free(&work);
    return err;
}
