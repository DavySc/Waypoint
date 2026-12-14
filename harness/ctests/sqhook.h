/* harness/ctests/sqhook.h: SQLite errors on demand.  sqfail.h makes SQLite's allocator fail; this makes
   the statements themselves fail, at the k-th place they can, so that a sweep (k = 0, 1, 2, ... until
   nothing fires any more) reaches every error path of a function that runs SQL.  Modes:
     SQH_INTERRUPT  the k-th progress callback (one per virtual machine instruction) interrupts: a step
                    returns SQLITE_INTERRUPT;
     SQH_DENY       the k-th authorizer call denies: a prepare returns SQLITE_AUTH;
     SQH_VETO       the next COMMIT is turned into a rollback (SQLITE_CONSTRAINT), k is not used;
     SQH_BLOB7      randomblob(8) gives 7 bytes;
     SQH_BLOBERR    randomblob(8) raises an error;
     SQH_BUSY_DEST  the new connection starts a write transaction, so that it is no backup destination.
   sqh_arm(db, mode, k) arms an open connection.  sqh_arm_new(mode, k) arms every connection opened from
   now on (an auto extension), until sqh_disarm(); sqh_arm_next(mode, k) only the next one.  sqh_fired() says whether the last arming fired.
   Include after the C library headers. */
#ifndef WP_TEST_SQHOOK_H
#define WP_TEST_SQHOOK_H

#include <sqlite3.h>

#include "err.h"
#include "sqfail.h"
#include "vec.h"

typedef enum sqh_mode {
    SQH_NONE,
    SQH_INTERRUPT,
    SQH_DENY,
    SQH_VETO,
    SQH_BLOB7,
    SQH_BLOBERR,
    SQH_BUSY_DEST
} sqh_mode;

static sqh_mode sqh_new_mode = SQH_NONE;
static long sqh_new_k = 0;
static bool sqh_new_once = false;
static long sqh_left = -1;
static bool sqh_hit = false;
/* Called when the k-th place fires, when set (for example to make an allocation after it fail). */
static void (*sqh_on_fire)(void) = NULL;

static bool sqh_tick(void)
{
    if (sqh_left < 0)
        return false;
    if (sqh_left == 0) {
        sqh_left = -1;
        sqh_hit = true;
        if (sqh_on_fire)
            sqh_on_fire();
        return true;
    }
    sqh_left--;
    return false;
}

static int sqh_progress(void *arg)
{
    (void)arg;
    return sqh_tick() ? 1 : 0;
}

static int sqh_auth(void *arg, int action, const char *a, const char *b, const char *c,
                    const char *d)
{
    (void)arg;
    (void)action;
    (void)a;
    (void)b;
    (void)c;
    (void)d;
    return sqh_tick() ? SQLITE_DENY : SQLITE_OK;
}

static int sqh_commit(void *arg)
{
    (void)arg;
    sqh_hit = true;
    return 1;
}

static inline void sqh_blob7(sqlite3_context *ctx, int argc, sqlite3_value **argv)
{
    static const unsigned char seven[7] = {1, 2, 3, 4, 5, 6, 7};
    (void)argc;
    (void)argv;
    sqh_hit = true;
    sqlite3_result_blob(ctx, seven, 7, SQLITE_STATIC);
}

static inline void sqh_bloberr(sqlite3_context *ctx, int argc, sqlite3_value **argv)
{
    (void)argc;
    (void)argv;
    sqh_hit = true;
    sqlite3_result_error(ctx, "randomblob is broken", -1);
}

static inline void sqh_arm(sqlite3 *db, sqh_mode mode, long k)
{
    sqh_hit = false;
    sqh_left = -1;
    switch (mode) {
    case SQH_NONE:
        break;
    case SQH_INTERRUPT:
        sqh_left = k;
        sqlite3_progress_handler(db, 1, sqh_progress, NULL);
        break;
    case SQH_DENY:
        sqh_left = k;
        sqlite3_set_authorizer(db, sqh_auth, NULL);
        break;
    case SQH_VETO:
        sqlite3_commit_hook(db, sqh_commit, NULL);
        break;
    case SQH_BLOB7:
        sqlite3_create_function(db, "randomblob", 1, SQLITE_UTF8, NULL, sqh_blob7, NULL, NULL);
        break;
    case SQH_BLOBERR:
        sqlite3_create_function(db, "randomblob", 1, SQLITE_UTF8, NULL, sqh_bloberr, NULL, NULL);
        break;
    case SQH_BUSY_DEST:
        sqlite3_exec(db, "BEGIN IMMEDIATE", NULL, NULL, NULL);
        break;
    }
}

/* The arming of a connection that is closed or done with. */
static inline void sqh_unarm(sqlite3 *db)
{
    sqlite3_progress_handler(db, 0, NULL, NULL);
    sqlite3_set_authorizer(db, NULL, NULL);
    sqlite3_commit_hook(db, NULL, NULL);
    sqlite3_create_function(db, "randomblob", 1, SQLITE_UTF8, NULL, NULL, NULL, NULL);
    sqh_left = -1;
}

static int sqh_on_open(sqlite3 *db, char **msg, const sqlite3_api_routines *api)
{
    (void)msg;
    (void)api;
    if (sqh_new_mode != SQH_NONE) {
        sqh_hit = false;
        sqh_arm(db, sqh_new_mode, sqh_new_k);
        if (sqh_new_once)
            sqh_new_mode = SQH_NONE;
    }
    return SQLITE_OK;
}

/* Arm every connection opened from now on; sqh_disarm() ends it. */
static inline void sqh_arm_new(sqh_mode mode, long k)
{
    if (sqlite3_auto_extension((void (*)(void))sqh_on_open) != SQLITE_OK)
        vec_die("cannot register the auto extension");
    sqh_hit = false;
    sqh_left = -1;
    sqh_new_mode = mode;
    sqh_new_k = k;
    sqh_new_once = false;
}

/* Arm only the next connection opened (the cache that a rebuild makes, not the one made after it
   failed). */
static inline void sqh_arm_next(sqh_mode mode, long k)
{
    sqh_arm_new(mode, k);
    sqh_new_once = true;
}

static inline void sqh_disarm(void)
{
    sqh_new_mode = SQH_NONE;
    sqh_left = -1;
}

static bool sqh_fired(void)
{
    return sqh_hit;
}

/* The failures of a sweep: SQLite's allocator (every allocation in turn), the statements interrupted
   (every virtual machine instruction in turn) and the prepares denied (every authorizer call in turn). */
typedef enum { SW_ALLOC, SW_INTERRUPT, SW_DENY, SW_COUNT } sweep_kind;

static inline const char *sweep_label(sweep_kind kind)
{
    return kind == SW_ALLOC ? "allocation" : kind == SW_INTERRUPT ? "interrupt" : "denied prepare";
}

enum { SWEEP_MAX = 4000 };

/* Arm a connection, or every connection opened next when db is NULL. */
static inline void arm(sqlite3 *db, sweep_kind kind, long k)
{
    sqh_mode mode = kind == SW_INTERRUPT ? SQH_INTERRUPT : SQH_DENY;
    if (kind == SW_ALLOC)
        sq_fail_after(k);
    else if (db)
        sqh_arm(db, mode, k);
    else
        sqh_arm_new(mode, k);
}

/* Disarm; true when the k-th failure was made. */
static inline bool disarm(sqlite3 *db, sweep_kind kind)
{
    bool fired;
    if (kind == SW_ALLOC) {
        fired = sq_countdown < 0;
        sq_fail_after(-1);
        return fired;
    }
    fired = sqh_fired();
    sqh_disarm();
    if (db)
        sqh_unarm(db);
    return fired;
}

/* The error of an operation whose k-th SQLite failure was made, or OK when SQLite went on. */
static inline bool error_fits(wp_err e, sweep_kind kind)
{
    if (kind == SW_ALLOC)
        return e == WP_ERR_NO_MEMORY;
    return e == WP_ERR_CACHE;
}

#endif
