# C checks of the core modules (docs/PLAN.md H4).  harness/ctests/<m>_test.c
# is built and run once core/src/<m>.c exists, so the test author can
# write a check before the builder writes the module.
find_package(Python3 3.13...<3.14 REQUIRED COMPONENTS Interpreter) # Unicode 15.1, as the core (gen.py checks)

# WO-3.02 (docs/PLAN.md, M3 wave 1): the cases of the store's change token in
# cache_test.c, store_test.c and folderchange_test.c need wp_cache_commits and
# wp_store_token_now.  They are compiled as soon as cache.h or store.h shows any
# trace of the token (so a half-done work order fails, it is not skipped), and
# not before, so that the other work orders of wave 1 build.  Remove this block
# and the #ifdef WP_HAS_CHANGE_TOKEN lines when WO-3.02 has merged.
foreach(header cache.h store.h)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
               ${PROJECT_SOURCE_DIR}/core/src/${header})
  file(READ ${PROJECT_SOURCE_DIR}/core/src/${header} wp_header_text)
  if(wp_header_text MATCHES "wp_cache_commits|wp_store_token|cache_serial")
    add_compile_definitions(WP_HAS_CHANGE_TOKEN=1)
  endif()
endforeach()

# WO-3.12: wp_change_folder and wp_change_folder_tapped do nothing outside Settings, so
# api_store_test.c and test_entries_test.c go to Settings (wp_show_view) first, once api_ui.c
# exists; before that wp_show_view is not there to call.  CONFIGURE_DEPENDS: the file appearing
# runs cmake again.
file(GLOB wp_api_ui CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/core/src/api_ui.c)
if(wp_api_ui)
  add_compile_definitions(WP_HAS_API_UI=1)
endif()

# WO-4.05 (docs/PLAN.md, M4 wave 2): the cases of the undo slots in actions_test.c and ui_test.c
# need wp_act.undo, wp_actions_move_to_next_day, wp_actions_undo and wp_core.undo.  They are
# compiled as soon as actions.h or core.h shows any trace of the slots (so a half-done work order
# fails, it is not skipped), and not before, so that the M3 core still passes the rest.  Remove this
# block and the #ifdef WP_HAS_UNDO_SLOTS lines when WO-4.05 has merged.
foreach(header actions.h core.h)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
               ${PROJECT_SOURCE_DIR}/core/src/${header})
  file(READ ${PROJECT_SOURCE_DIR}/core/src/${header} wp_header_text)
  if(wp_header_text MATCHES "wp_undo_slots|wp_actions_undo|wp_actions_move_to_next_day")
    add_compile_definitions(WP_HAS_UNDO_SLOTS=1)
  endif()
endforeach()

# WO-4.07, WO-4.08, WO-4.09 (docs/PLAN.md, M4 wave 3): the cases of the M4 screen (screen_test.c,
# api_ui_test.c), of the test entry points (test_entries_test.c) and of the controls and the panel
# in the refresh (api_ui_test.c, ui_test.c) are compiled as soon as the file or header of the work
# order shows any trace of its work (so a half-done work order fails, it is not skipped), and not
# before, so that the core of wave 2 still passes the rest.  Remove this block and the #ifdef lines
# when wave 3 has merged.
#   WP_HAS_M4_SCREEN    core/src/screen.c calls wp_offers_list or wp_undoline_*
#   WP_HAS_M4_ENTRIES   core/include/waypoint_test.h gives wp_test_user_action its result_json
#   WP_HAS_M4_CONTROLS  core/src/ui.c or api_ui.c calls wp_offers_*, wp_views_open_panel or the
#                       rules of Move and Undo
foreach(file src/screen.c src/ui.c src/api_ui.c include/waypoint_test.h)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
               ${PROJECT_SOURCE_DIR}/core/${file})
endforeach()
file(READ ${PROJECT_SOURCE_DIR}/core/src/screen.c wp_screen_text)
if(wp_screen_text MATCHES "wp_offers_list|wp_undoline_")
  add_compile_definitions(WP_HAS_M4_SCREEN=1)
endif()
file(READ ${PROJECT_SOURCE_DIR}/core/include/waypoint_test.h wp_test_header_text)
if(wp_test_header_text MATCHES "result_json")
  add_compile_definitions(WP_HAS_M4_ENTRIES=1)
endif()
file(READ ${PROJECT_SOURCE_DIR}/core/src/ui.c wp_ui_text)
file(READ ${PROJECT_SOURCE_DIR}/core/src/api_ui.c wp_api_ui_text)
if("${wp_ui_text}${wp_api_ui_text}" MATCHES
   "wp_offers_list|wp_offers_has|wp_views_open_panel|wp_actions_undo|wp_actions_move_to_next_day")
  add_compile_definitions(WP_HAS_M4_CONTROLS=1)
endif()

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
  elseif(module STREQUAL "lists")
    set(needs lists labels)
  elseif(module STREQUAL "items_patch")
    # items_patch_test.c checks items.c kept up to date by change (docs/PERF.md).
    set(needs items)
  elseif(module STREQUAL "ui")
    set(needs ui api_fields)
  elseif(module STREQUAL "sync")
    # sync_test.c (two devices on one folder) has no module of its own.
    set(needs api_store api_fields api_ui)
  endif()
  # lists_test.c (WO-3.06) also checks labels.h: it waits for both modules.
  # ui_test.c (WO-3.11) also checks api_fields.c (wp_field_changed, wp_field_enter).
  set(present TRUE)
  foreach(need ${needs})
    if(NOT EXISTS ${PROJECT_SOURCE_DIR}/core/src/${need}.c)
      set(present FALSE)
    endif()
  endforeach()
  if(present)
    add_executable(${name} ${src})
    # wp_fakes: the C fakes and, with scenario.h, the storage scenarios (H11).
    target_link_libraries(${name} PRIVATE waypoint_core wp_fakes)
    if(module STREQUAL "actions")
      # Every allocation of SQLite failing in turn (SQLite's lookaside is off) takes long under the
      # sanitizers on a shared machine: 12 minutes in one process, the long pole of every C job.
      # So it runs in five parts (vec.h, vec_parts) that `ctest -j` runs side by side: `actions`
      # the direct cases, actions-1of5 to actions-4of5 the rows dealt out in four (tools/wo-check
      # and tools/evidence count them as the module's).
      foreach(part RANGE 0 4)
        if(part EQUAL 0)
          set(test ${module})
        else()
          set(test ${module}-${part}of5)
        endif()
        add_test(NAME ${test} COMMAND ${name} ${WP_VECTORS} --part=${part}/5)
        # COST: ctest -j starts the long checks first (a fresh build has no timings of its own).
        set_tests_properties(${test} PROPERTIES FIXTURES_REQUIRED vectors TIMEOUT 1800 COST 150)
      endforeach()
    else()
      add_test(NAME ${module} COMMAND ${name} ${WP_VECTORS})
      set_tests_properties(${module} PROPERTIES FIXTURES_REQUIRED vectors TIMEOUT 600)
      if(module STREQUAL "api_ui")
        # Its statements interrupted in turn take long under the sanitizers on a shared machine.
        set_tests_properties(${module} PROPERTIES TIMEOUT 1800 COST 240)
      elseif(module STREQUAL "screen" OR module STREQUAL "test_entries")
        set_tests_properties(${module} PROPERTIES COST 100)
      endif()
    endif()
  endif()
endforeach()
