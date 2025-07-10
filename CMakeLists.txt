cmake_minimum_required(VERSION 3.16)
project(HydraLightCore)

# 指定 C 标准
set(CMAKE_C_STANDARD 11)

set(PROJECT_SOURCE_PATH ${CMAKE_SOURCE_DIR})
set(EXECUTABLE_OUTPUT_PATH ${CMAKE_BINARY_DIR}/my_pkg_root/bin)
set(LIBRARY_OUTPUT_PATH ${CMAKE_BINARY_DIR}/my_pkg_root/lib)

add_subdirectory(src)
add_subdirectory(util)

if(UT)
    add_subdirectory(test)
endif()