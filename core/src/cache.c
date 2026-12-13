#include "cache.h"

#include <sqlite3.h>
#include <string.h>

#include "buf.h"

enum { WP_CACHE_SCHEMA = 1, WP_CACHE_ID_LEN = 16 };

struct wp_cache {
    sqlite3 *db;
    wp_cache_faults *faults;
    wp_arena *arena;
    uint64_t commits;
    /* The change journal (wp_cache_note): the last WP_CACHE_JOURNAL item ids, a ring. */
    uint64_t changes;
    uint8_t journal[WP_CACHE_JOURNAL][WP_CACHE_JOURNAL_ID];
    uint8_t journal_len[WP_CACHE_JOURNAL];
};

static const char WP_CACHE_SCHEMA_SQL[] =
    "CREATE TABLE meta(key TEXT PRIMARY KEY, value) WITHOUT ROWID;"
    "CREATE TABLE entries(item BLOB NOT NULL, field BLOB NOT NULL, l INTEGER NOT NULL, "
    "c INTEGER NOT NULL, d TEXT NOT NULL, value BLOB NOT NULL, "
    "PRIMARY KEY(item, field)) WITHOUT ROWID;"
    "CREATE INDEX entries_lc ON entries(l, c);"
    "CREATE TABLE logs(name BLOB PRIMARY KEY, pos INTEGER NOT NULL, head INTEGER NOT NULL) "
    "WITHOUT ROWID;";

/* One query that says whether this is a cache of this schema: the tables
   and meta keys exist, schema = 1, the install id (when given), and the
   generation. */
static const char WP_CACHE_CHECK_SQL[] =
    "SELECT (SELECT count(*) FROM sqlite_master WHERE type = 'table' "
    "AND name IN ('meta', 'entries', 'logs')), "
    "(SELECT count(*) FROM meta WHERE key IN ('schema', 'install', 'damaged', 'generation')), "
    "(SELECT value FROM meta WHERE key = 'schema'), "
    "(SELECT value FROM meta WHERE key = 'install'), "
    "(SELECT value FROM meta WHERE key = 'generation')";

static wp_err rc_err(int rc)
{
    return rc == SQLITE_NOMEM ? WP_ERR_NO_MEMORY : WP_ERR_CACHE;
}

static wp_err run(sqlite3 *db, const char *sql)
{
    int rc = sqlite3_exec(db, sql, NULL, NULL, NULL);
    return rc == SQLITE_OK ? WP_ERR_OK : rc_err(rc);
}

static wp_err set_pragmas(sqlite3 *db)
{
    return run(db, "PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL;");
}

/* Counts one transaction against the faults: true when it must fail. */
static bool fault_hits(wp_cache_faults *faults)
{
    if (!faults)
        return false;
    if (faults->good > 0) {
        faults->good--;
        return false;
    }
    if (faults->failing > 0) {
        faults->failing--;
        return true;
    }
    return false;
}

/* The wp_cache of an open connection; it takes the connection on success. */
static wp_err make_cache(sqlite3 *db, wp_cache_faults *faults, wp_cache **cache)
{
    wp_arena *arena = NULL;
    wp_err e = wp_arena_new(&arena);
    if (e != WP_ERR_OK)
        return e;
    wp_cache *c = wp_arena_alloc(arena, sizeof *c);
    if (!c) {
        wp_arena_free(arena);
        return WP_ERR_NO_MEMORY;
    }
    c->db = db;
    c->faults = faults;
    c->arena = arena;
    c->commits = 0;
    c->changes = 0;
    *cache = c;
    return WP_ERR_OK;
}

/* Whether `db` is a cache of schema 1 (and of `id` when it is not NULL);
   its generation. */
static wp_err check_cache(sqlite3 *db, const char *id, bool *ok, uint64_t *generation)
{
    sqlite3_stmt *st = NULL;
    int rc = sqlite3_prepare_v2(db, WP_CACHE_CHECK_SQL, -1, &st, NULL);
    if (rc != SQLITE_OK) {
        *ok = false;
        return rc == SQLITE_NOMEM ? WP_ERR_NO_MEMORY : WP_ERR_OK;
    }
    rc = sqlite3_step(st);
    bool good = false;
    uint64_t gen = 0;
    if (rc == SQLITE_ROW) {
        good = sqlite3_column_int64(st, 0) == 3 && sqlite3_column_int64(st, 1) == 4 &&
               sqlite3_column_type(st, 2) == SQLITE_INTEGER &&
               sqlite3_column_int64(st, 2) == WP_CACHE_SCHEMA &&
               sqlite3_column_type(st, 3) == SQLITE_TEXT &&
               sqlite3_column_type(st, 4) == SQLITE_INTEGER;
        if (good && id) {
            /* The column is TEXT: NULL is the conversion to UTF-8 running out of memory. */
            const char *got = (const char *)sqlite3_column_text(st, 3);
            if (got == NULL)
                rc = SQLITE_NOMEM;
            good = got != NULL && sqlite3_column_bytes(st, 3) == WP_CACHE_ID_LEN &&
                   memcmp(got, id, WP_CACHE_ID_LEN) == 0;
        }
        gen = (uint64_t)sqlite3_column_int64(st, 4);
    }
    sqlite3_finalize(st);
    *ok = good;
    *generation = gen;
    return rc == SQLITE_NOMEM ? WP_ERR_NO_MEMORY : WP_ERR_OK;
}

wp_err wp_cache_open(const char *path, const char install_id[17], wp_cache_faults *faults,
                     bool *usable, wp_cache **cache)
{
    if (strcmp(path, ":memory:") == 0) {
        *usable = false;
        return WP_ERR_OK;
    }
    sqlite3 *db = NULL;
    int rc = sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE, NULL);
    wp_err e = rc == SQLITE_OK ? WP_ERR_OK : (rc == SQLITE_NOMEM ? WP_ERR_NO_MEMORY : WP_ERR_OK);
    bool ok = false;
    uint64_t generation = 0;
    if (rc == SQLITE_OK)
        e = check_cache(db, install_id, &ok, &generation);
    if (e == WP_ERR_OK && ok) {
        e = set_pragmas(db);
        ok = e == WP_ERR_OK;
        if (e == WP_ERR_CACHE)
            e = WP_ERR_OK;
    }
    if (e == WP_ERR_OK && ok)
        e = make_cache(db, faults, cache);
    if (e != WP_ERR_OK || !ok)
        sqlite3_close(db);
    if (e != WP_ERR_OK)
        return e;
    *usable = ok;
    return WP_ERR_OK;
}

/* SQLite's randomblob(8) as the generation. */
static wp_err store_generation(sqlite3 *db)
{
    sqlite3_stmt *st = NULL;
    int rc = sqlite3_prepare_v2(db, "SELECT randomblob(8)", -1, &st, NULL);
    if (rc != SQLITE_OK)
        return rc_err(rc);
    rc = sqlite3_step(st);
    uint64_t gen = 0;
    if (rc == SQLITE_ROW && sqlite3_column_bytes(st, 0) == 8) {
        const uint8_t *b = sqlite3_column_blob(st, 0);
        for (size_t i = 0; i < 8; i++)
            gen = (gen << 8) | b[i];
        gen &= UINT64_MAX >> 1;
    } else {
        rc = rc == SQLITE_ROW ? SQLITE_ERROR : rc;
    }
    sqlite3_finalize(st);
    if (rc != SQLITE_ROW)
        return rc_err(rc);
    rc = sqlite3_prepare_v2(db, "INSERT INTO meta(key, value) VALUES('generation', ?1)", -1, &st,
                            NULL);
    if (rc != SQLITE_OK)
        return rc_err(rc);
    sqlite3_bind_int64(st, 1, (int64_t)gen);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? WP_ERR_OK : rc_err(rc);
}

static wp_err store_install(sqlite3 *db, const char *id)
{
    sqlite3_stmt *st = NULL;
    int rc =
        sqlite3_prepare_v2(db, "INSERT INTO meta(key, value) VALUES('install', ?1)", -1, &st, NULL);
    if (rc != SQLITE_OK)
        return rc_err(rc);
    sqlite3_bind_text(st, 1, id, WP_CACHE_ID_LEN, SQLITE_STATIC);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? WP_ERR_OK : rc_err(rc);
}

/* The body of create, inside its transaction. */
static wp_err fill_new(sqlite3 *db, const char *id)
{
    wp_err e = run(db, WP_CACHE_SCHEMA_SQL);
    if (e == WP_ERR_OK)
        e = run(db, "INSERT INTO meta(key, value) VALUES('schema', 1), ('damaged', 0)");
    if (e == WP_ERR_OK)
        e = store_install(db, id);
    if (e == WP_ERR_OK)
        e = store_generation(db);
    return e;
}

wp_err wp_cache_create(const char *path, const char install_id[17], wp_cache_faults *faults,
                       wp_cache **cache)
{
    if (fault_hits(faults))
        return WP_ERR_CACHE;
    sqlite3 *db = NULL;
    int rc = sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL);
    wp_err e = rc == SQLITE_OK ? WP_ERR_OK : rc_err(rc);
    if (e == WP_ERR_OK)
        e = set_pragmas(db);
    if (e == WP_ERR_OK)
        e = run(db, "BEGIN IMMEDIATE");
    if (e == WP_ERR_OK) {
        e = fill_new(db, install_id);
        if (e == WP_ERR_OK)
            e = run(db, "COMMIT");
        if (e != WP_ERR_OK)
            sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
    }
    if (e == WP_ERR_OK) {
        e = make_cache(db, faults, cache);
        if (e == WP_ERR_OK)
            (*cache)->commits = 1;
    }
    if (e != WP_ERR_OK)
        sqlite3_close(db);
    return e;
}

wp_err wp_cache_copy(wp_cache *cache, const char *path, wp_cache_faults *faults, wp_cache **copy)
{
    sqlite3 *db = NULL;
    int rc = sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, NULL);
    wp_err e = rc == SQLITE_OK ? WP_ERR_OK : rc_err(rc);
    if (e == WP_ERR_OK) {
        sqlite3_backup *bk = sqlite3_backup_init(db, "main", cache->db, "main");
        if (!bk) {
            e = rc_err(sqlite3_errcode(db));
        } else {
            rc = sqlite3_backup_step(bk, -1);
            int fin = sqlite3_backup_finish(bk);
            if (rc != SQLITE_DONE)
                e = rc_err(rc);
            else if (fin != SQLITE_OK)
                e = rc_err(fin);
        }
    }
    if (e == WP_ERR_OK)
        e = set_pragmas(db);
    if (e == WP_ERR_OK)
        e = make_cache(db, faults, copy);
    if (e != WP_ERR_OK)
        sqlite3_close(db);
    return e;
}

void wp_cache_close(wp_cache *cache)
{
    if (!cache)
        return;
    wp_arena *arena = cache->arena;
    sqlite3_close(cache->db);
    wp_arena_free(arena);
}

wp_err wp_cache_begin(wp_cache *cache)
{
    if (fault_hits(cache->faults))
        return WP_ERR_CACHE;
    return run(cache->db, "BEGIN IMMEDIATE");
}

wp_err wp_cache_commit(wp_cache *cache)
{
    const int rc = sqlite3_exec(cache->db, "COMMIT", NULL, NULL, NULL);
    if (rc == SQLITE_OK) {
        cache->commits++;
        return WP_ERR_OK;
    }
    sqlite3_exec(cache->db, "ROLLBACK", NULL, NULL, NULL);
    return rc_err(rc);
}

uint64_t wp_cache_commits(const wp_cache *cache)
{
    return cache->commits;
}

void wp_cache_note(wp_cache *cache, const uint8_t *item, size_t len)
{
    size_t slot = (size_t)(cache->changes % WP_CACHE_JOURNAL);
    /* A longer id is no id of section 2's kinds; it is noted as no item. */
    size_t n = len <= WP_CACHE_JOURNAL_ID ? len : 0;
    if (n > 0)
        memcpy(cache->journal[slot], item, n);
    cache->journal_len[slot] = (uint8_t)n;
    cache->changes++;
}

uint64_t wp_cache_changes(const wp_cache *cache)
{
    return cache->changes;
}

bool wp_cache_changed(const wp_cache *cache, uint64_t index, const uint8_t **item, size_t *len)
{
    if (index >= cache->changes || cache->changes - index > WP_CACHE_JOURNAL)
        return false;
    size_t slot = (size_t)(index % WP_CACHE_JOURNAL);
    *item = cache->journal[slot];
    *len = cache->journal_len[slot];
    return true;
}

void wp_cache_rollback(wp_cache *cache)
{
    sqlite3_exec(cache->db, "ROLLBACK", NULL, NULL, NULL);
}

struct sqlite3 *wp_cache_db(wp_cache *cache)
{
    return cache->db;
}

wp_err wp_cache_position(wp_cache *cache, const char *log, bool *found, uint64_t *pos,
                         uint32_t *head)
{
    sqlite3_stmt *st = NULL;
    int rc =
        sqlite3_prepare_v2(cache->db, "SELECT pos, head FROM logs WHERE name = ?1", -1, &st, NULL);
    if (rc != SQLITE_OK)
        return rc_err(rc);
    sqlite3_bind_blob64(st, 1, log, strlen(log), SQLITE_STATIC);
    rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) {
        *found = true;
        *pos = (uint64_t)sqlite3_column_int64(st, 0);
        *head = (uint32_t)(sqlite3_column_int64(st, 1) & 0xffffffff);
    } else if (rc == SQLITE_DONE) {
        *found = false;
    }
    sqlite3_finalize(st);
    return rc == SQLITE_ROW || rc == SQLITE_DONE ? WP_ERR_OK : rc_err(rc);
}

wp_err wp_cache_set_position(wp_cache *cache, const char *log, uint64_t pos, uint32_t head)
{
    sqlite3_stmt *st = NULL;
    int rc = sqlite3_prepare_v2(cache->db,
                                "INSERT INTO logs(name, pos, head) VALUES(?1, ?2, ?3) "
                                "ON CONFLICT(name) DO UPDATE SET pos = excluded.pos, "
                                "head = excluded.head",
                                -1, &st, NULL);
    if (rc != SQLITE_OK)
        return rc_err(rc);
    sqlite3_bind_blob64(st, 1, log, strlen(log), SQLITE_STATIC);
    sqlite3_bind_int64(st, 2, (int64_t)pos);
    sqlite3_bind_int64(st, 3, (int64_t)head);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? WP_ERR_OK : rc_err(rc);
}

wp_err wp_cache_forget_positions(wp_cache *cache)
{
    if (fault_hits(cache->faults))
        return WP_ERR_CACHE;
    wp_err e = run(cache->db, "BEGIN IMMEDIATE");
    if (e != WP_ERR_OK)
        return e;
    e = run(cache->db, "DELETE FROM logs");
    if (e != WP_ERR_OK) {
        wp_cache_rollback(cache);
        return e;
    }
    return wp_cache_commit(cache);
}

wp_err wp_cache_damaged(wp_cache *cache, int64_t *n)
{
    sqlite3_stmt *st = NULL;
    int rc = sqlite3_prepare_v2(cache->db, "SELECT value FROM meta WHERE key = 'damaged'", -1, &st,
                                NULL);
    if (rc != SQLITE_OK)
        return rc_err(rc);
    rc = sqlite3_step(st);
    if (rc == SQLITE_ROW)
        *n = sqlite3_column_int64(st, 0);
    sqlite3_finalize(st);
    return rc == SQLITE_ROW ? WP_ERR_OK : rc_err(rc == SQLITE_DONE ? SQLITE_ERROR : rc);
}

wp_err wp_cache_set_damaged(wp_cache *cache, int64_t n)
{
    sqlite3_stmt *st = NULL;
    int rc = sqlite3_prepare_v2(cache->db, "UPDATE meta SET value = ?1 WHERE key = 'damaged'", -1,
                                &st, NULL);
    if (rc != SQLITE_OK)
        return rc_err(rc);
    sqlite3_bind_int64(st, 1, n);
    rc = sqlite3_step(st);
    sqlite3_finalize(st);
    return rc == SQLITE_DONE ? WP_ERR_OK : rc_err(rc);
}

wp_err wp_cache_is_empty(wp_cache *cache, bool *empty)
{
    sqlite3_stmt *st = NULL;
    int rc = sqlite3_prepare_v2(cache->db,
                                "SELECT NOT EXISTS(SELECT 1 FROM entries) "
                                "AND NOT EXISTS(SELECT 1 FROM logs WHERE pos > 0)",
                                -1, &st, NULL);
    if (rc != SQLITE_OK)
        return rc_err(rc);
    rc = sqlite3_step(st);
    if (rc == SQLITE_ROW)
        *empty = sqlite3_column_int(st, 0) != 0;
    sqlite3_finalize(st);
    return rc == SQLITE_ROW ? WP_ERR_OK : rc_err(rc == SQLITE_DONE ? SQLITE_ERROR : rc);
}

wp_err wp_cache_peek(const char *path, bool *exists, uint64_t *generation,
                     void (*each_log)(void *arg, const char *name, uint64_t pos, uint32_t head),
                     void *arg)
{
    sqlite3 *db = NULL;
    int rc = sqlite3_open_v2(path, &db, SQLITE_OPEN_READONLY, NULL);
    wp_err e = WP_ERR_OK;
    bool ok = false;
    uint64_t gen = 0;
    if (rc == SQLITE_OK)
        e = check_cache(db, NULL, &ok, &gen);
    else if (rc == SQLITE_NOMEM)
        e = WP_ERR_NO_MEMORY;
    if (e == WP_ERR_OK && ok && each_log) {
        sqlite3_stmt *st = NULL;
        rc = sqlite3_prepare_v2(db, "SELECT name, pos, head FROM logs", -1, &st, NULL);
        if (rc != SQLITE_OK) {
            e = rc_err(rc);
        } else {
            while ((rc = sqlite3_step(st)) == SQLITE_ROW)
                each_log(arg, (const char *)sqlite3_column_text(st, 0),
                         (uint64_t)sqlite3_column_int64(st, 1),
                         (uint32_t)(sqlite3_column_int64(st, 2) & 0xffffffff));
            if (rc != SQLITE_DONE)
                e = rc_err(rc);
        }
        sqlite3_finalize(st);
    }
    sqlite3_close(db);
    if (e != WP_ERR_OK)
        return e;
    *exists = ok;
    if (ok && generation)
        *generation = gen;
    return WP_ERR_OK;
}
