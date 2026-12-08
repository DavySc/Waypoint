/* Checks of WO-2.07 (core/src/entries.h) against harness/vectors
   entries.tsv: sequences of valid lines applied to a fresh cache in two
   orders must leave the entries and (L, C) of the reference's merge.fold
   and greatest_lc (1.5, 1.6, 1.11, S1, S2).  The cache lives in memory. */
// covers: 1.5, 1.6, 1.11, S1, S2
#include <inttypes.h>

#include "buf.h"
#include "cache.h"
#include "entries.h"
#include "line.h"
#include "vec.h"

#define ID "0123456789abcdef"
#define MEMORY ":memory:"

typedef struct list {
    char **text;
    size_t count, cap;
} list;

static void hex(wp_buf *out, const uint8_t *p, size_t n)
{
    static const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        if (wp_buf_append_byte(out, (uint8_t)digits[p[i] >> 4]) != WP_ERR_OK ||
            wp_buf_append_byte(out, (uint8_t)digits[p[i] & 15]) != WP_ERR_OK)
            vec_die("out of memory");
    }
}

/* item:field:l:c:d:value, all bytes in hex, as the vector writes an entry. */
static void collect(void *arg, const uint8_t *item, size_t item_len, const uint8_t *field,
                    size_t field_len, const wp_stamp *stamp, const uint8_t *value, size_t value_len)
{
    list *l = arg;
    wp_buf b;
    wp_buf_init(&b);
    char num[64];
    hex(&b, item, item_len);
    wp_buf_append_byte(&b, ':');
    hex(&b, field, field_len);
    snprintf(num, sizeof num, ":%" PRId64 ":%" PRId64 ":", stamp->l, stamp->c);
    wp_buf_append_str(&b, num);
    wp_buf_append_str(&b, stamp->d);
    wp_buf_append_byte(&b, ':');
    hex(&b, value, value_len);
    if (wp_buf_terminate(&b) != WP_ERR_OK)
        vec_die("out of memory");
    if (l->count == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 16;
        l->text = realloc(l->text, l->cap * sizeof *l->text);
        if (!l->text)
            vec_die("out of memory");
    }
    l->text[l->count] = malloc(b.len + 1);
    if (!l->text[l->count])
        vec_die("out of memory");
    memcpy(l->text[l->count++], b.data, b.len + 1);
    wp_buf_free(&b);
}

static int by_text(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* All entries of the cache as sorted text joined by ';', or "-" for none. */
static char *dump(wp_cache *cache, long *failed_err)
{
    list l = {0};
    wp_err e = wp_entries_each(cache, collect, &l);
    *failed_err = (long)e;
    if (l.count > 1)
        qsort(l.text, l.count, sizeof *l.text, by_text);
    wp_buf out;
    wp_buf_init(&out);
    for (size_t i = 0; i < l.count; i++) {
        if (i)
            wp_buf_append_byte(&out, ';');
        wp_buf_append_str(&out, l.text[i]);
        free(l.text[i]);
    }
    free(l.text);
    if (l.count == 0)
        wp_buf_append_str(&out, "-");
    if (wp_buf_terminate(&out) != WP_ERR_OK)
        vec_die("out of memory");
    char *s = malloc(out.len + 1);
    if (!s)
        vec_die("out of memory");
    memcpy(s, out.data, out.len + 1);
    wp_buf_free(&out);
    return s;
}

static uint8_t *unhex(const char *s, size_t n, size_t *len)
{
    uint8_t *out = malloc(n / 2 + 1);
    if (!out || n % 2)
        vec_die("bad hex in vector");
    for (size_t k = 0; k < n / 2; k++) {
        int hi = vec_hexdigit(s[2 * k]), lo = vec_hexdigit(s[2 * k + 1]);
        if (hi < 0 || lo < 0)
            vec_die("bad hex in vector");
        out[k] = (uint8_t)(hi * 16 + lo);
    }
    *len = n / 2;
    return out;
}

static wp_cache *fresh_cache(void)
{
    wp_cache *c = NULL;
    if (wp_cache_create(MEMORY, ID, NULL, &c) != WP_ERR_OK || !c)
        vec_die("cannot make the cache");
    return c;
}

typedef struct lines {
    uint8_t **bytes;
    size_t *len;
    size_t count;
} lines;

/* Apply line `k` as the caller does: parse, begin, apply, commit. */
static void apply_one(wp_cache *cache, const lines *ls, size_t k, wp_arena *arena,
                      const vec_file *v)
{
    wp_edit edit;
    bool valid = false;
    wp_arena_reset(arena);
    if (wp_line_parse(ls->bytes[k], ls->len[k], arena, &valid, &edit) != WP_ERR_OK || !valid)
        vec_die("%s:%ld: line %zu of the sequence is not valid", v->path, v->number, k);
    wp_err e = wp_cache_begin(cache);
    vec_check(e == WP_ERR_OK, v, "1.5", "begin gave %d", (int)e);
    e = wp_entries_apply(cache, &edit);
    vec_check(e == WP_ERR_OK, v, "1.5", "apply gave %d", (int)e);
    e = wp_cache_commit(cache);
    vec_check(e == WP_ERR_OK, v, "1.5", "commit gave %d", (int)e);
}

static void check_state(wp_cache *cache, const vec_file *v, const char *what)
{
    long err;
    char *got = dump(cache, &err);
    vec_check(err == WP_ERR_OK, v, "1.5", "%s: each gave %ld", what, err);
    vec_check(strcmp(got, vec_str(v, 3)) == 0, v, "S1", "%s: entries differ from the reference",
              what);
    int64_t l = -1, c = -1;
    wp_err e = wp_entries_newest(cache, &l, &c);
    vec_check(e == WP_ERR_OK && l == vec_int(v, 4) && c == vec_int(v, 5), v, "1.11",
              "%s: (L, C) is (%" PRId64 ", %" PRId64 "), want (%s, %s)", what, l, c, vec_str(v, 4),
              vec_str(v, 5));
    free(got);
}

/* Every expected entry is found by wp_entries_get, with its stamp and value bytes; a name that
   is a prefix of a stored one, or the same with one more byte, is not (NUL is a byte). */
static void check_get(wp_cache *cache, const vec_file *v, wp_arena *arena)
{
    const char *want = vec_str(v, 3);
    if (strcmp(want, "-") == 0)
        return;
    char *copy = malloc(strlen(want) + 1);
    if (!copy)
        vec_die("out of memory");
    strcpy(copy, want);
    for (char *entry = copy; entry;) {
        char *next = strchr(entry, ';');
        if (next)
            *next++ = '\0';
        char *part[6];
        char *p = entry;
        for (int i = 0; i < 6; i++) {
            part[i] = p;
            char *colon = i < 5 ? strchr(p, ':') : NULL;
            if (colon)
                *colon = '\0', p = colon + 1;
            else if (i < 5)
                vec_die("bad entry in vector");
        }
        size_t item_len, field_len, value_len;
        uint8_t *item = unhex(part[0], strlen(part[0]), &item_len);
        uint8_t *field = unhex(part[1], strlen(part[1]), &field_len);
        uint8_t *value = unhex(part[5], strlen(part[5]), &value_len);
        bool found = false;
        wp_stamp s;
        const uint8_t *got = NULL;
        size_t got_len = 0;
        wp_arena_reset(arena);
        wp_err e = wp_entries_get(cache, item, item_len, field, field_len, arena, &found, &s, &got,
                                  &got_len);
        vec_check(e == WP_ERR_OK && found, v, "1.5", "entry %s:%s not found", part[0], part[1]);
        if (e == WP_ERR_OK && found) {
            char want_l[32], want_c[32];
            snprintf(want_l, sizeof want_l, "%" PRId64, s.l);
            snprintf(want_c, sizeof want_c, "%" PRId64, s.c);
            vec_check(strcmp(want_l, part[2]) == 0 && strcmp(want_c, part[3]) == 0 &&
                          strcmp(s.d, part[4]) == 0,
                      v, "1.5", "stamp of %s:%s", part[0], part[1]);
            vec_check(got_len == value_len &&
                          (value_len == 0 || memcmp(got, value, value_len) == 0),
                      v, "1.5", "value of %s:%s", part[0], part[1]);
        }
        /* The same item with a byte more is another item (blobs with their length). */
        uint8_t *longer = malloc(item_len + 1);
        if (!longer)
            vec_die("out of memory");
        if (item_len)
            memcpy(longer, item, item_len);
        longer[item_len] = 0;
        found = true;
        e = wp_entries_get(cache, longer, item_len + 1, field, field_len, arena, &found, &s, &got,
                           &got_len);
        /* Unless the vector stores that very name, the longer item is absent. */
        char key[8192];
        int kn = snprintf(key, sizeof key, ";%s00:%s:", part[0], part[1]);
        char *padded = malloc(strlen(want) + 2);
        if (!padded || kn < 0 || (size_t)kn >= sizeof key)
            vec_die("out of memory");
        padded[0] = ';';
        strcpy(padded + 1, want);
        if (e == WP_ERR_OK && strstr(padded, key) == NULL)
            vec_check(!found, v, "1.5", "item %s with a NUL byte appended was found", part[0]);
        vec_check(e == WP_ERR_OK, v, "1.5", "get of the longer item gave %d", (int)e);
        free(padded);
        free(longer);
        free(item);
        free(field);
        free(value);
        entry = next;
    }
    free(copy);
    /* A name no sequence writes. */
    bool found = true;
    wp_stamp s;
    const uint8_t *got;
    size_t got_len;
    wp_err e = wp_entries_get(cache, (const uint8_t *)"zz", 2, (const uint8_t *)"zz", 2, arena,
                              &found, &s, &got, &got_len);
    vec_check(e == WP_ERR_OK && !found, v, "1.5", "found an entry nobody wrote");
}

int main(int argc, char **argv)
{
    wp_arena *arena = NULL;
    if (wp_arena_new(&arena) != WP_ERR_OK)
        vec_die("out of memory");
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "entries.tsv"));
    while (vec_next(&v)) {
        const char *seq = vec_str(&v, 1), *order = vec_str(&v, 2);
        lines ls = {0};
        if (strcmp(seq, "-") != 0) {
            size_t n = 1;
            for (const char *p = seq; *p; p++)
                n += *p == ';';
            ls.bytes = calloc(n, sizeof *ls.bytes);
            ls.len = calloc(n, sizeof *ls.len);
            if (!ls.bytes || !ls.len)
                vec_die("out of memory");
            const char *p = seq;
            while (ls.count < n) {
                const char *end = strchr(p, ';');
                size_t hexlen = end ? (size_t)(end - p) : strlen(p);
                ls.bytes[ls.count] = unhex(p, hexlen, &ls.len[ls.count]);
                ls.count++;
                p += hexlen + (end != NULL);
            }
        }
        /* Order A: as written.  Order B: the permutation of the vector. */
        wp_cache *a = fresh_cache(), *b = fresh_cache();
        for (size_t k = 0; k < ls.count; k++)
            apply_one(a, &ls, k, arena, &v);
        const char *p = order;
        for (size_t k = 0; k < ls.count; k++) {
            char *end;
            long idx = strtol(p, &end, 10);
            if (end == p || idx < 0 || (size_t)idx >= ls.count)
                vec_die("%s:%ld: bad order", v.path, v.number);
            apply_one(b, &ls, (size_t)idx, arena, &v);
            p = *end == ',' ? end + 1 : end;
        }
        check_state(a, &v, "in order");
        check_state(b, &v, "permuted");
        check_get(a, &v, arena);
        check_get(b, &v, arena);
        /* Applying the same edits again changes nothing (1.5). */
        for (size_t k = 0; k < ls.count; k++)
            apply_one(a, &ls, k, arena, &v);
        check_state(a, &v, "applied twice");
        wp_cache_close(a);
        wp_cache_close(b);
        for (size_t k = 0; k < ls.count; k++)
            free(ls.bytes[k]);
        free(ls.bytes);
        free(ls.len);
    }

    /* CONV-4: out of memory in get is an error, never "not found", and writes nothing. */
    {
        wp_cache *c = fresh_cache();
        static const uint8_t j[] = "8c027d8f {\"l\":1,\"c\":0,\"d\":\"0123456789abcdef\","
                                   "\"w\":[[\"a\",\"b\",1]]}\n";
        wp_edit edit;
        bool valid = false;
        wp_arena_reset(arena);
        if (wp_line_parse(j, sizeof j - 1, arena, &valid, &edit) != WP_ERR_OK || !valid)
            vec_die("fixed line is not valid");
        if (wp_cache_begin(c) != WP_ERR_OK || wp_entries_apply(c, &edit) != WP_ERR_OK ||
            wp_cache_commit(c) != WP_ERR_OK)
            vec_die("cannot apply the fixed line");
        for (long k = 0; k < 6; k++) {
            wp_arena *fresh = NULL;
            if (wp_arena_new(&fresh) != WP_ERR_OK)
                vec_die("out of memory");
            bool found = false;
            wp_stamp s;
            memset(&s, 0x5a, sizeof s);
            const uint8_t *got = NULL;
            size_t got_len = 77;
            wp_buf_fail_after(k);
            wp_err e = wp_entries_get(c, (const uint8_t *)"a", 1, (const uint8_t *)"b", 1, fresh,
                                      &found, &s, &got, &got_len);
            wp_buf_fail_after(-1);
            vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "CONV-4",
                      "get with allocation %ld failing gave error %d", k, (int)e);
            if (e == WP_ERR_NO_MEMORY)
                vec_check(!found && got == NULL && got_len == 77, NULL, "CONV-4",
                          "get left outputs changed after failing");
            else
                vec_check(found && got_len == 1 && got[0] == '1', NULL, "1.5",
                          "get with allocation %ld surviving gave the wrong value", k);
            wp_arena_free(fresh);
        }
        wp_cache_close(c);
    }
    wp_arena_free(arena);
    return vec_done("entries");
}
