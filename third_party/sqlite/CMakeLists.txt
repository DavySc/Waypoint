# SQLite 3.54.1 amalgamation, unchanged (README.md).  Static, linked into
# the core; built before the project's warning flags are set.
add_library(sqlite3 STATIC sqlite3.c)
# The options of docs/PLAN.md, harness item H3: the core is called from
# one thread (STYLE.md), and loads no extension.  PUBLIC, so the core and
# the checks see the same sqlite3.h settings the library was built with.
target_compile_definitions(sqlite3 PUBLIC SQLITE_THREADSAFE=0 SQLITE_OMIT_LOAD_EXTENSION)
target_include_directories(sqlite3 SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
if(NOT MSVC)
  # Third-party code: no warnings of ours, and none of its own on the log.
  target_compile_options(sqlite3 PRIVATE -w)
else()
  target_compile_options(sqlite3 PRIVATE /W0)
endif()
# The unix VFS calls fdatasync/fsync etc. from libc; nothing else to link
# with THREADSAFE=0 and no extension loading, except libm on some libcs.
if(UNIX AND NOT APPLE AND NOT ANDROID)
  find_library(WP_LIBM m)
  if(WP_LIBM)
    target_link_libraries(sqlite3 PUBLIC ${WP_LIBM})
  endif()
endif()
