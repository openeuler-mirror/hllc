# Copyright (c) 2025-2026 Huawei Technologies Co., Ltd.
#
# HLC is licensed under Mulan PSL v2.
# You can use this software according to the terms and conditions of the Mulan PSL v2.
# You may obtain a copy of Mulan PSL v2 at:
#          http://license.coscl.org.cn/MulanPSL2
# THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
# EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
# MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
# See the Mulan PSL v2 for more details.

# 递归查找所有源文件
file(GLOB_RECURSE src
    ${CMAKE_CURRENT_SOURCE_DIR}/*.c
)

# 递归查找所有头文件
file(GLOB_RECURSE HEADERS
    ${PROJECT_SOURCE_PATH}/include/*.h
    ${PROJECT_SOURCE_PATH}/*.h
    ${PROJECT_SOURCE_PATH}/third_party/libboundscheck/include/*.h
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

add_executable(hlcperf ${src})

target_link_directories(hlcperf PRIVATE
    ${PROJECT_SOURCE_PATH}/build/my_pkg_root/lib
)

target_link_libraries(hlcperf PRIVATE 
    hlc
    readline
    securec
)

target_compile_options(hlcperf PRIVATE
    -g
    -ggdb
    -ftrapv
)

target_link_options(hlcperf PRIVATE
    -s
)

# 增加asan编译选项
if (${USE_ASAN})
    message(STATUS "hlcperf USE_ASAN")
    target_compile_options(hlcperf PRIVATE -g -fsanitize=address -fsanitize=leak -fsanitize=undefined -fno-omit-frame-pointer -fno-common)
    target_link_options(hlcperf PRIVATE -g -fsanitize=address -fsanitize=leak -fsanitize=undefined -fno-omit-frame-pointer -fno-common)
endif()
