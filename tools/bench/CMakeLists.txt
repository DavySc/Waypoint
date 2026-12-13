# The perf bench (docs/PERF.md).  Not a check: CI runs it outside all-green
# (.github/workflows/evidence.yml, job perf) and the gate report shows its numbers.
add_executable(bench bench.c)
target_link_libraries(bench PRIVATE waypoint_core)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
  target_compile_options(bench PRIVATE -Wno-format-truncation) # paths are checked by length at use
endif()
