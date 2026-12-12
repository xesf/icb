cmake_minimum_required(VERSION 3.20)
project(icb C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(icbcore STATIC
    src/core/hash.c
    src/core/clu.c
    src/core/linked.c
)
target_include_directories(icbcore PUBLIC src)

add_executable(icbtool src/tools/icbtool.c)
target_link_libraries(icbtool PRIVATE icbcore)
