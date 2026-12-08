cmake_minimum_required(VERSION 3.20)
project(waypoint C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# Every harness run is built with these on (HARNESS.md, "Memory safety").
option(WAYPOINT_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(WAYPOINT_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

# H12: the core also as a shared library, for the Python harness (ctypes:
# harness/compare/core_adapter.py, WAYPOINT_CORE_LIB).  POSIX only; build
# it without WAYPOINT_SANITIZE (a sanitized library cannot be loaded into
# an unsanitized Python).
option(WAYPOINT_SHARED "Also build the core as a shared library for the Python harness" OFF)
if(WAYPOINT_SHARED)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

# Third-party code is built before the warning flags are set (it is not ours
# to change, third_party/*/README.md).
add_subdirectory(third_party/utf8proc)
add_subdirectory(third_party/sqlite)

if(MINGW)
  # MinGW's default printf is msvcrt's, which has no %zu; the C checks print
  # sizes with it.
  add_compile_definitions(__USE_MINGW_ANSI_STDIO=1)
  # gcc before 15 also checks a call to a builtin printf against msvcrt's
  # formats, whatever stdio.h declares (gcc bug 95130); mingw-w64 13's
  # headers expose it.  Without the builtins the check is the header's
  # gnu_printf one, so formats are still checked.
  add_compile_options(-fno-builtin-printf -fno-builtin-fprintf
                      -fno-builtin-snprintf -fno-builtin-vsnprintf)
endif()

if(MSVC)
  add_compile_options(/W4 /WX)
  # The C runtime's "use the _s functions" warnings; the core calls none of
  # those functions (layer 1), the C checks use fopen.
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Werror)
endif()

add_subdirectory(core)

enable_testing()
if(TARGET waypoint_core)
  add_subdirectory(harness/ctests)
endif()

add_executable(headers_compile harness/build_checks/headers_compile.c)
target_include_directories(headers_compile PRIVATE core/include)

# H3: the vendored SQLite is the pinned one, with the pinned options.
add_executable(sqlite_build harness/build_checks/sqlite_build.c)
target_link_libraries(sqlite_build PRIVATE sqlite3)
add_test(NAME sqlite_build COMMAND sqlite_build)
