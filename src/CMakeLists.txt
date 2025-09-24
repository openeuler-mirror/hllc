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
function(download_uthash)
    set(UTHASH_DOWNLOAD_DIR ${PROJECT_SOURCE_PATH}/third_party/uthash)
    set(UTHASH_URL https://cmc.cloudartifact.szv.dragon.tools.huawei.com/artifactory/opensource_general/uthash/2.3.0/package/uthash-2.3.0.tar.gz)
    execute_process(COMMAND wget -q --no-check-certificate
                    -O "${UTHASH_DOWNLOAD_DIR}/uthash.tar.gz"
                    ${UTHASH_URL}
                    RESULT_VARIABLE retcode)
    if(NOT retcode EQUAL 0)
        message(FATAL_ERROR "Failed to download uthash, code:${retcode}")
    endif()
 
    execute_process(COMMAND tar -zxvf "${UTHASH_DOWNLOAD_DIR}/uthash.tar.gz"
                    WORKING_DIRECTORY ${UTHASH_DOWNLOAD_DIR}
                    RESULT_VARIABLE retcode)
    if(NOT retcode EQUAL 0)
        message(FATAL_ERROR "Failed to extract uthash, code:${retcode}")
    endif()
endfunction()
if(NOT EXISTS ${PROJECT_SOURCE_PATH}/third_party/uthash/uthash.tar.gz)
    download_uthash()
endif()

# 递归查找所有源文件
file(GLOB_RECURSE src
    ${CMAKE_CURRENT_SOURCE_DIR}/*.c
)

file(GLOB_RECURSE third_party
    ${PROJECT_SOURCE_PATH}/third_party/cjson/cJSON-1.7.18/cJSON.c
)

# 递归查找所有头文件
file(GLOB_RECURSE HEADERS
    ${CMAKE_CURRENT_SOURCE_DIR}/*.h
    ${CMAKE_CURRENT_SOURCE_DIR}/*.tmpl
    ${PROJECT_SOURCE_PATH}/include/*.h
    ${RACK_MEM_INCLUDE_PATH}/*.h
    ${PROJECT_SOURCE_PATH}/third_party/securec/include/securec.h
    ${PROJECT_SOURCE_PATH}/third_party/cjson/cJSON-1.7.18/cJSON.h
    ${PROJECT_SOURCE_PATH}/third_party/uthash/uthash-2.3.0/include/*.h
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
add_library(hlc SHARED ${src} ${third_party})

target_link_directories(hlc PRIVATE
    ${RACK_MEM_STUB_LIB_PATH}
    ${PROJECT_SOURCE_PATH}/third_party/securec/lib
)

target_link_libraries(hlc PRIVATE
    ${COMMON_LIBS}
    -ldl
    libsecurec.so
)

option(ENABLE_WARNING "Enable warning" ON)
set(HLC_COMPILE_OPTIONS)
# c 编译选项
list(APPEND C_COMPILE_FLAGS "-std=gnu17")                                 # 要求
list(APPEND HLC_COMPILE_OPTIONS "-Wall")                                            # 要求，检查有用的警告选项集
list(APPEND HLC_COMPILE_OPTIONS "-fstack-protector-all")                            # 要求，打开栈保护选项
list(APPEND HLC_COMPILE_OPTIONS "-fPIE")                                            # 要求，具备PIE的可执行文件，在加载执行时可像共享库一样随机加载
list(APPEND HLC_COMPILE_OPTIONS "-Wl,-z,relro,-z,now,-z,noexecstack")               # 要求，全部重定向只读(GOT表全保护)
list(APPEND HLC_COMPILE_OPTIONS "-fPIC")                                            # 要求，实现动态库随加载
list(APPEND HLC_COMPILE_OPTIONS "-freg-struct-return")                              # 允许通过寄存器返回结构体，优化函数返回
list(APPEND HLC_COMPILE_OPTIONS "-fsigned-char")                                    # 将char类型定义为有符号类型
list(APPEND HLC_COMPILE_OPTIONS "-fno-common")                                      # 要求，未初始化的全局变量放置在目标文件的数据段
list(APPEND HLC_COMPILE_OPTIONS "-fno-strict-aliasing")                             # 建议，当代码中存在较多的不同类型指针互转时，使用"-fno-strict-aliasing"选项关闭严格别名优化
list(APPEND HLC_COMPILE_OPTIONS "-fno-short-enums")                                 # 禁止将枚举类型缩短为较小的整数类型
list(APPEND HLC_COMPILE_OPTIONS "-fno-short-wchar")                                 # 禁止将wchar_t类型缩短为较小的整数类型
list(APPEND HLC_COMPILE_OPTIONS "-fno-toplevel-reorder")                            # 禁止重新排序顶层函数和变量
list(APPEND HLC_COMPILE_OPTIONS "-fno-zero-initialized-in-bss")                     # 禁止将零初始化的数据放入BSS段
list(APPEND HLC_COMPILE_OPTIONS "-fstack-protector-strong")                         # 启用增强的栈保护功能
list(APPEND HLC_COMPILE_OPTIONS "-falign-functions=64")                             # 将函数对齐到64字节边界
if(ENABLE_WARNING)
    list(APPEND HLC_COMPILE_OPTIONS "-Werror")                                    # 要求，把警告当错误处理
    list(APPEND HLC_COMPILE_OPTIONS "-Wextra")                                      # 要求，检查除"-Wall"外附加的选项集
    list(APPEND HLC_COMPILE_OPTIONS "-Wwrite-strings")                              # 要求，用于控制对字符串字面量修改的警告，警告代码中尝试修改常量字符串
    list(APPEND HLC_COMPILE_OPTIONS "-Wcast-qual")                                  # 建议，指针类型强制转换时，避免目标类型丢失类型限定词
    list(APPEND HLC_COMPILE_OPTIONS "-Wcast-align")                                 # 建议，检查指针类型强制转换，避免目标所需的地址对齐字节数增加。
    list(APPEND HLC_COMPILE_OPTIONS "-Wunused-macros")                              # 要求，当定义在主文件中的宏未被使用时给出警告
    list(APPEND HLC_COMPILE_OPTIONS "-Wswitch-default")                             # 要求，确保switch语句有default分支
    list(APPEND HLC_COMPILE_OPTIONS "-Wshift-overflow=2")                           # 要求，警告左移溢出
    list(APPEND HLC_COMPILE_OPTIONS "-Wshadow")                                     # 要求，局部变量覆盖全局变量、函数参数等产生的警告
    # list(APPEND HLC_COMPILE_OPTIONS "-Wredundant-decls")                          # 要求，如果变量、函数等在同一作用域声明了多次，即使这些声明都是有效且相同，在-Wredundant-decls选项下编译告警
    list(APPEND HLC_COMPILE_OPTIONS "-Wmissing-include-dirs")                       # 要求，当用户给定的包含目录不存在时给出警告
    list(APPEND HLC_COMPILE_OPTIONS "-Wlogical-op")                                 # 要求，在表达式中警告逻辑运算符的可疑用法。这包括在可能期望按位运算符的上下文中使用逻辑运算符。此外还警告逻辑运算符的操作数是否相同：
    list(APPEND HLC_COMPILE_OPTIONS "-Wconversion")                               # 建议，避免隐式转换改变数值
    list(APPEND HLC_COMPILE_OPTIONS "-Wvla")                                        # 要求，定义数组时，如果数据长度是变量而非固定值，在-Wvla选项下编译警告
    list(APPEND HLC_COMPILE_OPTIONS "-Wmissing-format-attribute")                   # 要求，警告可能是format属性候选的函数指针
    list(APPEND HLC_COMPILE_OPTIONS "-Wsuggest-attribute=format")                   # 要求，警告可能是format属性候选的函数指针
    list(APPEND HLC_COMPILE_OPTIONS "-Wfloat-equal")                                # 要求，避免浮点数相等比较运算
    list(APPEND HLC_COMPILE_OPTIONS "-Wduplicated-cond")                            # 要求，在if-else-if链中警告重复的条件。
    list(APPEND HLC_COMPILE_OPTIONS "-Wdate-time")                                  # 要求，避免代码使用__DATE__、__TIME__、__TIMESTAMP__，以确保二进制一致性。
    list(APPEND HLC_COMPILE_OPTIONS "-Wdisabled-optimization")                      # 建议，如果优化请求无法生效，则提示告警1
    list(APPEND HLC_COMPILE_OPTIONS "-Wduplicated-branches")                        # 要求，如果if和else有相同的分支，则提示告警。
    list(APPEND HLC_COMPILE_OPTIONS "-Wformat=2")                                   # 要求，检查格式化输入/输出函数的安全
    list(APPEND HLC_COMPILE_OPTIONS "-Wno-format-nonliteral")                                   # 不检查-Wformat-nonliteral
    list(APPEND HLC_COMPILE_OPTIONS "-Wpointer-arith")                              # 要求，对函数类型或者void *类型（GNU C会把这些类型分配长度为1）参与算术运算，则提示告警。在C++里面，算术运算涉及NULL也会产生告警。
    list(APPEND HLC_COMPILE_OPTIONS "-Wtrampolines")                                # 要求，避免内嵌函数生成trampoline
    list(APPEND HLC_COMPILE_OPTIONS "-Winline")                                     # 建议，如果函数声明为内联函数，但是函数无法被内联时，警告
    list(APPEND HLC_COMPILE_OPTIONS "-Wstrict-prototypes")                        # 要求，避免函数在声明或定义中没有指定参数类型
    list(APPEND HLC_COMPILE_OPTIONS "-Wnested-externs")                             # 要求，警告如果在函数中遇到extern声明。
    list(APPEND HLC_COMPILE_OPTIONS "-Wjump-misses-init")                           # 要求，如果goto语句或switch语句在变量的初始化过程中向前跳转，或者在变量初始化后向后跳转到标签，则发出警告
    list(APPEND HLC_COMPILE_OPTIONS "-Wbad-function-cast")                          # 要求，如果调用函数时，将返回值强制转换为不匹配的类型，开启该选项后编译告警1
    list(APPEND HLC_COMPILE_OPTIONS "-Wold-style-definition")                     # 要求，在C语言中，如果函数定义使用老式风格，在-Wold-style-definition选项下编译告警
    list(APPEND HLC_COMPILE_OPTIONS "-Wmissing-prototypes")                       # 建议，如果一个函数没有通过函数原型声明，即使其定义本身是一种声明，编译器也会告警
    list(APPEND HLC_COMPILE_OPTIONS "-Wframe-larger-than=262144")                   # 要求，设置栈框架大小，避免栈溢出
    list(APPEND HLC_COMPILE_OPTIONS "-Wstack-usage=524288")                         # 要求，设置栈大小，避免栈溢出
 
    list(APPEND HLC_COMPILE_OPTIONS "-Wint-to-pointer-cast")                        # 警告整数类型直接转换为指针类型
    list(APPEND HLC_COMPILE_OPTIONS "-Wunused")                                     # 检测未使用的变量、函数、类型
    list(APPEND HLC_COMPILE_OPTIONS "-Wunused-but-set-parameter")                   # 检测在函数参数中被赋值但未使用的参数
    list(APPEND HLC_COMPILE_OPTIONS "-Wunused-but-set-variable")                    # 检测被赋值但未使用的局部变量
    list(APPEND HLC_COMPILE_OPTIONS "-Wunused-function")                            # 检测未使用的函数
    list(APPEND HLC_COMPILE_OPTIONS "-Wunused-label")                               # 检测未使用的标签
    list(APPEND HLC_COMPILE_OPTIONS "-Wunused-local-typedefs")                      # 检测未使用的局部类型定义
    list(APPEND HLC_COMPILE_OPTIONS "-Wunused-variable")                            # 检测未使用的局部变量
    list(APPEND HLC_COMPILE_OPTIONS "-Wunused-const-variable=1")                    # 检测未使用的常量变量
    list(APPEND HLC_COMPILE_OPTIONS "-Wunused-value")                               # 检测未使用的表达式值
    list(APPEND HLC_COMPILE_OPTIONS "-Wformat-security")                            # 检测与格式化字符串相关的安全问题
    list(APPEND HLC_COMPILE_OPTIONS "-Wundef")                                      # 检测未定义的宏
    list(APPEND HLC_COMPILE_OPTIONS "-Wignored-qualifiers")                         # 被忽略的限定符
    list(APPEND HLC_COMPILE_OPTIONS "-Wimplicit-fallthrough=3")                     # 警告switch语句中没有明确的break或return导致的隐式流程
    list(APPEND HLC_COMPILE_OPTIONS "-Wshift-negative-value")                       # 警告在移位操作中使用负数
    list(APPEND HLC_COMPILE_OPTIONS "-Wsign-compare")                               # 警告符号比较
    list(APPEND HLC_COMPILE_OPTIONS "-Wtype-limits")                                # 警告超过类型限制的操作
    list(APPEND HLC_COMPILE_OPTIONS "-Wfloat-conversion")                           # 警告浮点数和整数之间的隐式转换
endif()
 
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    add_definitions(-DDEBUG)
    list(APPEND HLC_COMPILE_OPTIONS "-g")
    list(APPEND HLC_COMPILE_OPTIONS "-ggdb")
else()
    list(APPEND HLC_COMPILE_OPTIONS "-O3")
    list(APPEND HLC_COMPILE_OPTIONS "-s")
endif()
 
string(JOIN ";" HLC_COMPILE_OPTIONS_STRING "${HLC_COMPILE_OPTIONS}")
set_source_files_properties(${src} PROPERTIES COMPILE_OPTIONS "${HLC_COMPILE_OPTIONS_STRING}")

# 增加asan编译选项
if (${USE_ASAN})
    message(STATUS "hlc USE_ASAN")
    target_compile_options(hlc PRIVATE -g -fsanitize=address -fsanitize=leak -fsanitize=undefined -fno-omit-frame-pointer -fno-common -fsanitize-recover=address)
    target_link_options(hlc PRIVATE -g -fsanitize=address -fsanitize=leak -fsanitize=undefined -fno-omit-frame-pointer -fno-common -fsanitize-recover=address)
endif()