#ifndef WP_STORE_H
#define WP_STORE_H

/* core/src/store.h: the state of SPEC section 1 that lives as long as the
   process.  Shared by readpass.c, edits.c, store.c, folderchange.c and the
   API (core.h).  Fields are read and written directly by those modules. */
#include "waypoint.h"
#include "buf.h"
#include "cache.h"

/* What 1.9 and 1.12 step 2 leave to run "as soon as the current action
   or read pass has ended". */
typedef enum wp_store_due { WP_DUE_NONE = 0, WP_DUE_CATCH_UP, WP_DUE_REBUILD } wp_store_due;

typedef struct wp_store {
    wp_host host;           /* copied at start */
    char install_id[17];    /* 16 lowercase hex + NUL (1.2) */
    char own[21];           /* "<install id>.log" + NUL (1.2) */
    wp_buf folder;          /* the folder in use, NUL-terminated (1.1) */
    wp_cache *cache;        /* the open cache; NULL only while it is remade */
    wp_cache_faults faults; /* wp_test_fail_cache; outlives each cache */
    wp_status exit;         /* WP_OK while running, else the exit status */
    bool unavailable;       /* "Folder unavailable" mode (1.10) */
    bool fresh;             /* the cache was deleted or found missing and no
                                  read pass has read a log since (1.9) */
    bool rebuilding;        /* the pass in progress is the rebuild (1.9) */
    bool in_last_step;      /* inside the last step of a read pass (1.8) */
    wp_store_due due;
    bool folder_error; /* "Cannot use this folder" is shown (3.10) */
    /* The last step of a read pass (1.8, 6.3): NULL until M5 sets it. */
    void (*last_step)(void *ctx, int64_t now);
    void *last_step_ctx;
    wp_arena *arena; /* scratch: reset before each line and each call */
    wp_buf bytes;    /* a log's bytes, reused (MEM-7) */
} wp_store;

#endif /* WP_STORE_H */
