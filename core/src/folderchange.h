#ifndef WP_FOLDERCHANGE_H
#define WP_FOLDERCHANGE_H

#include "store.h"

/* 3.10 for the folder `path` (absolute, UTF-8, NUL-terminated) at `now`
   (wp_hlc_now of this action).  Afterwards: store->exit == WP_RESTART
   when step 3 was reached; store->folder_error true when "Cannot use
   this folder" is to be shown; neither when `path` is the folder in use.
   Allowed in "Folder unavailable" mode (1.10). */
wp_err wp_folderchange_run(wp_store *store, const char *path, int64_t now);

#endif /* WP_FOLDERCHANGE_H */
