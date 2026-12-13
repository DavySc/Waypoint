# The Windows shell (docs/PLAN.md M8; spec/STACK.md: Win32, Direct2D,
# DirectWrite).  Its own project, so that it builds without the core's
# harness:  cmake -S shell/windows -B build/shell
#
# On Windows (MSVC, or MinGW cross-built) it makes waypoint.exe.  Everywhere
# it makes the checks of the parts that have no Windows in them: the queues
# (under ThreadSanitizer with -DWPW_TSAN=ON), the screen copy, the layout
# and the icon paths.
cmake_minimum_required(VERSION 3.20)
cmake_policy(SET CMP0091 NEW)
project(waypoint_windows C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# One C runtime for every target, linked in statically: the zip is one exe.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(WAYPOINT_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)

option(WPW_SANITIZE "AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(WPW_TSAN "ThreadSanitizer (STYLE.md ARCH-3 item 6)" OFF)
if(WPW_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()
if(WPW_TSAN)
  add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
  add_link_options(-fsanitize=thread)
endif()

if(MINGW)
  add_compile_definitions(__USE_MINGW_ANSI_STDIO=1)
  # gcc bug 95130, as in the root CMakeLists.txt.
  add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:-fno-builtin-printf>
                      $<$<COMPILE_LANGUAGE:C,CXX>:-fno-builtin-fprintf>
                      $<$<COMPILE_LANGUAGE:C,CXX>:-fno-builtin-snprintf>
                      $<$<COMPILE_LANGUAGE:C,CXX>:-fno-builtin-vsnprintf>)
endif()

# The real core's third-party code is built before the warning flags are
# set, as in the root CMakeLists.txt (it is not ours to change).
add_subdirectory(${WAYPOINT_ROOT}/third_party/utf8proc utf8proc)
add_subdirectory(${WAYPOINT_ROOT}/third_party/sqlite sqlite)

# C and C++ only: the resource compiler takes none of these.
if(MSVC)
  add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/W4> $<$<COMPILE_LANGUAGE:C,CXX>:/WX>
                      $<$<COMPILE_LANGUAGE:C,CXX>:/utf-8>)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
  add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:-Wall> $<$<COMPILE_LANGUAGE:C,CXX>:-Wextra>
                      $<$<COMPILE_LANGUAGE:C,CXX>:-Wpedantic> $<$<COMPILE_LANGUAGE:C,CXX>:-Werror>)
endif()

# The real core (core/), always built, so that it is compiled with this
# project's flags on MSVC and MinGW; and the stub core: a test aid with
# sample data that keeps nothing (stub/stub_core.c).  The checks of the
# queues, the screen copy and the layout run on the stub, where the
# screens are known; the app runs on WPW_CORE, the real core since the
# end of M3 (docs/PLAN.md D-M3-7); that line also turns on the pre-release
# zip (.github/workflows/windows-shell.yml).
add_subdirectory(${WAYPOINT_ROOT}/core core)
add_library(wpw_stub_core STATIC stub/stub_core.c)
target_include_directories(wpw_stub_core PUBLIC ${WAYPOINT_ROOT}/core/include)
set(WPW_CORE core CACHE STRING "core (core/), or stub: the sample-data test aid")
# The release tag CI gives the builds it publishes (src/update.h); empty
# for every other build, which then never updates itself.
set(WPW_RELEASE "" CACHE STRING "windows-YYYYMMDD-HHMM-sha, or empty")
if(WPW_CORE STREQUAL "stub")
  set(WPW_CORE_LIB wpw_stub_core)
else()
  set(WPW_CORE_LIB waypoint_core)
endif()

# The parts with no Windows in them.  They call the core but link none:
# each program picks one.
add_library(wpw_portable STATIC
  src/bridge.c src/snapshot.c src/plat_thread.c src/core_thread.c src/ui.c src/drag.c src/fit.c src/icons.c src/wtf8.c)
target_include_directories(wpw_portable PUBLIC src ${WAYPOINT_ROOT}/core/include)
if(NOT WIN32)
  find_package(Threads REQUIRED)
  target_link_libraries(wpw_portable PUBLIC Threads::Threads)
endif()

enable_testing()
foreach(t snapshot bridge core_thread ui drag fit icons wtf8)
  add_executable(test_${t} tests/test_${t}.c)
  target_link_libraries(test_${t} PRIVATE wpw_portable wpw_stub_core)
  add_test(NAME ${t} COMMAND test_${t})
endforeach()
# The updater's decisions (src/update.c): they read GitHub's JSON with the
# core's parser (ARCH-1), the one place the shell uses a core-internal
# module, so they need the real core.
add_library(wpw_update STATIC src/update.c)
target_include_directories(wpw_update PUBLIC src PRIVATE ${WAYPOINT_ROOT}/core/src)
target_link_libraries(wpw_update PUBLIC waypoint_core)
add_executable(test_update tests/test_update.c)
target_link_libraries(test_update PRIVATE wpw_update)
add_test(NAME update COMMAND test_update ${CMAKE_CURRENT_SOURCE_DIR}/tests/data)
if(NOT MSVC)
  target_link_libraries(test_ui PRIVATE m)
  target_link_libraries(test_drag PRIVATE m)
endif()
# tools/preview.c: the layout drawn with cairo on Linux, to compare with
# the design without Windows (a development aid; CI uploads its PNGs).
if(NOT WIN32)
  find_package(PkgConfig QUIET)
  if(PKG_CONFIG_FOUND)
    pkg_check_modules(WPW_CAIRO QUIET IMPORTED_TARGET cairo freetype2)
  endif()
  if(WPW_CAIRO_FOUND)
    add_executable(wpw_preview tools/preview.c)
    target_link_libraries(wpw_preview PRIVATE wpw_portable wpw_stub_core PkgConfig::WPW_CAIRO m)
  endif()
endif()

# The core thread on the real core, with the harness's fake host.
if(WPW_CORE STREQUAL "core")
  add_library(wpw_fakes STATIC ${WAYPOINT_ROOT}/harness/fakes/c/fakes.c)
  target_include_directories(wpw_fakes PUBLIC ${WAYPOINT_ROOT}/harness/fakes/c
                                              ${WAYPOINT_ROOT}/core/include)
  add_executable(test_real_core tests/test_real_core.c)
  target_link_libraries(test_real_core PRIVATE wpw_portable waypoint_core wpw_fakes)
  add_test(NAME real_core COMMAND test_real_core)
endif()

if(WIN32)
  enable_language(CXX)
  enable_language(RC)
  set(CMAKE_CXX_STANDARD 17)
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  # waypoint.exe runs on WPW_CORE.  waypoint_stub.exe (only when that is the
  # real core) runs on the stub's sample data: a test aid whose smoke test
  # reaches the parts the core does not show yet (panel, undo lines); it is
  # never published.
  set(WPW_APPS waypoint)
  if(NOT WPW_CORE STREQUAL "stub")
    list(APPEND WPW_APPS waypoint_stub)
  endif()
  foreach(app ${WPW_APPS})
    add_executable(${app} WIN32 src/main.c src/host_win.c src/render.cpp src/watch.c src/instance.c
                   src/placement.c src/install.c src/updater.c src/startup.c res/waypoint.rc)
    target_include_directories(${app} PRIVATE src res)
    target_compile_definitions(${app} PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
    if(app STREQUAL "waypoint" AND NOT WPW_RELEASE STREQUAL "")
      target_compile_definitions(${app} PRIVATE WPW_RELEASE="${WPW_RELEASE}")
    endif()
    if(app STREQUAL "waypoint")
      set(lib ${WPW_CORE_LIB})
    else()
      set(lib wpw_stub_core)
    endif()
    target_link_libraries(${app} PRIVATE wpw_portable wpw_update ${lib} d2d1 dwrite windowscodecs
                          ole32 uuid user32 gdi32 shell32 advapi32 bcrypt dwmapi winhttp)
    if(MSVC)
      # One C++ file, the Direct2D and DirectWrite glue (README.md): no
      # exceptions or RTTI are used.
      target_compile_options(${app} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/EHs-c- /GR->)
      # res/waypoint.rc carries the manifest.
      target_link_options(${app} PRIVATE /MANIFEST:NO)
    else()
      target_compile_options(${app} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti>)
      target_link_options(${app} PRIVATE -static -municode)
    endif()
  endforeach()
  # The desktop around the window (src/desk.h): starts waypoint.exe in
  # processes of its own.  Run on real Windows only (WIN-1): under Wine in
  # CI there is no display for ctest.
  add_executable(test_desktop tests/test_desktop.c)
  target_include_directories(test_desktop PRIVATE src tests)
  target_compile_definitions(test_desktop PRIVATE _WIN32_WINNT=0x0A00 WINVER=0x0A00)
  target_link_libraries(test_desktop PRIVATE ole32 uuid shell32 user32 bcrypt)
  if(NOT MSVC)
    target_link_options(test_desktop PRIVATE -municode)
  endif()
  add_dependencies(test_desktop waypoint)
  if(MSVC)
    add_test(NAME desktop COMMAND test_desktop $<TARGET_FILE:waypoint>)
    set_tests_properties(desktop PROPERTIES TIMEOUT 600)
  endif()
  # The app's resources (fonts) sit next to the .rc file.
  set_source_files_properties(res/waypoint.rc PROPERTIES OBJECT_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/fonts/Figtree.ttf;${CMAKE_CURRENT_SOURCE_DIR}/fonts/Fraunces.ttf;${CMAKE_CURRENT_SOURCE_DIR}/res/waypoint.ico;${CMAKE_CURRENT_SOURCE_DIR}/res/waypoint.manifest")
endif()
