function(download_gtest)
    set(GTEST_DOWNLOAD_DIR ${PROJECT_SOURCE_PATH}/third_party/gtest)
    set(GTEST_URL https://cmc.cloudartifact.szv.dragon.tools.huawei.com/artifactory/opensource_general/googletest/v1.12.1/package/googletest-release-1.12.1.tar.gz)
    execute_process(COMMAND wget -q --no-check-certificate
                    -O "${GTEST_DOWNLOAD_DIR}/googletest.tar.gz"
                    ${GTEST_URL}
                    RESULT_VARIABLE retcode)
    if(NOT retcode EQUAL 0)
        message(FATAL_ERROR "Failed to download gtest, code:${retcode}")
    endif()

    execute_process(COMMAND tar -zxvf "${GTEST_DOWNLOAD_DIR}/googletest.tar.gz"
                    WORKING_DIRECTORY ${GTEST_DOWNLOAD_DIR}
                    RESULT_VARIABLE retcode)
    if(NOT retcode EQUAL 0)
        message(FATAL_ERROR "Failed to extract gtest, code:${retcode}")
    endif()
endfunction()

if(NOT EXISTS ${PROJECT_SOURCE_PATH}/third_party/gtest/googletest.tar.gz)
    download_gtest()
    add_subdirectory(
        ${PROJECT_SOURCE_PATH}/third_party/gtest/googletest-release-1.12.1
        ${PROJECT_SOURCE_PATH}/build/gtest)
endif()

# 对 C 和 C++ 代码均生效
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O0 -g -fprofile-arcs -ftest-coverage")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O0 -g -fprofile-arcs -ftest-coverage")
# 链接选项
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -lgcov")

# 递归查找所有源文件
file(GLOB_RECURSE src
    ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp
    ${PROJECT_SOURCE_PATH}/src/*.c
    ${PROJECT_SOURCE_PATH}/third_party/cjson/cJSON-1.7.18/cJSON.c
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
    ${PROJECT_SOURCE_PATH}/third_party/gtest/usr/local/include/
    ${PROJECT_SOURCE_PATH}/third_party/cjson/cJSON-1.7.18
    ${PROJECT_SOURCE_PATH}/third_party/securec/include/
    ${PROJECT_SOURCE_PATH}/third_party/uthash/uthash-2.3.0/include/
)

add_executable(hlc_test ${src})

target_link_directories(hlc_test PRIVATE
    ${PROJECT_SOURCE_PATH}/third_party/gtest/usr/local/lib64
    ${PROJECT_SOURCE_PATH}/build/my_pkg_root/lib
    ${RACK_MEM_STUB_LIB_PATH}
    ${PROJECT_SOURCE_PATH}/third_party/securec/lib
)

target_link_libraries(hlc_test PRIVATE
    ${COMMON_LIBS}
    gtest
    hlc
    -lsecurec
)

# 增加asan编译选项
if (${USE_ASAN})
    message(STATUS "hlc_test USE_ASAN")
    target_compile_options(hlc_test PUBLIC -g -fsanitize=address -fsanitize=leak -fsanitize=undefined -fno-omit-frame-pointer -fno-common -fsanitize-recover=address)
    target_link_options(hlc_test PUBLIC -g -fsanitize=address -fsanitize=leak -fsanitize=undefined -fno-omit-frame-pointer -fno-common -fsanitize-recover=address)
endif()