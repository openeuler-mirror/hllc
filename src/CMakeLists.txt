set(EXECUTABLE_OUTPUT_PATH ${CMAKE_BINARY_DIR}/my_pkg_root/bin)
set(LIBRARY_OUTPUT_PATH ${CMAKE_BINARY_DIR}/my_pkg_root/lib)


file(GLOB src
    ${CMAKE_CURRENT_SOURCE_DIR}/infra/*/*.c
    ${CMAKE_CURRENT_SOURCE_DIR}/mpa/*.c
    ${CMAKE_CURRENT_SOURCE_DIR}/shm/*.c
    ${CMAKE_CURRENT_SOURCE_DIR}/ubr/*.c
)

include_directories(
    ${PROJECT_SOURCE_PATH}/include/
    ${CMAKE_CURRENT_SOURCE_DIR}/infra/cli/
    ${CMAKE_CURRENT_SOURCE_DIR}/infra/common/
    ${CMAKE_CURRENT_SOURCE_DIR}/infra/log/
    ${CMAKE_CURRENT_SOURCE_DIR}/mpa
    ${CMAKE_CURRENT_SOURCE_DIR}/shm
    ${CMAKE_CURRENT_SOURCE_DIR}/ubr
)

# 添加共享库
add_library(hlc SHARED ${src})

add_subdirectory(hlcperf)