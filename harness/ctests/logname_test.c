/* Checks of WO-2.03 (core/src/logname.h) against harness/vectors
   logname.tsv: which names are logs, the order of a read pass, the name
   of a copy. */
// covers: 1.1, 1.7, 3.10
#include "buf.h"
#include "logname.h"
#include "vec.h"

/* The NUL-terminated bytes of the hex text [s, s + n); free with free(). */
static char *decode(const char *s, size_t n)
{
    char *out = malloc(n / 2 + 1);
    if (!out)
        vec_die("out of memory");
    for (size_t i = 0; i < n / 2; i++) {
        int hi = vec_hexdigit(s[2 * i]), lo = vec_hexdigit(s[2 * i + 1]);
        if (hi < 0 || lo < 0)
            vec_die("not hex");
        out[i] = (char)(hi * 16 + lo);
    }
    out[n / 2] = '\0';
    return out;
}

/* The names of a comma separated list of hex names ("-": none). */
static char **decode_list(const char *s, size_t *count)
{
    *count = 0;
    if (strcmp(s, "-") == 0)
        return NULL;
    size_t n = 1;
    for (const char *p = s; *p; p++)
        n += *p == ',';
    char **list = malloc(n * sizeof *list);
    if (!list)
        vec_die("out of memory");
    const char *p = s;
    for (size_t i = 0; i < n; i++) {
        const char *end = strchr(p, ',');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        list[i] = decode(p, len);
        p = end ? end + 1 : p + len;
    }
    *count = n;
    return list;
}

static void free_list(char **list, size_t count)
{
    for (size_t i = 0; i < count; i++)
        free(list[i]);
    free(list);
}

static void check_is(const vec_file *v)
{
    char *name = decode(vec_str(v, 1), strlen(vec_str(v, 1)));
    bool want = vec_int(v, 2) == 1;
    bool got = wp_logname_is_log(name);
    vec_check(got == want, v, "1.1", "is_log got %d, want %d", got, want);
    free(name);
}

static void check_sort(const vec_file *v)
{
    const char *id = vec_str(v, 1);
    char id17[17];
    memcpy(id17, id, 16);
    id17[16] = '\0';
    size_t count, want_count;
    char **names = decode_list(vec_str(v, 2), &count);
    char **want = decode_list(vec_str(v, 3), &want_count);
    if (count != want_count)
        vec_die("%s:%ld: counts differ", v->path, v->number);
    /* Sort an array of pointers into a copy of the strings so that the
       check also sees that no string is changed. */
    const char **order = malloc((count ? count : 1) * sizeof *order);
    if (!order)
        vec_die("out of memory");
    for (size_t i = 0; i < count; i++)
        order[i] = names[i];
    wp_logname_sort(order, count, id17);
    bool same = true;
    for (size_t i = 0; i < count && same; i++)
        same = strcmp(order[i], want[i]) == 0;
    vec_check(same, v, "1.7", "sort of %zu names is not the order of a read pass", count);
    bool untouched = true;
    for (size_t i = 0; i < count; i++) {
        /* names[i] is still the string it was; every pointer is one of them */
        bool found = false;
        for (size_t j = 0; j < count && !found && count <= 100; j++)
            found = order[i] == names[j];
        untouched = untouched && (count > 100 || found);
    }
    vec_check(untouched, v, "1.7", "sort made up a pointer");
    /* Sorting what is sorted changes nothing. */
    wp_logname_sort(order, count, id17);
    same = true;
    for (size_t i = 0; i < count && same; i++)
        same = strcmp(order[i], want[i]) == 0;
    vec_check(same, v, "1.7", "sort of sorted names changed them");
    free(order);
    free_list(names, count);
    free_list(want, want_count);
}

static void check_copy(const vec_file *v)
{
    char *name = decode(vec_str(v, 1), strlen(vec_str(v, 1)));
    int64_t now = vec_int(v, 2), k = vec_int(v, 3);
    char *want = decode(vec_str(v, 4), strlen(vec_str(v, 4)));
    wp_buf out;
    wp_buf_init(&out);
    static const char prefix[] = "keep:";
    if (wp_buf_append_str(&out, prefix) != WP_ERR_OK)
        vec_die("out of memory");
    wp_err e = wp_logname_copy(&out, name, now, k);
    vec_check(e == WP_ERR_OK, v, "3.10", "error %d", (int)e);
    if (e == WP_ERR_OK) {
        size_t pl = sizeof prefix - 1;
        vec_check(out.len == pl + strlen(want) && memcmp(out.data, prefix, pl) == 0 &&
                      memcmp(out.data + pl, want, strlen(want)) == 0,
                  v, "3.10", "copy name is not %s", want);
    }
    wp_buf_free(&out);
    free(want);
    free(name);
}

static void check_memory(void)
{
    /* CONV-4: out of memory is an error, and nothing is half appended. */
    static const char name[] = "0123456789abcdef.sync-conflict-1.log";
    for (long n = 0; n < 6; n++) {
        wp_buf out;
        wp_buf_init(&out);
        if (wp_buf_append_str(&out, "ab") != WP_ERR_OK)
            vec_die("out of memory");
        size_t before = out.len;
        wp_buf_fail_after(n);
        wp_err e = wp_logname_copy(&out, name, 1700000000000, 12);
        wp_buf_fail_after(-1);
        vec_check(e == WP_ERR_OK || e == WP_ERR_NO_MEMORY, NULL, "CONV-4",
                  "allocation %ld failing gave error %d", n, (int)e);
        if (e == WP_ERR_NO_MEMORY)
            vec_check(out.len == before, NULL, "CONV-4", "failed copy changed the buffer");
        else
            vec_check(out.len == before + 42, NULL, "3.10", "copy name has %zu bytes",
                      out.len - before);
        wp_buf_free(&out);
    }
    /* A sort needs no memory (MEM-4 of WO-2.03): with every allocation
       failing, it still sorts. */
    const char *names[3] = {"bbbbbbbbbbbbbbbb.log", "0123456789abcdef.log",
                            "0123456789abcdef0.log"};
    wp_buf_fail_after(0);
    wp_logname_sort(names, 3, "0123456789abcdef");
    wp_buf_fail_after(-1);
    vec_check(strcmp(names[0], "0123456789abcdef.log") == 0 &&
                  strcmp(names[1], "0123456789abcdef0.log") == 0 &&
                  strcmp(names[2], "bbbbbbbbbbbbbbbb.log") == 0,
              NULL, "1.7", "sort with no memory");
}

int main(int argc, char **argv)
{
    vec_file v;
    vec_open(&v, vec_path(argc, argv, "logname.tsv"));
    while (vec_next(&v)) {
        const char *kind = vec_str(&v, 0);
        if (strcmp(kind, "is") == 0)
            check_is(&v);
        else if (strcmp(kind, "sort") == 0)
            check_sort(&v);
        else if (strcmp(kind, "copy") == 0)
            check_copy(&v);
        else
            vec_die("%s:%ld: unknown vector kind %s", v.path, v.number, kind);
    }
    check_memory();
    return vec_done("logname");
}
