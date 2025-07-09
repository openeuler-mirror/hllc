file(GLOB src
    ${CMAKE_CURRENT_SOURCE_DIR}/hlcperf.c
)

include_directories(
    ${PROJECT_SOURCE_PATH}/include/
)

add_executable(hlcperf ${src})

target_link_directories(hlcperf PRIVATE
    ${PROJECT_SOURCE_PATH}/build/lib
)

target_link_libraries(hlcperf PRIVATE hlc)