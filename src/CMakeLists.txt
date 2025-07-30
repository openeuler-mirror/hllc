function(download_zlog)
    set(ZLOG_DOWNLOAD_DIR ${PROJECT_SOURCE_PATH}/third_party/zlog)
    set(ZLOG_URL https://cmc.cloudartifact.szv.dragon.tools.huawei.com/artifactory/opensource_general/zlog/1.2.18/package/zlog-1.2.18.tar.gz)
    execute_process(COMMAND wget -q --no-check-certificate
                    -O "${ZLOG_DOWNLOAD_DIR}/zlog.tar.gz"
                    ${ZLOG_URL}
                    RESULT_VARIABLE retcode)
    if(NOT retcode EQUAL 0)
        message(FATAL_ERROR "Failed to download zlog, code:${retcode}")
    endif()

    execute_process(COMMAND tar -zxvf "${ZLOG_DOWNLOAD_DIR}/zlog.tar.gz"
                    WORKING_DIRECTORY ${ZLOG_DOWNLOAD_DIR}
                    RESULT_VARIABLE retcode)
    if(NOT retcode EQUAL 0)
        message(FATAL_ERROR "Failed to extract zlog, code:${retcode}")
    endif()
endfunction()

if(NOT EXISTS ${PROJECT_SOURCE_PATH}/third_party/zlog/zlog.tar.gz)
    download_zlog()
endif()

function(download_securec)
    set(SECUREC_DOWNLOAD_DIR ${PROJECT_SOURCE_PATH}/third_party/)
    set(SECUREC_URL https://codehub-dg-y.huawei.com/hwsecurec_group/huawei_secure_c.git)
    execute_process(COMMAND git clone ${SECUREC_URL} securec
                    WORKING_DIRECTORY ${SECUREC_DOWNLOAD_DIR}
                    RESULT_VARIABLE retcode)
    if(NOT retcode EQUAL 0)
        message(FATAL_ERROR "Failed to download securec, code:${retcode}")
    endif()
endfunction()
 
if(NOT EXISTS ${PROJECT_SOURCE_PATH}/third_party/securec/)
    download_securec()
endif()

function(download_cjson)
    set(CJSON_DOWNLOAD_DIR ${PROJECT_SOURCE_PATH}/third_party/cjson)
    set(CJSON_URL https://cmc.cloudartifact.szv.dragon.tools.huawei.com/artifactory/opensource_general/cJSON/1.7.18/package/cJSON-1.7.18.tar.gz)
    execute_process(COMMAND wget -q --no-check-certificate
                    -O "${CJSON_DOWNLOAD_DIR}/cjson.tar.gz"
                    ${CJSON_URL}
                    RESULT_VARIABLE retcode)
    if(NOT retcode EQUAL 0)
        message(FATAL_ERROR "Failed to download cjson, code:${retcode}")
    endif()
 
    execute_process(COMMAND tar -zxvf "${CJSON_DOWNLOAD_DIR}/cjson.tar.gz"
                    WORKING_DIRECTORY ${CJSON_DOWNLOAD_DIR}
                    RESULT_VARIABLE retcode)
    if(NOT retcode EQUAL 0)
        message(FATAL_ERROR "Failed to extract cjson, code:${retcode}")
    endif()
endfunction()
 
if(NOT EXISTS ${PROJECT_SOURCE_PATH}/third_party/cjson/cjson.tar.gz)
    download_cjson()
endif()

# 递归查找所有源文件
file(GLOB_RECURSE src
    ${CMAKE_CURRENT_SOURCE_DIR}/*.c
    ${PROJECT_SOURCE_PATH}/third_party/cjson/cJSON-1.7.18/cJSON.c
)

# 递归查找所有头文件
file(GLOB_RECURSE HEADERS
    ${CMAKE_CURRENT_SOURCE_DIR}/*.h
    ${PROJECT_SOURCE_PATH}/include/*.h
    ${RACK_MEM_INCLUDE_PATH}/*.h
    ${PROJECT_SOURCE_PATH}/third_party/securec/include/securec.h
    ${PROJECT_SOURCE_PATH}/third_party/cjson/cJSON-1.7.18/cJSON.h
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
    ${PROJECT_SOURCE_PATH}/third_party/zlog/include/
)

# 添加共享库
add_library(hlc SHARED ${src})

target_link_directories(hlc PRIVATE
    ${PROJECT_SOURCE_PATH}/third_party/zlog/lib
    ${RACK_MEM_STUB_LIB_PATH}
    ${PROJECT_SOURCE_PATH}/third_party/securec/lib
)

target_link_libraries(hlc PRIVATE
    ${COMMON_LIBS}
    libzlog.a
    libsecurec.so
)

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    target_compile_options(hlc PRIVATE
        -g
        -ggdb
    )
endif()