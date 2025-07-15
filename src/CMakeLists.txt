set(COMMON_LIBS -lpthread -lrt)
# 递归查找所有源文件
file(GLOB_RECURSE src
    ${CMAKE_CURRENT_SOURCE_DIR}/*.c
)

# 递归查找所有头文件
file(GLOB_RECURSE HEADERS
    ${CMAKE_CURRENT_SOURCE_DIR}/*.h
    ${PROJECT_SOURCE_PATH}/include/*.h
)

# 提取头文件所在的目录
set(HEADER_DIRS)
foreach(HEADER_FILE ${HEADERS})
    get_filename_component(HEADER_DIR ${HEADER_FILE} DIRECTORY)
    list(APPEND HEADER_DIRS ${HEADER_DIR})
endforeach()

# 去重
list(REMOVE_DUPLICATES HEADER_DIRS)

# 添加头文件路径到 include_directories
include_directories(${HEADER_DIRS})

# 添加共享库
add_library(hlc SHARED ${src})

target_link_libraries(hlc PRIVATE ${COMMON_LIBS})