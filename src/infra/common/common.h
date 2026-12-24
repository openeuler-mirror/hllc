/*
 * Copyright (c) 2025-2026 Huawei Technologies Co., Ltd.
 *
 * HLC is licensed under Mulan PSL v2.
 * You can use this software according to the terms and conditions of the Mulan PSL v2.
 * You may obtain a copy of Mulan PSL v2 at:
 *          http://license.coscl.org.cn/MulanPSL2
 * THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
 * EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
 * MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
 * See the Mulan PSL v2 for more details.
 */
#ifndef COMMON_H_
#define COMMON_H_
#include <unistd.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <errno.h>
#include <stdio.h>
#include "securec.h"

#define LIKELY(x) __builtin_expect(!!(x), 1)
#define UNLIKELY(x) __builtin_expect(!!(x), 0)

/* ASan runtime 与 RTLD_DEEPBIND 不兼容，asan 构建下去掉该标志 */
#ifdef USE_ASAN
#define HLC_DLOPEN_DEEPBIND 0
#else
#define HLC_DLOPEN_DEEPBIND RTLD_DEEPBIND
#endif

#ifndef UNREFERENCE_PARAM
#define UNREFERENCE_PARAM(x) ((void)(x))
#endif

#ifdef UT
#define STATIC
#define INLINE
#define HLC_STATISTICS_PATH ROOT_PATH "/hlc/run"
#else
#define STATIC static
#define INLINE inline
#define HLC_STATISTICS_PATH "/opt/hlc/run"
#endif
#define HLC_STATISTICS_MODE 0770

#ifdef __cplusplus
#include <atomic>
using AtomicInt = std::atomic<int>;
using AtomicUint = std::atomic<unsigned int>;
using AtomicBool = std::atomic<bool>;
using AtomicUintFast64 = std::atomic<uint_fast64_t>;
using AtomicUintFast8 = std::atomic<uint_fast8_t>;
#define ATOMIC_INIT(var, value) var.store(value)
#define ATOMIC_STORE(var, value) var.store(value)
#define ATOMIC_LOAD(var) var.load()
#define ATOMIC_ADD(var, value) var.fetch_add(value)
#define ATOMIC_SUB(var, value) var.fetch_sub(value)
#define ATOMIC_COMPARE_EXCHANGE_STRONG(var, expected, desired) var.compare_exchange_strong((expected), (desired))
#else
#include <stdatomic.h>
typedef atomic_int AtomicInt;
typedef atomic_uint AtomicUint;
typedef atomic_bool AtomicBool;
typedef atomic_uint_fast64_t AtomicUintFast64;
typedef atomic_uint_fast8_t AtomicUintFast8;
#define ATOMIC_INIT(var, value) atomic_init(&(var), value)
#define ATOMIC_STORE(var, value) atomic_store(&(var), value)
#define ATOMIC_LOAD(var) atomic_load(&(var))
#define ATOMIC_ADD(var, value) atomic_fetch_add(&(var), value)
#define ATOMIC_SUB(var, value) atomic_fetch_sub(&(var), value)
#define ATOMIC_COMPARE_EXCHANGE_STRONG(var, expected, desired) \
    atomic_compare_exchange_strong(&(var), &(expected), (desired))
#endif
#define ISB() __asm__ __volatile__("isb" ::: "memory")
#define DSB() __asm__ __volatile__("dsb sy" ::: "memory")

#define MAX_NODE_NUM 8
#define IPV4_FIRST_BYTE_OFFSET 24
#define COPY_ALIGNED_DATA_BYTES 64
#define UB_SO_MODE_MAX_SIZE 32
static inline int Copy64Byte(int8_t *dst, const int8_t *src)
{
#ifdef LS64
    asm volatile (
        "mov x12, %0\n"
        "mov x13, %1\n"
        "ldr x4, [x12]\n"
        "ldr x5, [x12, #8]\n"
        "ldr x6, [x12, #16]\n"
        "ldr x7, [x12, #24]\n"
        "ldr x8, [x12, #32]\n"
        "ldr x9, [x12, #40]\n"
        "ldr x10, [x12, #48]\n"
        "ldr x11, [x12, #56]\n"
        "ST64B x4, [x13]\n"
        :
        : "r" (src), "r" (dst)
        : "memory", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13"
    );
    return EOK;
#else
    memcpy(dst, src, COPY_ALIGNED_DATA_BYTES); // 此处不使用安全函数，src与dst地址保证合法，提高性能
    return EOK;
#endif
}

static inline void Copy64ByteLocal3(uint8_t * __restrict dst, const uint8_t * __restrict src)
{
#ifdef LS64
    asm volatile (
        "ptrue p0.b\n"
        "ld1b z0.b, p0/z, [%0]\n"
        "ld1b z1.b, p0/z, [%0, #1, mul vl]\n"
        "st1b z1.b, p0, [%1, #1, mul vl]\n"  // 先写后32Byte
        "dmb ishst\n"
        "st1b z0.b, p0, [%1]\n"              // 再写前32Byte
        :
        : "r" (src), "r" (dst)
        :"p0", "z0", "z1", "memory"
    );
#else
    memcpy(dst, src, COPY_ALIGNED_DATA_BYTES);
#endif
}

static inline void Copy32Byte(int8_t *dst, const int8_t *src)
{
#ifdef LS64
    static int64_t vlen = 32; // 只复制32字节
    asm volatile (
        "mov x6, %2\n"              // vlen = 32 -> x6
        "whilelo p0.b, xzr, x6\n"   // p0 = 0..32 (激活前32字节)
        "ld1b z0.b, p0/z, [%1]\n"   // 从src加载最多32字节到z0
        "st1b z0.b, p0, [%0]\n"     // 将z0的前32字节存储到dst
        :
        : "r" (dst), "r" (src), "r" (vlen)
        : "memory", "x6", "p0", "z0"
    );
#else
    memcpy(dst, src, UB_SO_MODE_MAX_SIZE); // 此处不使用安全函数，src与dst地址保证合法，提高性能
#endif
}


#define SEC_TO_NSEC 1000000000
#define SEC_TO_USEC 1000000
#define MSEC_TO_NSEC 1000000
#define USEC_TO_NSEC 1000
#define MSEC_TO_SEC 1000
#define MAX_IP_PORT_STR_LEN 23
#define DECIMAL_BASE 10
#define MAX_SUPPORTED_IOVEC_LEN 1024
static inline uint64_t GetCurNanoSeconds(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t timestamp = (uint64_t)ts.tv_sec * SEC_TO_NSEC + (uint64_t)ts.tv_nsec;
    return timestamp;
}

// 判断是否已到达超时截止时间(纳秒), endNs为0表示未设置超时(永不超时)
static inline bool SockIsTimeoutExpired(uint64_t endNs)
{
    return endNs != 0 && GetCurNanoSeconds() >= endNs;
}

#define FREE_PTR(ptr) \
    do {              \
        if ((ptr) != NULL) { \
            free(ptr);    \
            (ptr) = NULL; \
        }             \
    } while (0)

typedef enum {
    HLC_OK = 0,
    HLC_ERR = -1,
    HLC_RETRY = -2,
    HLC_REENTRY = -3,
    HLC_ERR_TIMEOUT = -4,
    // SHM模块
    SHM_ERR = -100,
    SHM_ERR_INPUT_INVALID = -101,
    SHM_ERR_EXIST = -102,  // 从-100开始
    SHM_ERR_RESOURCE_ATTACHED = -103,
    SHM_ERR_NOT_FOUND = -104,
    SHM_ERR_UBSM_NET_ERR = -105,
    SHM_RETRY = -106,

    // MPA模块
    MPA_UDP_ERR = -200,
    MPA_UDP_NO_TRX = -201,
    MPA_UDP_STATUS_NOT_JOINED = -202,
    MPA_MUXER_NOT_READY = -203,
    MPA_PORT_FULL = -204,
    MPA_PORT_OUTRANGE = -205,
    MPA_PORT_TAKEN = -206,
    MPA_UDP_STATUS_NOT_CONNECTED = -207,
    MPA_UDP_STATUS_ALREADY_CONNECTED = -208,
    MPA_UDP_OLD_RDLIST = -209,
    MPA_UDP_RDLIST_FULL = -210,
    MPA_UDP_UBR_CONNECT_FAIL = -211,
    MPA_MUXER_DEL_CURNODE = -212,
    // ubr模块
    UBR_ERR_ADDR_IN_USE = -301,
} RETURN_CODE;

#define ALIGN_BYTES 0x40
#define CHECKED_ALIGN_BITS (ALIGN_BYTES - 1)
static inline size_t Aligned64Offset(uint8_t *addr)
{
    return ((ALIGN_BYTES - (((size_t)(addr)) & CHECKED_ALIGN_BITS)) & CHECKED_ALIGN_BITS);
}

#define HLC_STRERROR_BUF_SIZE 256
static inline const char *HlcStrError(int errnum, char *buf, size_t bufLen)
{
    if (buf == NULL || bufLen == 0) {
        return "unknown error";
    }
    buf[0] = '\0';
#ifdef _GNU_SOURCE
    return strerror_r(errnum, buf, bufLen);
#else
    if (strerror_r(errnum, buf, bufLen) != 0) {
        (void)snprintf_s(buf, bufLen, bufLen - 1, "Unknown error %d", errnum);
    }
    return buf;
#endif
}

#define HLC_STRERROR(errnum) HlcStrError((errnum), (char[HLC_STRERROR_BUF_SIZE]){0}, HLC_STRERROR_BUF_SIZE)

#ifdef __cplusplus
extern "C"{
#endif

#define MAX_TIME_STRING_SIZE 32
char* HlcGetTimeStr(char *timeStr, size_t size, const char* format);

RETURN_CODE CheckFn(void *dlhandle, const void *fn, const char *name);

#ifdef __cplusplus
}
#endif
#endif  // COMMON_H_