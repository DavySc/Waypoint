#include "update.h"

#include <string.h>

#include "buf.h"
#include "json.h"

#define TAG_LEN 29   /* windows-YYYYMMDD-HHMM-xxxxxxx */
#define STAMP_LEN 13 /* YYYYMMDD-HHMM */

static bool is_digit(uint8_t c)
{
    return c >= '0' && c <= '9';
}

static bool is_hex(uint8_t c)
{
    return is_digit(c) || (c >= 'a' && c <= 'f');
}

bool wpw_update_tag_valid(const char *tag)
{
    static const char shape[] = "windows-########-####-%%%%%%%";
    if (tag == NULL || strlen(tag) != TAG_LEN) {
        return false;
    }
    for (size_t i = 0; i < TAG_LEN; i++) {
        uint8_t c = (uint8_t)tag[i];
        bool ok = shape[i] == '#' ? is_digit(c) : shape[i] == '%' ? is_hex(c) : c == shape[i];
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool wpw_update_newer(const char *own, const char *tag)
{
    if (!wpw_update_tag_valid(own) || !wpw_update_tag_valid(tag) || strcmp(own, tag) == 0) {
        return false;
    }
    /* Same width, digits only: the texts compare as the times do. */
    return memcmp(tag + 8, own + 8, STAMP_LEN) >= 0;
}

/* ---- The list of releases ------------------------------------------------ */

typedef struct reader {
    const wp_json_doc *doc;
} reader;

static const wp_json_node *node(const reader *r, size_t i)
{
    return i < r->doc->node_count ? &r->doc->nodes[i] : NULL;
}

/* The value of member `name` of an object, or NULL. */
static const wp_json_node *member(const reader *r, const wp_json_node *obj, const char *name)
{
    if (obj == NULL || obj->kind != WP_JSON_OBJECT) {
        return NULL;
    }
    size_t n = strlen(name);
    for (const wp_json_node *k = node(r, obj->first); k != NULL;) {
        const wp_json_node *v = node(r, k->next);
        if (v == NULL) {
            return NULL;
        }
        if (k->text.len == n && memcmp(r->doc->strings + k->text.off, name, n) == 0) {
            return v;
        }
        k = node(r, v->next);
    }
    return NULL;
}

/* A string member copied into out (with its NUL); false when it is not a
   string, holds a NUL, or does not fit. */
static bool string_of(const reader *r, const wp_json_node *obj, const char *name, char *out,
                      size_t cap)
{
    const wp_json_node *v = member(r, obj, name);
    if (v == NULL || v->kind != WP_JSON_STRING || v->text.len >= cap) {
        return false;
    }
    const uint8_t *s = r->doc->strings + v->text.off;
    if (v->text.len > 0 && memchr(s, 0, v->text.len) != NULL) {
        return false;
    }
    if (v->text.len > 0) {
        memcpy(out, s, v->text.len);
    }
    out[v->text.len] = '\0';
    return true;
}

static bool is_name(const reader *r, const wp_json_node *asset, const char *name)
{
    char got[64];
    return string_of(r, asset, "name", got, sizeof got) && strcmp(got, name) == 0;
}

/* The download URL of `asset` must be WPW_UPDATE_DOWNLOAD<tag>/<name>. */
static bool url_of(const reader *r, const wp_json_node *asset, const char *tag, const char *name,
                   char out[WPW_UPDATE_URL_CAP])
{
    char want[WPW_UPDATE_URL_CAP];
    size_t a = strlen(WPW_UPDATE_DOWNLOAD), b = strlen(tag), c = strlen(name);
    if (a + b + 1 + c >= sizeof want) {
        return false;
    }
    memcpy(want, WPW_UPDATE_DOWNLOAD, a);
    memcpy(want + a, tag, b);
    want[a + b] = '/';
    memcpy(want + a + b + 1, name, c + 1);
    return string_of(r, asset, "browser_download_url", out, WPW_UPDATE_URL_CAP) &&
           strcmp(out, want) == 0;
}

/* A size in bytes, 1 to WPW_UPDATE_EXE_MAX (MEM-4): digits only. */
static bool size_of(const reader *r, const wp_json_node *asset, int64_t *out)
{
    const wp_json_node *v = member(r, asset, "size");
    if (v == NULL || v->kind != WP_JSON_NUMBER || v->raw.len == 0 || v->raw.len > 9) {
        return false;
    }
    int64_t n = 0;
    for (size_t i = 0; i < v->raw.len; i++) {
        uint8_t c = r->doc->input[v->raw.off + i];
        if (!is_digit(c)) {
            return false;
        }
        n = n * 10 + (c - '0');
    }
    if (n < 1 || n > WPW_UPDATE_EXE_MAX) {
        return false;
    }
    *out = n;
    return true;
}

static bool hex64(const char *s)
{
    if (strlen(s) != 64) {
        return false;
    }
    for (size_t i = 0; i < 64; i++) {
        if (!is_hex((uint8_t)s[i])) {
            return false;
        }
    }
    return true;
}

/* One release: true and *out filled when it is a candidate. */
static bool candidate(const reader *r, const wp_json_node *rel, wpw_release *out)
{
    wpw_release c;
    memset(&c, 0, sizeof c);
    const wp_json_node *draft = member(r, rel, "draft");
    const wp_json_node *assets = member(r, rel, "assets");
    if (draft == NULL || draft->kind != WP_JSON_FALSE || assets == NULL ||
        assets->kind != WP_JSON_ARRAY || !string_of(r, rel, "tag_name", c.tag, sizeof c.tag)) {
        return false;
    }
    bool exe = false, sum = false;
    for (const wp_json_node *a = node(r, assets->first); a != NULL; a = node(r, a->next)) {
        char state[16], digest[8 + WPW_UPDATE_HEX_CAP];
        bool uploaded =
            string_of(r, a, "state", state, sizeof state) && strcmp(state, "uploaded") == 0;
        if (uploaded && is_name(r, a, WPW_UPDATE_EXE)) {
            exe = url_of(r, a, c.tag, WPW_UPDATE_EXE, c.exe_url) && size_of(r, a, &c.size) &&
                  string_of(r, a, "digest", digest, sizeof digest) &&
                  strncmp(digest, "sha256:", 7) == 0 && hex64(digest + 7);
            if (exe) {
                memcpy(c.digest, digest + 7, WPW_UPDATE_HEX_CAP);
            }
        } else if (uploaded && is_name(r, a, WPW_UPDATE_SUM)) {
            sum = url_of(r, a, c.tag, WPW_UPDATE_SUM, c.sum_url);
        }
    }
    if (!exe || !sum) {
        return false;
    }
    *out = c;
    return true;
}

wpw_pick wpw_update_pick(const uint8_t *json, size_t len, const char *own, wpw_release *out)
{
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK) {
        return WPW_PICK_BAD;
    }
    wpw_pick result = WPW_PICK_BAD;
    bool valid = false;
    wp_json_doc doc;
    if (wp_json_parse(json, len, arena, &valid, &doc) != WP_ERR_OK || !valid ||
        doc.node_count == 0 || doc.nodes[0].kind != WP_JSON_ARRAY) {
        goto done;
    }
    reader r = {&doc};
    result = WPW_PICK_NONE;
    for (const wp_json_node *rel = node(&r, doc.nodes[0].first); rel != NULL;
         rel = node(&r, rel->next)) {
        wpw_release c;
        if (candidate(&r, rel, &c) && wpw_update_newer(own, c.tag) &&
            (result == WPW_PICK_NONE || wpw_update_newer(out->tag, c.tag))) {
            *out = c;
            result = WPW_PICK_FOUND;
        }
    }
done:
    wp_arena_free(arena);
    return result;
}

/* ---- Checksums ------------------------------------------------------------ */

/* Drops one final "\n" or "\r\n" (WIN-4). */
static size_t without_newline(const uint8_t *text, size_t len)
{
    if (len > 0 && text[len - 1] == '\n') {
        len--;
        if (len > 0 && text[len - 1] == '\r') {
            len--;
        }
    }
    return len;
}

bool wpw_update_sum_parse(const uint8_t *text, size_t len, char hex[WPW_UPDATE_HEX_CAP])
{
    static const char tail[] = "  " WPW_UPDATE_EXE;
    size_t tl = sizeof tail - 1;
    len = without_newline(text, len);
    if (len != 64 + tl || memcmp(text + 64, tail, tl) != 0) {
        return false;
    }
    for (size_t i = 0; i < 64; i++) {
        if (!is_hex(text[i])) {
            return false;
        }
    }
    memcpy(hex, text, 64);
    hex[64] = '\0';
    return true;
}

void wpw_update_hex(const uint8_t hash[32], char hex[WPW_UPDATE_HEX_CAP])
{
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < 32; i++) {
        hex[2 * i] = digits[hash[i] >> 4];
        hex[2 * i + 1] = digits[hash[i] & 15];
    }
    hex[64] = '\0';
}

bool wpw_update_note_parse(const uint8_t *text, size_t len, char tag[WPW_UPDATE_TAG_CAP],
                           char hex[WPW_UPDATE_HEX_CAP])
{
    len = without_newline(text, len);
    if (len != TAG_LEN + 1 + 64 || text[TAG_LEN] != ' ') {
        return false;
    }
    char t[WPW_UPDATE_TAG_CAP], h[WPW_UPDATE_HEX_CAP];
    memcpy(t, text, TAG_LEN);
    t[TAG_LEN] = '\0';
    memcpy(h, text + TAG_LEN + 1, 64);
    h[64] = '\0';
    if (!wpw_update_tag_valid(t) || !hex64(h)) {
        return false;
    }
    memcpy(tag, t, sizeof t);
    memcpy(hex, h, sizeof h);
    return true;
}
