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

cmake_minimum_required(VERSION 3.16)
project(HydraLightCore)

# 指定 C 标准
set(CMAKE_C_STANDARD 11)

set(PROJECT_SOURCE_PATH ${CMAKE_SOURCE_DIR})
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/my_pkg_root/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/my_pkg_root/lib)
set(CMAKE_INSTALL_PREFIX "/opt/hlc")
set(RACK_MEM_INCLUDE_PATH ${PROJECT_SOURCE_PATH}/third_party/rack_mem)

if (HLC_SKIP_RPATH)
    set(CMAKE_SKIP_RPATH ON)
endif()

set(COMMON_LIBS
    -lsecurec
    -lpthread # pthead
    -lrt # ipc shm
    -lnuma
)
if (UT)
    set(COMMON_LIBS
        ${COMMON_LIBS}
        ubsm_sdk
    )
endif()

if(LS64)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -march=armv8.7-a+sve")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -march=armv8.7-a+sve")
    add_definitions(-DLS64)
endif()

if(LATENCY_DISABLE)
    add_definitions(-DLATENCY_DISABLE)
endif()

if(UT)
    add_definitions(
        -DUT
        -DROOT_PATH="${CMAKE_SOURCE_DIR}"
    )
endif()
add_definitions(-D_GNU_SOURCE)

add_subdirectory(src)
add_subdirectory(util)

if(UT)
    add_subdirectory(${PROJECT_SOURCE_PATH}/third_party/rack_mem) # 编译libubsm_sdk.so
    add_subdirectory(test)
endif()