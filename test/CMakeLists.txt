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

if(MAKE_GTEST)
    download_gtest()
    add_subdirectory(
        ${PROJECT_SOURCE_PATH}/third_party/gtest/googletest-release-1.12.1
        ${PROJECT_SOURCE_PATH}/build/gtest)
endif()


# 对 C 和 C++ 代码均生效
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fprofile-arcs -ftest-coverage")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fprofile-arcs -ftest-coverage")
# 链接选项
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -lgcov")

file(GLOB src
    ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp
    ${PROJECT_SOURCE_PATH}/src/infra/*/*.c
    ${PROJECT_SOURCE_PATH}/src/mpa/*.c
    ${PROJECT_SOURCE_PATH}/src/shm/*.c
    ${PROJECT_SOURCE_PATH}/src/ubr/*.c
)

include_directories(
    ${PROJECT_SOURCE_PATH}/third_party/gtest/googletest-release-1.12.1/googletest/include/
    ${PROJECT_SOURCE_PATH}/include/
    ${PROJECT_SOURCE_PATH}/src/infra/cli/
    ${PROJECT_SOURCE_PATH}/src/infra/common/
    ${PROJECT_SOURCE_PATH}/src/infra/log/
    ${PROJECT_SOURCE_PATH}/src/mpa
    ${PROJECT_SOURCE_PATH}/src/shm
    ${PROJECT_SOURCE_PATH}/src/ubr
)

add_executable(hlc_test ${src})

target_link_directories(hlc_test PRIVATE
    ${PROJECT_SOURCE_PATH}/build/lib
)

target_link_libraries(hlc_test PRIVATE
    gtest
)
set_target_properties(hlc_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_SOURCE_PATH}/output/bin)