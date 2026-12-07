# The core: every rule of spec/SPEC.md, one static library (spec/STACK.md).
# List each source file here by name.
set(WAYPOINT_CORE_SOURCES
)

if(WAYPOINT_CORE_SOURCES)
  add_library(waypoint_core STATIC ${WAYPOINT_CORE_SOURCES})
  target_include_directories(waypoint_core PUBLIC include)
endif()
