# Cross-build for Windows with MinGW-w64; tests run under Wine
# (docs/PLAN.md section 3, level 1).  Wine is a first check only (WIN-1).
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)
set(CMAKE_FIND_ROOT_PATH /usr/x86_64-w64-mingw32)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_CROSSCOMPILING_EMULATOR wine)
# Static runtime, so the .exe runs under Wine and on a bare Windows.
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static")
# C99 printf (%zu, %lld) rather than the old msvcrt one, which -Wformat
# rejects; the checks print sizes with %zu.
set(CMAKE_C_FLAGS_INIT "-D__USE_MINGW_ANSI_STDIO=1")
