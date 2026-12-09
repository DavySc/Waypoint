# H18 (docs/PLAN.md, "Quality evidence"): fuzz targets for the line parser (1.3) and value
# validation (1.6).  With clang: libFuzzer programs fuzz_<t> (with ASan and UBSan).  With any
# compiler: fuzz_<t>_replay, which runs each file of the committed corpus harness/fuzz/corpus/<t>
# once (ctest fuzz_<t>_corpus), so gcc tries every input clang found too (STYLE.md TEST-4).
foreach(t line values)
  file(GLOB corpus CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/corpus/${t}/*)
  add_executable(fuzz_${t}_replay fuzz_${t}.c replay_main.c)
  target_link_libraries(fuzz_${t}_replay PRIVATE waypoint_core)
  add_test(NAME fuzz_${t}_corpus COMMAND fuzz_${t}_replay ${corpus})
  if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    add_executable(fuzz_${t} fuzz_${t}.c)
    target_link_libraries(fuzz_${t} PRIVATE waypoint_core)
    target_compile_options(fuzz_${t} PRIVATE -fsanitize=fuzzer)
    target_link_options(fuzz_${t} PRIVATE -fsanitize=fuzzer)
  endif()
endforeach()
