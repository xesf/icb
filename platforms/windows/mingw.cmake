# cmake -DCMAKE_TOOLCHAIN_FILE=platforms/windows/mingw.cmake [-DARCH=i686]:
# Windows with MinGW-w64 from Linux or macOS. The programs need no DLL that
# does not come with Windows.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_TRY_COMPILE_PLATFORM_VARIABLES ARCH)
if(NOT ARCH)
    set(ARCH x86_64)
endif()
set(CMAKE_SYSTEM_PROCESSOR ${ARCH})
set(CMAKE_C_COMPILER ${ARCH}-w64-mingw32-gcc)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static -s")
if(ARCH STREQUAL "i686")
    # As on the other processors: no 80-bit numbers in between.
    set(CMAKE_C_FLAGS_INIT "-msse2 -mfpmath=sse")
endif()
