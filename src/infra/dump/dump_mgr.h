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
 *
 * Description: 数据面报文 dump 落盘模块头文件
 *
 * 设计约束（与主路径性能解耦，详见 hlc_dump_design V1.1）：
 * 1. dump_enable == 0 时，拦截点只读一个原子开关后即返回，不进入副本保存路径；
 * 2. dump_enable == 1 时，主路径最多增加一次尝试获取写入锁和一次 memcpy（跨缓冲区
 *    末端时拆 2 段），不等待锁、不等待缓冲空间、不做文件 I/O；
 * 3. 磁盘 IO 全部在独立的落盘线程中执行，由 Timer 周期唤醒并通知；
 * 4. 落盘文件为 tcpdump 兼容 pcap（LINKTYPE_RAW=101，拦截点合成 IPv4/TCP(UDP) 头、
 *    落盘线程近似打点），TX/RX 通过文件名（tx_<pid>_<seq>.pcap / rx_<pid>_<seq>.pcap）
 *    区分，O_EXCL 排他创建，不覆盖历史文件；
 * 5. TX、RX 各自的待落盘缓冲区容量由编译期宏 DUMP_BUFFER_SIZE_BYTES 确定，修改后需
 *    重新编译；生产端一次尝试自旋锁串行化，消费端（落盘线程）无锁读取；
 * 6. 存储故障（R03）时停止 TX、RX 全局新增诊断记录并告警，不自动恢复；
 * 7. 诊断返回码（DumpRetCode）与业务返回值（RETURN_CODE）相互隔离，不互相传播。
 */
#ifndef DUMP_MGR_H
#define DUMP_MGR_H

#include <stddef.h>
#include <stdbool.h>
#include <stdatomic.h>
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 待落盘缓冲区容量（每方向一个），默认 16 MiB；必须为 2 的幂，范围 [64KiB, 1GiB]（R07） */
#ifndef DUMP_BUFFER_SIZE_BYTES
#define DUMP_BUFFER_SIZE_BYTES ((size_t)16 * 1024 * 1024)
#endif

/* 编译期校验：非法宏值（非 2 的幂或超出范围）直接导致构建失败，不做运行时兜底（R07） */
#if defined(__cplusplus)
static_assert((int)(DUMP_BUFFER_SIZE_BYTES) > 0 && ((DUMP_BUFFER_SIZE_BYTES) & ((DUMP_BUFFER_SIZE_BYTES) - 1)) == 0,
    "DUMP_BUFFER_SIZE_BYTES must be a power of 2");
static_assert((DUMP_BUFFER_SIZE_BYTES) >= (size_t)64 * 1024 && (DUMP_BUFFER_SIZE_BYTES) <= ((size_t)1 << 30),
    "DUMP_BUFFER_SIZE_BYTES must be in [64KiB, 1GiB]");
#else
_Static_assert((DUMP_BUFFER_SIZE_BYTES) != 0 && ((DUMP_BUFFER_SIZE_BYTES) & ((DUMP_BUFFER_SIZE_BYTES) - 1)) == 0,
    "DUMP_BUFFER_SIZE_BYTES must be a power of 2");
_Static_assert((DUMP_BUFFER_SIZE_BYTES) >= (size_t)64 * 1024 && (DUMP_BUFFER_SIZE_BYTES) <= ((size_t)1 << 30),
    "DUMP_BUFFER_SIZE_BYTES must be in [64KiB, 1GiB]");
#endif

typedef enum {
    DUMP_DIRECTION_TX = 0,
    DUMP_DIRECTION_RX,
    DUMP_DIRECTION_NUM
} DumpDirection;

/* 报文四层元信息：拦截点在业务路径从 HLC Socket 缓存（localAddr/remoteAddr）与
 * sendto 目标地址提取，供 DumpPut 合成 IP/TCP(UDP) 头（方案：pcap 格式落盘） */
#define DUMP_PROTO_TCP 6
#define DUMP_PROTO_UDP 17

typedef struct {
    uint8_t  protocol;   /* DUMP_PROTO_TCP / DUMP_PROTO_UDP */
    uint32_t srcIp;      /* 网络字节序 */
    uint32_t dstIp;      /* 网络字节序 */
    uint16_t srcPort;    /* 网络字节序 */
    uint16_t dstPort;    /* 网络字节序 */
} DumpPktMeta;

/* 诊断操作返回码：仅表示诊断操作结果，不向业务返回结果传播（R03/R06） */
typedef enum {
    DUMP_OK = 0,
    DUMP_ERROR = -1
} DumpRetCode;

/* 全局 dump 使能开关，拦截点通过 DumpIsEnabled() 判断，避免直接触碰模块内部状态 */
extern AtomicBool g_dumpEnable;

/* 快速判断 dump 是否开启，仅一次原子读，供数据面热路径使用 */
static inline bool DumpIsEnabled(void)
{
    /* 用 common.h 的跨语言宏：本头文件会被 C++ UT 包含，C11 的 atomic_load_explicit 在 C++ 下不可用 */
    return ATOMIC_LOAD(g_dumpEnable);
}

/**
 * @brief 将一段报文按 pcap 会话格式合成 IP/TCP(UDP) 头后完整保存到指定方向待落盘缓冲区
 * @param dir  方向：DUMP_DIRECTION_TX / DUMP_DIRECTION_RX
 * @param meta 协议与四层元信息（五元组），不可为 NULL
 * @param data 应用层报文数据指针
 * @param len  应用层报文长度
 * @return DUMP_OK 表示本次需要记录的 len 字节已全部复制并发布给后台线程；
 *         DUMP_ERROR 表示未完整保存副本（空间不足、单次 len 大于容量、锁忙、
 *         参数非法或资源未就绪），仅按原因计数，不等待、不重试，不改变原业务结果
 */
DumpRetCode DumpPut(DumpDirection dir, const DumpPktMeta *meta, const void *data, size_t len);

/**
 * @brief 初始化 dump 模块（校验配置、分配缓冲区、创建落盘线程、启动 flush 定时器）
 * @details 诊断配置缺失采用默认值；非法配置或诊断资源准备失败时告警并保持诊断关闭，
 *          返回 DUMP_ERROR，但不阻止 HLC 业务启动；按配置正常关闭时返回 DUMP_OK 且不创建资源
 * @return DUMP_OK 或 DUMP_ERROR
 */
DumpRetCode DumpInit(void);

/**
 * @brief 停止 dump 模块（先置开关为关，再唤醒落盘线程做最终落盘并 join，后释放资源）
 * @return 无返回值
 */
void DumpStop(void);

/**
 * @brief fork 子进程中重置继承自父进程的线程/定时器标识（atfork child handler 调用，轻量）
 */
void DumpNotifyForkChild(void);

/**
 * @brief fork 子进程中重建 dump 落盘线程、ring 状态与文件（与父进程资源隔离）
 */
void DumpReinitAfterFork(void);

#ifdef __cplusplus
}
#endif
#endif // DUMP_MGR_H
