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

# 对 C 和 C++ 代码均生效
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O0 -g -fprofile-arcs -ftest-coverage")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O0 -g -fprofile-arcs -ftest-coverage")
# 链接选项
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -lgcov")

# 递归查找所有源文件
file(GLOB_RECURSE src
    ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp
    ${PROJECT_SOURCE_PATH}/src/*.c
    ${PROJECT_SOURCE_PATH}/third_party/cJSON/cJSON.c
)

# 递归查找所有头文件
file(GLOB_RECURSE HEADERS
    ${CMAKE_CURRENT_SOURCE_DIR}/*.h
    ${PROJECT_SOURCE_PATH}/include/*.h
    ${PROJECT_SOURCE_PATH}/src/*.h
    ${PROJECT_SOURCE_PATH}/util/*.h
    ${RACK_MEM_INCLUDE_PATH}/*.h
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
include_directories(${HEADER_DIRS}
    ${PROJECT_SOURCE_PATH}/third_party/googletest/usr/local/include/
    ${PROJECT_SOURCE_PATH}/third_party/cJSON/
    ${PROJECT_SOURCE_PATH}/third_party/securec/include/
    ${PROJECT_SOURCE_PATH}/third_party/secodefuzz/Secodefuzz/
    ${PROJECT_SOURCE_PATH}/third_party/examples/xml-lib/libxml2-2.6.26/include
)

if (NOT DEFINED USE_FUZZ OR NOT USE_FUZZ)
    list(FILTER src EXCLUDE REGEX "dtfuzz/*")
endif()

add_executable(hlc_test ${src})

target_link_directories(hlc_test PRIVATE
    ${PROJECT_SOURCE_PATH}/third_party/googletest/usr/local/lib64
    ${PROJECT_SOURCE_PATH}/build/my_pkg_root/lib
    ${RACK_MEM_STUB_LIB_PATH}
    ${PROJECT_SOURCE_PATH}/third_party/securec/lib
    ${PROJECT_SOURCE_PATH}/third_party/secodefuzz/build/
)

if (${USE_FUZZ})
    target_link_libraries(hlc_test PRIVATE
        libSecodefuzz.a
        libSecodepits.a
        /usr/lib64/libxml2.so.2
    )
    target_compile_options(hlc_test PUBLIC -g -fsanitize=address -fsanitize=leak -fsanitize=undefined -fno-omit-frame-pointer -fno-common -fsanitize-recover=address,all -fsanitize-coverage=trace-pc)
    target_link_options(hlc_test PUBLIC -g -fsanitize=address -fsanitize=leak -fsanitize=undefined -fno-omit-frame-pointer -fno-common -fsanitize-recover=address,all -fsanitize-coverage=trace-pc)
endif()

target_link_libraries(hlc_test PRIVATE
    ${COMMON_LIBS}
    gtest
    hlc
)

# 增加asan编译选项
if (${USE_ASAN})
    message(STATUS "hlc_test USE_ASAN")
    target_compile_options(hlc_test PUBLIC -g -fsanitize=address -fsanitize=leak -fsanitize=undefined -fno-omit-frame-pointer -fno-common -fsanitize-recover=address)
    target_link_options(hlc_test PUBLIC -g -fsanitize=address -fsanitize=leak -fsanitize=undefined -fno-omit-frame-pointer -fno-common -fsanitize-recover=address)
endif()