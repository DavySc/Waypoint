# The core: every rule of spec/SPEC.md, one static library (spec/STACK.md).
# Every core/src/*.c file is part of it, so a work order adds a module
# without touching this file (docs/PLAN.md, scope check).
file(GLOB WAYPOINT_CORE_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c)

if(WAYPOINT_CORE_SOURCES)
  add_library(waypoint_core STATIC ${WAYPOINT_CORE_SOURCES})
  target_include_directories(waypoint_core PUBLIC include src)
  target_link_libraries(waypoint_core PUBLIC utf8proc sqlite3)
  # docs/STYLE.md CONV-1: the core alone also gets the conversion warnings.
  if(NOT MSVC)
    target_compile_options(waypoint_core PRIVATE -Wconversion -Wsign-conversion)
  endif()
endif()

# H12: the same sources as one shared library, libwaypoint.so, with the
# test entry points of waypoint_test.h (they are compiled into every build
# until the shells exist, docs/PLAN.md D-M2-8).
if(WAYPOINT_SHARED AND WAYPOINT_CORE_SOURCES)
  add_library(waypoint SHARED ${WAYPOINT_CORE_SOURCES})
  target_include_directories(waypoint PUBLIC include src)
  target_link_libraries(waypoint PRIVATE utf8proc sqlite3)
  if(NOT MSVC)
    target_compile_options(waypoint PRIVATE -Wconversion -Wsign-conversion)
  endif()
endif()
