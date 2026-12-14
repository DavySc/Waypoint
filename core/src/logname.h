#ifndef WP_LOGNAME_H
#define WP_LOGNAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "buf.h"
#include "err.h"

/* The length of "<16 hex>.log" (1.2): a log of another length is a copy (1.15). */
enum { WP_LOGNAME_OWN_LEN = 20 };

/* 1.1: the name starts with 16 lowercase hex digits and ends with ".log". */
bool wp_logname_is_log(const char *name);

/* 1.2: "<install id>.log". */
void wp_logname_own(const char install_id[17], char out[21]);

/* Put `names` (each a log by wp_logname_is_log, all different) in the order
   of 1.7 for the install `install_id`: the own log; then every other log
   whose name starts with the install id, by name; then all remaining logs,
   by name.  "By name" is by the bytes of the names, a prefix first (0.3,
   0.5).  Sorts in place; needs no memory. */
void wp_logname_sort(const char **names, size_t count, const char install_id[17]);

/* 3.10 step 2: append to `out` "<first 16 characters of name>.from-<now>-<k>.log",
   now >= 0 and k >= 0 in decimal digits.  `name` is a log. */
wp_err wp_logname_copy(wp_buf *out, const char *name, int64_t now, int64_t k);

#endif /* WP_LOGNAME_H */
