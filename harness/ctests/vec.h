/*
 * Helpers for the C checks of the core (docs/PLAN.md H4).  Not part of
 * the core.  A vector file is text: one vector per line, fields separated
 * by a tab, byte strings as lowercase hex ("-" for none).  Lines starting
 * with '#' are comments.  The files are written by harness/vectors/gen.py
 * from the reference model.
 *
 * Every check prints at most a short digest (wo-check reads it): the
 * first failures with their vector line, then a count.
 */
#ifndef WP_TEST_VEC_H
#define WP_TEST_VEC_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VEC_MAX_FIELDS 24
#ifndef VEC_MAX_REPORTS
#define VEC_MAX_REPORTS 8
#endif

typedef struct vec_file {
    FILE *f;
    const char *path;
    char *line;
    size_t cap;
    long number;
    char *field[VEC_MAX_FIELDS];
    int count;
} vec_file;

static long vec_failures = 0;
static long vec_checks = 0;

_Noreturn static inline void vec_die(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "HARNESS ERROR: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    exit(2); /* TEST-7: a harness error is always red */
}

static inline void vec_open(vec_file *v, const char *path)
{
    memset(v, 0, sizeof *v);
    v->path = path;
    v->f = fopen(path, "rb");
    if (!v->f)
        vec_die("cannot open %s (run harness/vectors/gen.py first)", path);
}

/* Read the next vector; false at the end of the file. */
static inline bool vec_next(vec_file *v)
{
    for (;;) {
        size_t len = 0;
        int ch;
        while ((ch = fgetc(v->f)) != EOF && ch != '\n') {
            if (len + 2 > v->cap) {
                size_t cap = v->cap ? v->cap * 2 : 256;
                char *p = realloc(v->line, cap);
                if (!p)
                    vec_die("out of memory reading %s", v->path);
                v->line = p;
                v->cap = cap;
            }
            v->line[len++] = (char)ch;
        }
        if (ch == EOF && len == 0) {
            free(v->line);
            fclose(v->f);
            v->line = NULL;
            return false;
        }
        v->number++;
        if (len == 0 || v->line[0] == '#')
            continue;
        v->line[len] = '\0';
        v->count = 0;
        char *p = v->line;
        for (;;) {
            if (v->count == VEC_MAX_FIELDS)
                vec_die("%s:%ld: more than %d fields", v->path, v->number, VEC_MAX_FIELDS);
            v->field[v->count++] = p;
            char *tab = strchr(p, '\t');
            if (!tab)
                break;
            *tab = '\0';
            p = tab + 1;
        }
        return true;
    }
}

static inline const char *vec_str(const vec_file *v, int i)
{
    if (i >= v->count)
        vec_die("%s:%ld: field %d missing", v->path, v->number, i);
    return v->field[i];
}

static inline long long vec_int(const vec_file *v, int i)
{
    const char *s = vec_str(v, i);
    char *end;
    long long n = strtoll(s, &end, 10);
    if (*s == '\0' || *end != '\0')
        vec_die("%s:%ld: field %d is not an integer", v->path, v->number, i);
    return n;
}

static inline int vec_hexdigit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1;
}

/* Bytes of a hex field in a buffer of exactly that size (TEST-3); NULL
   with *len 0 for "-" or "".  Free with free(). */
static inline uint8_t *vec_bytes(const vec_file *v, int i, size_t *len)
{
    const char *s = vec_str(v, i);
    size_t n = strlen(s);
    *len = 0;
    if (n == 0 || strcmp(s, "-") == 0)
        return NULL;
    if (n % 2)
        vec_die("%s:%ld: field %d has odd hex length", v->path, v->number, i);
    uint8_t *out = malloc(n / 2);
    if (!out)
        vec_die("out of memory");
    for (size_t k = 0; k < n / 2; k++) {
        int hi = vec_hexdigit(s[2 * k]), lo = vec_hexdigit(s[2 * k + 1]);
        if (hi < 0 || lo < 0)
            vec_die("%s:%ld: field %d is not hex", v->path, v->number, i);
        out[k] = (uint8_t)(hi * 16 + lo);
    }
    *len = n / 2;
    return out;
}

/* Record one check.  `where` names the vector (or NULL), `rules` the rule
   ids it checks. */
static inline void vec_check(bool ok, const vec_file *where, const char *rules, const char *fmt,
                             ...)
{
    vec_checks++;
    if (ok)
        return;
    if (++vec_failures <= VEC_MAX_REPORTS) {
        va_list ap;
        va_start(ap, fmt);
        if (where)
            printf("FAIL [%s] %s:%ld: ", rules, where->path, where->number);
        else
            printf("FAIL [%s]: ", rules);
        vprintf(fmt, ap);
        printf("\n");
        va_end(ap);
    }
}

static inline int vec_done(const char *name)
{
    if (vec_checks == 0)
        vec_die("%s ran no checks", name);
    printf("%s: %ld checks, %ld failed\n", name, vec_checks, vec_failures);
    return vec_failures ? 1 : 0;
}

/* Parts of one long check (docs/CI.md): a check whose rows take minutes runs as several ctest
   entries, each with a last argument "--part=I/N", so that `ctest -j` spreads it over cores.  Part 0
   runs everything of the check but its rows (its direct cases); parts 1 to N-1 deal out the rows
   (vec_mine).  vec_parts() takes the argument away and returns the new argc; without it there is
   one part, which runs everything. */
static long vec_part = 0;
static long vec_nparts = 1;

static inline int vec_parts(int argc, char **argv)
{
    if (argc < 2 || strncmp(argv[argc - 1], "--part=", 7) != 0)
        return argc;
    char *end = NULL;
    long i = strtol(argv[argc - 1] + 7, &end, 10);
    long n = end && *end == '/' ? strtol(end + 1, &end, 10) : 0;
    if (!end || *end != '\0' || n < 1 || i < 0 || i >= n)
        vec_die("bad argument %s (want --part=I/N, 0 <= I < N)", argv[argc - 1]);
    vec_part = i;
    vec_nparts = n;
    argv[argc - 1] = NULL;
    return argc - 1;
}

/* Whether row `number` (counted from 1) is this part's: blocks of four rows are dealt out in turn
   to parts 1 to N-1, so that rows a check treats by number modulo 4 or 20 spread over them too. */
static inline bool vec_mine(long number)
{
    if (vec_nparts == 1)
        return true;
    return vec_part > 0 && ((number - 1) / 4) % (vec_nparts - 1) == vec_part - 1;
}

/* Path of the vector file `name` given the directory in argv[1]. */
static inline const char *vec_path(int argc, char **argv, const char *name)
{
    static char path[4096];
    if (argc < 2)
        vec_die("usage: %s VECTOR_DIR", argv[0]);
    int n = snprintf(path, sizeof path, "%s/%s", argv[1], name);
    if (n < 0 || (size_t)n >= sizeof path)
        vec_die("vector path too long");
    return path;
}

#endif
