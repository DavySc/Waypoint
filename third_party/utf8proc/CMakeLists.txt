# utf8proc 2.9.0, unchanged (README.md).  Static, inside the core.
add_library(utf8proc STATIC utf8proc.c)
target_compile_definitions(utf8proc PUBLIC UTF8PROC_STATIC)
target_include_directories(utf8proc SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
