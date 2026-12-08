#include "logname.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "buf.h"
#include "err.h"

#define WP_LOGNAME_ID_LEN 16
#define WP_LOGNAME_EXT ".log"
#define WP_LOGNAME_EXT_LEN 4
#define WP_LOGNAME_MIN_LEN (WP_LOGNAME_ID_LEN + WP_LOGNAME_EXT_LEN)

static bool wp_logname_is_hex(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

bool wp_logname_is_log(const char *name)
{
    size_t len = strlen(name);
    size_t i;

    if (len < WP_LOGNAME_MIN_LEN)
        return false;
    for (i = 0; i < WP_LOGNAME_ID_LEN; i++) {
        if (!wp_logname_is_hex(name[i]))
            return false;
    }
    return memcmp(name + len - WP_LOGNAME_EXT_LEN, WP_LOGNAME_EXT, WP_LOGNAME_EXT_LEN) == 0;
}

void wp_logname_own(const char install_id[17], char out[21])
{
    memcpy(out, install_id, WP_LOGNAME_ID_LEN);
    memcpy(out + WP_LOGNAME_ID_LEN, WP_LOGNAME_EXT, WP_LOGNAME_EXT_LEN + 1);
}

/* 0: the own log; 1: another log that starts with the install id; 2: the rest. */
static int wp_logname_class(const char *name, const char install_id[17], const char own[21])
{
    if (strcmp(name, own) == 0)
        return 0;
    if (strncmp(name, install_id, WP_LOGNAME_ID_LEN) == 0)
        return 1;
    return 2;
}

static void wp_logname_swap(const char **names, size_t i, size_t j)
{
    const char *t = names[i];

    names[i] = names[j];
    names[j] = t;
}

static int wp_logname_cmp(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

void wp_logname_sort(const char **names, size_t count, const char install_id[17])
{
    char own[21];
    /* [0, lo) is class 0, [lo, mid) class 1, [mid, hi) not yet seen,
       [hi, count) class 2.  One pass, no memory (PERF-2). */
    size_t lo = 0;
    size_t mid = 0;
    size_t hi = count;

    wp_logname_own(install_id, own);
    while (mid < hi) {
        int c = wp_logname_class(names[mid], install_id, own);

        if (c == 0) {
            wp_logname_swap(names, lo, mid);
            lo++;
            mid++;
        } else if (c == 1) {
            mid++;
        } else {
            hi--;
            wp_logname_swap(names, mid, hi);
        }
    }
    /* The own log is at most one name, so only the other two groups sort. */
    if (mid - lo > 1)
        qsort(names + lo, mid - lo, sizeof *names, wp_logname_cmp);
    if (count - mid > 1)
        qsort(names + mid, count - mid, sizeof *names, wp_logname_cmp);
}

/* Writes v (>= 0) in decimal, with no leading zeros, into s[*len]. */
static void wp_logname_put_decimal(char *s, size_t *len, int64_t v)
{
    char digits[20];
    size_t p = sizeof digits;
    uint64_t u = (uint64_t)v;

    do {
        digits[--p] = (char)('0' + (char)(u % 10));
        u /= 10;
    } while (u > 0);
    memcpy(s + *len, digits + p, sizeof digits - p);
    *len += sizeof digits - p;
}

wp_err wp_logname_copy(wp_buf *out, const char *name, int64_t now, int64_t k)
{
    /* 16 id bytes, ".from-", now (at most 19 digits), "-", k, ".log". */
    char s[WP_LOGNAME_ID_LEN + 6 + 19 + 1 + 19 + WP_LOGNAME_EXT_LEN];
    size_t n = 0;

    memcpy(s, name, WP_LOGNAME_ID_LEN);
    n = WP_LOGNAME_ID_LEN;
    memcpy(s + n, ".from-", 6);
    n += 6;
    wp_logname_put_decimal(s, &n, now);
    s[n++] = '-';
    wp_logname_put_decimal(s, &n, k);
    memcpy(s + n, WP_LOGNAME_EXT, WP_LOGNAME_EXT_LEN);
    n += WP_LOGNAME_EXT_LEN;

    /* One append, so a failure leaves `out` as it was. */
    return wp_buf_append(out, s, n);
}
