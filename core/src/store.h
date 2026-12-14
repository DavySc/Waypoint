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
    uint64_t cache_serial;  /* +1 at every assignment to `cache` (open,
                               1.9 remake, close, 3.10 step 3) */
    wp_cache_faults faults; /* wp_test_fail_cache; outlives each cache */
    wp_status exit;         /* WP_OK while running, else the exit status */
    bool unavailable;       /* "Folder unavailable" mode (1.10) */
    bool fresh;             /* the cache was deleted or found missing and no
                                  read pass has read a log since (1.9) */
    bool rebuilding;        /* the pass in progress is the rebuild (1.9) */
    bool in_last_step;      /* inside the last step of a read pass (1.8) */
    wp_store_due due;
    bool folder_error; /* "Cannot use this folder" is shown (3.10) */
    /* 1.15: the logs whose name is not exactly "<16 hex>.log" among the files of the most
       recent read pass that could list the folder; 0 before the first. */
    size_t conflict_copies;
    /* The last step of a read pass (1.8, 6.3): wp_open sets it (ui.c
       wp_ui_last_step); NULL in a store without a core.  It sets
       last_step_no_memory when it ran out of memory: the pass then
       returns WP_ERR_NO_MEMORY after running what is due. */
    void (*last_step)(void *ctx, int64_t now);
    void *last_step_ctx;
    bool last_step_no_memory;
    wp_arena *arena; /* scratch: reset before each line and each call */
    wp_arena *keep;  /* the host's text, copied; lives until wp_store_close */
    wp_buf bytes;    /* a log's bytes, reused (MEM-7) */
    /* The own log's first bytes as a read pass or an edit last saw them, and their CRC-32
       (docs/PERF.md): the resume test of the own log compares with these instead of working out
       the CRC again when they are what the cache's pos and head name. */
    wp_buf own_known;
    uint32_t own_known_head;
} wp_store;

/* The cache holds what it held when an earlier call gave an equal token:
   (cache_serial, wp_cache_commits of the open cache; 0 when cache is
   NULL).  Owned by value; no pointer. */
typedef struct wp_store_token {
    uint64_t serial;
    uint64_t commits;
} wp_store_token;
wp_store_token wp_store_token_now(const wp_store *store);
bool wp_store_token_equal(wp_store_token a, wp_store_token b);

/* The value of a key of app-private storage, all of it (the interface
   never cuts).  *ok false when the storage cannot be read. */
wp_err wp_store_private_get(const wp_private *p, const char *key, wp_buf *out, bool *ok);
/* 1.7: whether the CRC-32 of the first `pos` bytes of `bytes` (log `name`, read whole) is
   `head`.  For the own log, when store->own_known holds `pos` bytes with CRC `head`, they are
   compared instead (the same answer); a CRC that matches is kept there. */
bool wp_store_head_matches(wp_store *store, const char *name, const uint8_t *bytes, size_t pos,
                           uint32_t head);
/* The own log's bytes from `from` on were read or written: `bytes`, `len` of them.  When
   store->own_known holds exactly the `from` bytes before them they are added to it (with the
   CRC carried on, so own_known_head stays the CRC-32 of own_known); otherwise it is emptied.
   Running out of memory only empties it. */
void wp_store_own_seen(wp_store *store, size_t from, const uint8_t *bytes, size_t len);

/* Startup (1.8, 1.9, 1.13; 10.1 first three sentences).  `store` is
   zeroed memory, except for test settings the caller may have put in it
   (fault injection, last_step), which open keeps; `host` is copied.  On
   WP_ERR_OK look at store->exit:
   WP_EXIT_ALREADY_RUNNING, WP_EXIT_NO_LOCAL_DATA, or WP_OK (running,
   perhaps in "Folder unavailable" mode). */
wp_err wp_store_open(wp_store *store, const wp_host *host);
/* Sets store->host to a copy of `host` whose strings (default_folder,
   cache_path) are copied into store->keep, which the core owns until
   wp_store_close.  Replaces store->keep (the caller made it NULL or it is
   not yet made).  WP_ERR_NO_MEMORY leaves store->keep for wp_store_close. */
wp_err wp_store_copy_host(wp_store *store, const wp_host *host);
/* Frees everything; closes the cache.  The lock is released by the shell. */
void wp_store_close(wp_store *store);
/* One read pass with its last step (1.7-1.10). */
wp_err wp_store_read_pass(wp_store *store);
/* A file in the folder changed (1.8): a read pass; in the mode nothing (1.10). */
wp_err wp_store_folder_changed(wp_store *store);
/* 30 seconds passed (1.8, 1.10): a read pass; in the mode an attempt. */
wp_err wp_store_thirty_seconds(wp_store *store);
/* store->cache is NULL after a rebuild ran out of memory (store->due is
   then WP_DUE_REBUILD).  Every entry point that uses the cache calls this
   first: it runs the due rebuild, so that on WP_ERR_OK either store->cache
   is open or store->exit is not WP_OK; WP_ERR_NO_MEMORY keeps the rebuild
   due.  Does nothing when the cache is open. */
wp_err wp_store_ensure_cache(wp_store *store);
/* The end of every user action: run store->due (1.9, 1.12 step 2) unless
   inside the last step of a read pass (then the pass runs it when it ends). */
wp_err wp_store_after_action(wp_store *store);

#endif /* WP_STORE_H */
