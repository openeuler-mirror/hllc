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
set_target_properties(hlc PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${PROJECT_SOURCE_PATH}/output/lib)