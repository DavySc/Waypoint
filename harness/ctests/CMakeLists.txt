# C checks of the core modules (docs/PLAN.md H4).  harness/ctests/<m>_test.c
# is built and run once core/src/<m>.c exists, so the test author can
# write a check before the builder writes the module.
find_package(Python3 3.13 REQUIRED COMPONENTS Interpreter)

set(WP_VECTORS ${CMAKE_BINARY_DIR}/vectors)
add_test(NAME vectors
         COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/harness/vectors/gen.py ${WP_VECTORS})
set_tests_properties(vectors PROPERTIES FIXTURES_SETUP vectors)

# The C fakes are built here (before the checks link them) as well as
# their self-test; see harness/fakes/c.
add_subdirectory(${PROJECT_SOURCE_DIR}/harness/fakes/c ${CMAKE_BINARY_DIR}/harness/fakes/c)

file(GLOB WP_CTESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/*_test.c)
foreach(src ${WP_CTESTS})
  get_filename_component(name ${src} NAME_WE)
  string(REGEX REPLACE "_test$" "" module ${name})
  # golden_test.c (layer 6) needs the test entry points of WO-2.14, not a
  # module of its own.
  set(needs ${module})
  if(module STREQUAL "golden")
    set(needs test_entries)
  endif()
  if(EXISTS ${PROJECT_SOURCE_DIR}/core/src/${needs}.c)
    add_executable(${name} ${src})
    # wp_fakes: the C fakes and, with scenario.h, the storage scenarios (H11).
    target_link_libraries(${name} PRIVATE waypoint_core wp_fakes)
    add_test(NAME ${module} COMMAND ${name} ${WP_VECTORS})
    set_tests_properties(${module} PROPERTIES FIXTURES_REQUIRED vectors TIMEOUT 600)
  endif()
endforeach()
