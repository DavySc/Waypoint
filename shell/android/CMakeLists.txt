# The Android shell's native part (docs/PLAN.md M9; spec/STACK.md: Kotlin,
# Jetpack Compose, the core through JNI).  Gradle builds it with the NDK
# (app/build.gradle.kts, externalNativeBuild) into libwaypoint.so.  On Linux
# it builds the checks of the native parts: cmake -S shell/android -B build/android-shell
#
# The core thread, its two queues and the screen copy are the Windows
# shell's (shell/windows/src: bridge.c, core_thread.c, snapshot.c,
# plat_thread.c), built here unchanged: they hold no Windows code on
# pthreads, and their TLA+ model and ThreadSanitizer tests cover both apps.
cmake_minimum_required(VERSION 3.20)
project(waypoint_android C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
# Everything ends up in libwaypoint.so.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(WAYPOINT_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
set(WPW_SRC ${WAYPOINT_ROOT}/shell/windows/src)

option(WPA_SANITIZE "AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(WPA_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()
option(WPA_TSAN "ThreadSanitizer (STYLE.md ARCH-3 item 6)" OFF)
if(WPA_TSAN)
  add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
  add_link_options(-fsanitize=thread)
endif()
# arc4random_buf, flock, pread: POSIX and BSD, outside strict C11.
add_compile_definitions(_DEFAULT_SOURCE)

# The core's two libraries, built before this project's warnings apply.
add_subdirectory(${WAYPOINT_ROOT}/third_party/utf8proc utf8proc)
add_subdirectory(${WAYPOINT_ROOT}/third_party/sqlite sqlite)

add_compile_options(-Wall -Wextra -Wpedantic -Werror)

# Which core the app runs on: the real core (core/, the default since the
# end of M3, as shell/windows), or "stub": the Windows shell's sample-data
# test aid, whose smoke test reaches what the core does not show yet.
add_subdirectory(${WAYPOINT_ROOT}/core core)
add_library(wpa_stub_core STATIC ${WAYPOINT_ROOT}/shell/windows/stub/stub_core.c)
target_include_directories(wpa_stub_core PUBLIC ${WAYPOINT_ROOT}/core/include)
set(WPA_CORE core CACHE STRING "core (core/), or stub: the sample-data test aid")
if(WPA_CORE STREQUAL "stub")
  set(WPA_CORE_LIB wpa_stub_core)
else()
  set(WPA_CORE_LIB waypoint_core)
endif()

find_package(Threads REQUIRED)
add_library(wpa_native STATIC
  src/host_posix.c src/screen_codec.c
  ${WPW_SRC}/bridge.c ${WPW_SRC}/snapshot.c ${WPW_SRC}/plat_thread.c ${WPW_SRC}/core_thread.c
  ${WPW_SRC}/wtf8.c)
target_include_directories(wpa_native PUBLIC src ${WPW_SRC} ${WAYPOINT_ROOT}/core/include)
target_link_libraries(wpa_native PUBLIC ${WPA_CORE_LIB} Threads::Threads)

if(ANDROID)
  add_library(waypoint SHARED src/jni.c)
  target_link_libraries(waypoint PRIVATE wpa_native log)
  # 16 KB pages (Android 15 and later).
  target_link_options(waypoint PRIVATE -Wl,-z,max-page-size=16384)
else()
  enable_testing()
  foreach(t host_posix codec native)
    add_executable(test_${t} tests/test_${t}.c)
    target_link_libraries(test_${t} PRIVATE wpa_native)
    add_test(NAME ${t} COMMAND test_${t} ${CMAKE_CURRENT_SOURCE_DIR}/tests/golden)
  endforeach()
  # The JNI file compiles against the JDK's jni.h too, so a mistake in it
  # shows on Linux before the NDK build.
  find_package(JNI COMPONENTS JVM)
  if(JNI_INCLUDE_DIRS)
    add_library(wpa_jni_check SHARED src/jni.c)
    target_include_directories(wpa_jni_check PRIVATE ${JNI_INCLUDE_DIRS})
    target_link_libraries(wpa_jni_check PRIVATE wpa_native)
  endif()
endif()
