/* H3: the vendored SQLite is the pinned one, built with the options of
 * docs/PLAN.md (third_party/sqlite/README.md), and works on this target:
 * it opens a database in memory, writes, reads back and commits.
 * Runs in every build, including MinGW under Wine and the NDK emulator. */
#include <sqlite3.h>
#include <stdio.h>
#include <string.h>

static int failures;

static void check(int ok, const char *what) {
    if (!ok) {
        printf("FAIL [H3]: %s\n", what);
        failures++;
    }
}

int main(void) {
    sqlite3 *db = NULL;
    sqlite3_stmt *st = NULL;

    check(strcmp(sqlite3_libversion(), "3.54.1") == 0, "library version is 3.54.1");
    check(strcmp(sqlite3_libversion(), SQLITE_VERSION) == 0, "header and library agree");
    check(strcmp(sqlite3_sourceid(), SQLITE_SOURCE_ID) == 0, "header and library source ids agree");
    check(sqlite3_threadsafe() == 0, "built with SQLITE_THREADSAFE=0");
    check(sqlite3_compileoption_used("OMIT_LOAD_EXTENSION") == 1, "built with SQLITE_OMIT_LOAD_EXTENSION");

    check(sqlite3_open(":memory:", &db) == SQLITE_OK, "opens a database in memory");
    check(sqlite3_exec(db,
                       "BEGIN; CREATE TABLE t(k TEXT PRIMARY KEY, v BLOB);"
                       "INSERT INTO t VALUES('a', x'00ff'); COMMIT;",
                       NULL, NULL, NULL) == SQLITE_OK,
          "creates, inserts and commits");
    check(sqlite3_prepare_v2(db, "SELECT v FROM t WHERE k = 'a'", -1, &st, NULL) == SQLITE_OK,
          "prepares a query");
    check(sqlite3_step(st) == SQLITE_ROW, "finds the row");
    check(sqlite3_column_bytes(st, 0) == 2 &&
              memcmp(sqlite3_column_blob(st, 0), "\x00\xff", 2) == 0,
          "reads the blob back byte for byte");
    sqlite3_finalize(st);
    check(sqlite3_close(db) == SQLITE_OK, "closes");

    if (failures == 0) {
        printf("sqlite build: ok (%s)\n", sqlite3_libversion());
    }
    return failures == 0 ? 0 : 1;
}
