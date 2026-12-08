# The C fakes of the four host interfaces (docs/PLAN.md H11), for the C
# checks; not part of the core.  Built with the project's warning flags.
add_library(wp_fakes STATIC fakes.c)
target_include_directories(wp_fakes PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
                                           ${PROJECT_SOURCE_DIR}/core/include)

# Their self-test, and the check that storage.tsv holds only rows the
# scenario runner (harness/ctests/scenario.h) knows.
add_executable(fakes_test fakes_test.c)
target_include_directories(fakes_test PRIVATE ${PROJECT_SOURCE_DIR}/harness/ctests)
target_link_libraries(fakes_test PRIVATE wp_fakes sqlite3)
add_test(NAME fakes COMMAND fakes_test ${WP_VECTORS})
set_tests_properties(fakes PROPERTIES FIXTURES_REQUIRED vectors TIMEOUT 600)
