# SQLite 3.54.1

The cache's database (`spec/STACK.md`, SPEC 1.5 and 1.9), pinned for
every build: gcc, clang, MinGW, MSVC and the Android NDK.

`sqlite3.c`, `sqlite3.h` and `sqlite3ext.h` are the unchanged
amalgamation of SQLite 3.54.1:

    SQLITE_SOURCE_ID "2026-10-16 14:45:20 555e07ef33f69a0957d24d8e555b702464a131d6f1607f4c3c1e4551e8e6ca76"

| file | sha256 |
|---|---|
| `sqlite3.c` | `0c657666d819f261cc4007526ad57e1669de9949df7a8ea847aa284a2bf0ee52` |
| `sqlite3.h` | `d6c84557261893439b341d2e6c35187ae3ea24fbfd843ad94616f72d89242b8c` |
| `sqlite3ext.h` | `48963abfefb41ac329ef9d706acb5eadba952a99a748285c9ded6b5e0942721b` (unused by the core; kept with the amalgamation) |

Where they came from: sqlite.org could not be reached from the build
container, so the files were taken from the `libsqlite3-sys` 0.40.0 crate
(crates.io), which bundles the plain amalgamation, and checked against a
second, independent copy: `better-sqlite3` 13.2.0 (npm) regenerates the
amalgamation with `SQLITE_ENABLE_UPDATE_DELETE_LIMIT`; its `sqlite3.h` is
byte-identical and its `sqlite3.c` differs only in the parser generated
from `parse.y` with that option.  When sqlite.org is reachable, the
`sqlite-amalgamation-3540100.zip` of the 3.54.1 release should hold the
same bytes; an upgrade takes the files from there.

Built with `SQLITE_THREADSAFE=0` and `SQLITE_OMIT_LOAD_EXTENSION`
(`CMakeLists.txt`), without the project's warning flags; never edited
here.  `harness/build_checks/sqlite_build.c` checks the version and those
options in every build.

SQLite is in the public domain (https://sqlite.org/copyright.html).
