#ifndef WP_FILES_H
#define WP_FILES_H

#include "waypoint.h"
#include "buf.h"

/* A failed folder call is not an error of the core: it sets *ok false (or
   returns false), and the caller decides (1.7, 1.10, 1.12, 3.10).  Only
   running out of memory is WP_ERR_NO_MEMORY. */

/* The names of the files in `folder` (the host's list), copied into
   `arena`, in the order the host gave them. */
wp_err wp_files_list(const wp_folder *f, const char *folder, wp_arena *arena, bool *ok,
                     const char ***names, size_t *count);
/* True when `name` is one of `names`. */
bool wp_files_contains(const char *const *names, size_t count, const char *name);
/* All bytes of the file: its size, then reads of at most 65536 bytes
   from offset 0 until that size or a short read.  Replaces the content
   of `out` (its memory is kept, MEM-7).  *ok false when size or any read
   fails; `out` is then empty. */
wp_err wp_files_read_all(const wp_folder *f, const char *folder, const char *name, wp_buf *out,
                         bool *ok);
/* Append all `len` bytes in one append call (creating the file), then
   flush.  False when either fails.  `len` 0 only creates, without flush. */
bool wp_files_append(const wp_folder *f, const char *folder, const char *name, const uint8_t *data,
                     size_t len);
/* 1.8 repair: open for appending, creating it empty if missing; if not
   empty and its last byte is not '\n', append one '\n' and flush.  False
   when any of these calls fails. */
bool wp_files_repair(const wp_folder *f, const char *folder, const char *name);

#endif
