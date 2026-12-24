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
 * Description: 数据面报文 dump 落盘模块实现（hlc_dump_design V1.1）
 *
 * 架构：
 * - 每个方向（TX/RX）一个无头字节环（SPSC 语义，即待落盘缓冲区），容量由编译期宏
 *   DUMP_BUFFER_SIZE_BYTES 决定：
 *   * 生产端（业务线程走拦截点调用 DumpPut）一次尝试自旋锁串行化，锁忙返回 DUMP_ERROR
 *     并计数 lock_busy_dropped，不等待（R06）；无竞争时开销约等于一次原子 CAS。
 *   * 消费端（落盘线程）无锁读取，head 由生产端 release 发布、tail 由消费端独占写。
 * - 落盘线程阻塞在 eventfd 上，由 Timer 周期回调唤醒，使用 writev 合并多条PCAP记录；
 *   文件按 dump_max_file_bytes 滚动（以单条记录为粒度，同一记录完整落同一文件）。
 * - 落盘文件为 tcpdump 兼容 pcap（LINKTYPE_RAW=101）：拦截点合成 IPv4/TCP(UDP) 头、
 *   落盘线程近似打点（每个 drain 批次共用一个 clock_gettime 时间戳）；方向由文件名
 *   tx_<pid>_<seq>.pcap / rx_<pid>_<seq>.pcap 区分，O_EXCL 排他创建，遇 EEXIST 递增序号，
 *   不覆盖历史文件（R05）。
 * - 存储故障（打开/滚动/写入不可继续，含零进度）进入全局停采状态并限流告警，不自动恢复
 *   （R03），故障前已进入保存流程的调用允许安全完成。
 * - dump_enable == 0 时，拦截点仅做一次原子读判断即返回，主路径零额外开销。
 */
#include <stdio.h>
#include <pthread.h>
#include <sched.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <stdint.h>
#include <string.h>
#include "securec.h"
#include <sys/syscall.h>
#include <sys/eventfd.h>
#include <sys/uio.h>
#include <arpa/inet.h>
#include <time.h>
#include "common.h"
#include "log.h"
#include "hlc_config.h"
#include "timer_mgr.h"
#include "dump_mgr.h"

#define DUMP_FILE_MIN_MAX       (1 * 1024 * 1024)
/* O_CLOEXEC：避免 dump 文件 fd 被 fork+exec 的子进程继承
 * O_NOFOLLOW：拒绝最终组件为符号链接，防止 dump 目录被污染后写到链接目标 */
#define DUMP_FILE_OPEN_FLAGS    (O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW)
/* dump 文件含原始报文载荷，仅属主可读写，避免同机其它用户读取 */
#define DUMP_FILE_OPEN_MODE     0600
#define DUMP_FILE_FMT           "%s/%s_%d_%05u.pcap"
#define DUMP_FILE_NAME_FMT      "%s_%d_%05u.pcap"
#define DUMP_NAME_TX            "tx"
#define DUMP_NAME_RX            "rx"
/* 候选名连续被占用（EEXIST）的最大重试次数：目录若被攻击者预置同名文件，可预测的
 * pid/seq 会让序号无休止递增。限制重试次数，避免在落盘线程里形成无界循环。 */
#define DUMP_OPEN_EEXIST_MAX_RETRY 64
#define DUMP_THREAD_NAME        "hlc_dump"

/* pcap 会话格式（libpcap 经典版，微秒精度，链路类型 RAW：完整 IPv4 报文） */
#define PCAP_GLOBAL_HDR_LEN     24
#define PCAP_REC_HDR_LEN        16
#define PCAP_MAGIC              0xa1b2c3d4u
#define PCAP_VERSION_MAJOR      2
#define PCAP_VERSION_MINOR      4
#define PCAP_LINKTYPE_RAW       101
#define PCAP_SNAPLEN            ((uint32_t)DUMP_BUFFER_SIZE_BYTES)

/* 后台批量写出参数：一批最多256条，系统iov数量不足时自动缩小批次。 */
#ifndef DUMP_WRITE_BATCH_RECORDS
#define DUMP_WRITE_BATCH_RECORDS 256
#endif
#if DUMP_WRITE_BATCH_RECORDS < 1 || DUMP_WRITE_BATCH_RECORDS > 1024
#error "DUMP_WRITE_BATCH_RECORDS must be in [1, 1024]"
#endif
#define DUMP_WRITE_BATCH_IOVS    (DUMP_WRITE_BATCH_RECORDS * 3)

/* 合成 IPv4/TCP/UDP 头（均按网络字节序） */
#define IP_HDR_LEN              20
#define UDP_HDR_LEN             8
#define TCP_HDR_LEN             20
#define IP_VER_IHL              0x45
#define IP_TTL_DEFAULT          64
#define IP_FRAG_DF              (0x4000)
#define TCP_DATA_OFFSET         (0x50)  /* 数据偏移 5 * 4 = 20 字节 */
#define TCP_FLAG_ACK            (0x10)
#define TCP_FLAG_PSH            (0x08)
#define TCP_FLAG_PSH_ACK        (TCP_FLAG_PSH | TCP_FLAG_ACK)
#define TCP_WINDOW_DEFAULT      65535
#define MAX_IP_HDR_BUF          (4 + IP_HDR_LEN + TCP_HDR_LEN)  /* 长度前缀 + IP + TCP 头 */

typedef struct {
    uint8_t *buf;
    size_t size;
    size_t mask;
    AtomicUintFast64 head;          // 生产端写偏移（单调递增，release 发布）
    AtomicUintFast64 tail;          // 消费端读偏移（单调递增，消费端独占写）
    AtomicUintFast64 dropped;       // 容量不足/单次len超容量 整份丢弃计数
    AtomicUintFast64 lockBusyDropped; // 一次尝试取锁失败丢弃计数（R06）
    pthread_spinlock_t wlock;       // 生产端串行化锁（业务侧仅 trylock 一次）
} DumpRing;

/* 仅由dump线程使用；报文体仍引用待落盘缓冲区，不额外复制整份载荷。 */
typedef struct {
    struct iovec iovs[DUMP_WRITE_BATCH_IOVS];
    uint8_t recHeaders[DUMP_WRITE_BATCH_RECORDS][PCAP_REC_HDR_LEN];
    uint_fast64_t ringEnds[DUMP_WRITE_BATCH_RECORDS];
    size_t fileEnds[DUMP_WRITE_BATCH_RECORDS];
    size_t bytes;
    size_t records;
    int iovCount;
} DumpWriteBatch;

typedef struct {
    AtomicBool running;                 // 原子：DumpInit/DumpStop 的启停状态，停机结束才置 false
    AtomicBool stopping;                // 原子：DumpStop 用 CAS 保证并发调用只有一个进入停机流程
    int eventFd;
    pthread_t thread;
    pid_t threadPid;                    // 落盘线程创建者 PID，用于 fork 后识别继承的线程 ID
    int flushTimerFd;
    uint32_t flushIntervalUs;
    uint64_t maxFileBytes;
    int pid;                            // 本进程 PID（数据dump初始化时获取）
    char path[MAX_FILE_PATH_LEN];
    /* dump 目录 fd：初始化时以 O_DIRECTORY|O_NOFOLLOW 打开并常驻，后续文件一律经
     * openat(dirFd, name) 创建。这样中间目录组件只在初始化时解析一次，且拒绝最终目录
     * 为符号链接；避免每次落盘都按路径重新解析（access 检查与 openat 之间的 TOCTOU）。 */
    int dirFd;
    char activePath[DUMP_DIRECTION_NUM][MAX_FILE_PATH_LEN]; // 当前打开文件的完整路径（故障告警用）
    DumpRing rings[DUMP_DIRECTION_NUM];
    int fileFd[DUMP_DIRECTION_NUM];      // 当前打开的文件 fd
    uint32_t fileSeq[DUMP_DIRECTION_NUM]; // 文件序号（滚动递增，禁止回绕）
    uint64_t fileBytes[DUMP_DIRECTION_NUM]; // 当前文件已写字节数
    AtomicUint stopFlag;
    AtomicUint faulted;                 // R03 全局停采状态（后台线程独占维护并首次告警）
    AtomicUint ipId;                    // 合成 IP 报文 ID（生产端原子自增）
    AtomicUint tcpSeq[DUMP_DIRECTION_NUM]; // 合成 TCP 序号（TX/RX 各自单调，生产端原子自增）
    int writeIovLimit;                  // 初始化时确定，后台只读
} DumpMgr;

static DumpMgr g_dumpMgr;
AtomicBool g_dumpEnable = ATOMIC_VAR_INIT(false);

static ssize_t SysWrite(int fd, const void *buf, size_t count)
{
    return (ssize_t)syscall(SYS_write, fd, buf, count);
}

static ssize_t SysWriteVec(int fd, const struct iovec *iovs, int count)
{
    return (ssize_t)syscall(SYS_writev, fd, iovs, count);
}

/* 在已打开的 dump 目录 fd 下创建文件：只解析文件名，不再解析目录路径，
 * 从而消除 access(path) 与 openat 之间的 TOCTOU，也避免中间目录被替换为符号链接。 */
static int SysOpenAt(int dirFd, const char *name)
{
    return (int)syscall(SYS_openat, dirFd, name, DUMP_FILE_OPEN_FLAGS, DUMP_FILE_OPEN_MODE);
}

static int SysClose(int fd)
{
    return (int)syscall(SYS_close, fd);
}

/* 打开并固定 dump 目录：O_DIRECTORY 保证是目录，O_NOFOLLOW 拒绝最终组件为符号链接，
 * O_CLOEXEC 避免被 fork+exec 的子进程继承。后续文件创建都相对这个 fd 进行。 */
static int SysOpenDir(const char *path)
{
    return (int)syscall(SYS_openat, (int)AT_FDCWD, path,
        O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC, 0);
}

/* 目录可写性检查：直接对已打开的目录 fd 做 faccessat，不再按路径二次解析，
 * 检查对象与后续 openat 使用的目录是同一个 inode。 */
static bool SysDirWritable(int dirFd)
{
    return syscall(SYS_faccessat, dirFd, ".", W_OK, 0) == 0;
}

static uint64_t DumpRingAvail(const DumpRing *ring)
{
    uint_fast64_t head = atomic_load_explicit(&ring->head, memory_order_acquire);
    uint_fast64_t tail = atomic_load_explicit(&ring->tail, memory_order_relaxed);
    return head - tail;
}

static void DumpRingDestroy(DumpRing *ring)
{
    if (ring == NULL) {
        return;
    }
    if (ring->buf != NULL) {
        free(ring->buf);
        ring->buf = NULL;
    }
    ring->size = 0;
    ring->mask = 0;
}

static DumpRetCode DumpRingInit(DumpRing *ring, size_t size)
{
    uint8_t *buf = (uint8_t *)malloc(size);
    if (buf == NULL) {
        HLC_LOG_ERROR("Dump: malloc ring buf(size=%zu) failed.", size);
        return DUMP_ERROR;
    }
    if (memset_s(buf, size, 0, size) != 0) {
        HLC_LOG_ERROR("Dump: clear ring buf(size=%zu) failed.", size);
        free(buf);
        return DUMP_ERROR;
    }
    ring->buf = buf;
    ring->size = size;
    ring->mask = size - 1;
    atomic_init(&ring->head, 0);
    atomic_init(&ring->tail, 0);
    atomic_init(&ring->dropped, 0);
    atomic_init(&ring->lockBusyDropped, 0);
    if (pthread_spin_init(&ring->wlock, PTHREAD_PROCESS_PRIVATE) != 0) {
        HLC_LOG_ERROR("Dump: spin lock init failed.");
        DumpRingDestroy(ring);
        return DUMP_ERROR;
    }
    return DUMP_OK;
}

/* 生产端写环：两段数据（头段[长度前缀+协议头]与载荷段）同时发布进缓冲，一次原子 head 推进；
 * 调用方需持有 wlock；返回是否完整保存 */
static bool DumpRingPutVecLocked(DumpRing *ring, const void *seg0, size_t len0,
    const void *seg1, size_t len1)
{
    uint_fast64_t head = atomic_load_explicit(&ring->head, memory_order_relaxed);
    uint_fast64_t tail = atomic_load_explicit(&ring->tail, memory_order_acquire);
    uint_fast64_t used = head - tail;
    size_t total = len0 + len1;
    /* 先确认已用空间不超容量，再判断 total 是否不超剩余空间，避免 used+total 整数溢出 */
    if (used > ring->size || total > ring->size - (size_t)used) {
        atomic_fetch_add_explicit(&ring->dropped, 1, memory_order_relaxed);
        return false;
    }

    size_t offset = (size_t)(head & ring->mask);
    if (len0 > 0) {
        size_t first = ring->size - offset;
        if (first > len0) {
            first = len0;
        }
        memcpy(ring->buf + offset, seg0, first);
        if (len0 > first) {
            memcpy(ring->buf, (const uint8_t *)seg0 + first, len0 - first);
        }
        offset = (size_t)((head + len0) & ring->mask);
    }
    if (len1 > 0) {
        size_t first = ring->size - offset;
        if (first > len1) {
            first = len1;
        }
        memcpy(ring->buf + offset, seg1, first);
        if (len1 > first) {
            memcpy(ring->buf, (const uint8_t *)seg1 + first, len1 - first);
        }
    }
    atomic_store_explicit(&ring->head, head + total, memory_order_release);
    return true;
}

/* 网络字节序写 2/4 字节（TCP/UDP/IP 头长度、序号字段用） */
static void Wts16(uint8_t *p, uint16_t v)
{
    uint16_t x = htons(v);
    memcpy(p, &x, sizeof(x));
}

static void Wts32(uint8_t *p, uint32_t v)
{
    uint32_t x = htonl(v);
    memcpy(p, &x, sizeof(x));
}

/* 后台 PCAP 文件头专用；业务侧协议头仍使用原 Wts16/Wts32。 */
static void DumpPcapWts16(uint8_t *p, uint16_t v)
{
    uint16_t x = htons(v);
    (void)memcpy_s(p, sizeof(x), &x, sizeof(x));
}

static void DumpPcapWts32(uint8_t *p, uint32_t v)
{
    uint32_t x = htonl(v);
    (void)memcpy_s(p, sizeof(x), &x, sizeof(x));
}

/* RFC 1071 IPv4 头校验和 */
static uint16_t DumpIpChecksum(const uint8_t *data, size_t len)
{
    uint32_t sum = 0;
    size_t headLen = len;
    while (headLen > 1) {
        sum += (uint32_t)((uint16_t)((data[0] << 8) | data[1]));
        data += 2;
        headLen -= 2;
    }
    if (headLen == 1) {
        sum += (uint32_t)((uint16_t)(data[0] << 8));
    }
    while (sum >> 16) {
        sum = (sum & 0xFFFFu) + (sum >> 16);
    }
    return (uint16_t)~sum;
}

/* 组装环内记录体头部：内存布局为 [4B recordLen][IPv4 头][TCP|UDP 头]，返回头部总长度；
 * recordLen = IP头+传输层头+业务载荷 总长（供落盘线程解析记录边界）。
 * srcIp/dstIp/srcPort/dstPort 均为网络字节序，直接搬移；TCP seq/ack 为合成近似值（数据dump用途）。 */
static size_t DumpBuildRecordHead(uint8_t *out, size_t cap, const DumpPktMeta *meta,
    size_t payloadLen, DumpDirection dir)
{
    if (out == NULL || meta == NULL) {
        return 0;
    }
    uint32_t transLen = (meta->protocol == DUMP_PROTO_TCP) ? (uint32_t)TCP_HDR_LEN : (uint32_t)UDP_HDR_LEN;
    if (meta->protocol != DUMP_PROTO_TCP && meta->protocol != DUMP_PROTO_UDP) {
        return 0;
    }
    size_t need = 4 + IP_HDR_LEN + (size_t)transLen;
    if (cap < need) {
        return 0;
    }

    uint32_t recordLen = (uint32_t)(need - 4 + payloadLen);
    memcpy(out, &recordLen, sizeof(recordLen)); /* 本模块自解析，按本机字节序 */
    uint8_t *ip = out + 4;
    ip[0] = IP_VER_IHL;
    ip[1] = 0;
    Wts16(ip + 2, (uint16_t)recordLen);
    Wts16(ip + 4, (uint16_t)atomic_fetch_add_explicit(&g_dumpMgr.ipId, 1, memory_order_relaxed));
    Wts16(ip + 6, IP_FRAG_DF);
    ip[8] = IP_TTL_DEFAULT;
    ip[9] = meta->protocol;
    Wts16(ip + 10, 0);
    memcpy(ip + 12, &meta->srcIp, sizeof(meta->srcIp));
    memcpy(ip + 16, &meta->dstIp, sizeof(meta->dstIp));
    Wts16(ip + 10, DumpIpChecksum(ip, IP_HDR_LEN));

    uint8_t *th = ip + IP_HDR_LEN;
    if (meta->protocol == DUMP_PROTO_UDP) {
        memcpy(th + 0, &meta->srcPort, sizeof(meta->srcPort));
        memcpy(th + 2, &meta->dstPort, sizeof(meta->dstPort));
        Wts16(th + 4, (uint16_t)(UDP_HDR_LEN + payloadLen));
        Wts16(th + 6, 0); /* UDP IPv4 校验和可填 0，表示未计算（合法） */
    } else {
        uint32_t seq = atomic_fetch_add_explicit(&g_dumpMgr.tcpSeq[dir], (unsigned)payloadLen, memory_order_relaxed);
        uint32_t ack = atomic_load_explicit(&g_dumpMgr.tcpSeq[1 - dir], memory_order_relaxed);
        memcpy(th + 0, &meta->srcPort, sizeof(meta->srcPort));
        memcpy(th + 2, &meta->dstPort, sizeof(meta->dstPort));
        Wts32(th + 4, seq);
        Wts32(th + 8, ack);
        th[12] = TCP_DATA_OFFSET;
        th[13] = (dir == DUMP_DIRECTION_TX) ? TCP_FLAG_PSH_ACK : TCP_FLAG_ACK;
        Wts16(th + 14, TCP_WINDOW_DEFAULT);
        Wts16(th + 16, 0); /* TCP 校验和为合成近似，填 0（数据dump用，勿用于完整性判定） */
        Wts16(th + 18, 0);
    }
    return need;
}

DumpRetCode DumpPut(DumpDirection dir, const DumpPktMeta *meta, const void *data, size_t len)
{
    if (UNLIKELY(meta == NULL || data == NULL || dir >= DUMP_DIRECTION_NUM)) {
        return DUMP_ERROR;
    }
    DumpRing *ring = &g_dumpMgr.rings[dir];
    if (UNLIKELY(ring->buf == NULL)) {
        return DUMP_ERROR;
    }
    if (len == 0) {
        return DUMP_OK; // 无需复制的正常空操作
    }
    if (meta->protocol != DUMP_PROTO_TCP && meta->protocol != DUMP_PROTO_UDP) {
        return DUMP_ERROR;
    }
    uint32_t transLen = (meta->protocol == DUMP_PROTO_TCP) ? (uint32_t)TCP_HDR_LEN : (uint32_t)UDP_HDR_LEN;
    size_t headLen = (size_t)(4 + IP_HDR_LEN) + (size_t)transLen;
    size_t total = headLen + len; // 环内一条完整记录（含 4B 长度前缀）
    if (UNLIKELY(total > ring->size)) {
        // 单次大于整个缓冲容量：直接放弃整份副本并计数，不截断、不等待、不越界（R06）
        atomic_fetch_add_explicit(&ring->dropped, 1, memory_order_relaxed);
        return DUMP_ERROR;
    }
    uint8_t head[MAX_IP_HDR_BUF];
    size_t hlen = DumpBuildRecordHead(head, sizeof(head), meta, len, dir);
    if (hlen == 0) {
        return DUMP_ERROR;
    }
    if (pthread_spin_trylock(&ring->wlock) != 0) { // 只尝试一次（R06），EBUSY 表示锁忙
        atomic_fetch_add_explicit(&ring->lockBusyDropped, 1, memory_order_relaxed);
        return DUMP_ERROR;
    }
    /* 持锁复核：上面的 buf 非空判断在锁外，DumpStop 可能已在其后释放并置空缓冲区（#1） */
    if (UNLIKELY(ring->buf == NULL)) {
        (void)pthread_spin_unlock(&ring->wlock);
        return DUMP_ERROR;
    }
    bool ok = DumpRingPutVecLocked(ring, head, hlen, data, len);
    (void)pthread_spin_unlock(&ring->wlock);
    return ok ? DUMP_OK : DUMP_ERROR;
}

/* 写入文件，遇 EINTR 续写；返回是否全部成功，*written 返回已成功写入前缀字节数 */
static bool WriteAll(int fd, const uint8_t *buf, size_t len, size_t *written)
{
    size_t off = 0;
    if (written != NULL) {
        *written = 0;
    }
    while (off < len) {
        ssize_t rc = SysWrite(fd, buf + off, len - off);
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (written != NULL) {
                *written = off;
            }
            HLC_LOG_ERROR("Dump: write to file failed, fd=%d errno=%d.", fd, errno);
            return false;
        }
        if (rc == 0) {
            // 非零长度写入返回零、没有进度：作为写入异常停采，避免无进展循环（R03）
            if (written != NULL) {
                *written = off;
            }
            HLC_LOG_ERROR("Dump: write no progress, fd=%d.", fd);
            return false;
        }
        off += (size_t)rc;
    }
    if (written != NULL) {
        *written = off;
    }
    return true;
}

/* iovs由后台独占，允许原地调整以续写短写；*written为本批已写出的文件字节数。 */
static bool WriteVecAll(int fd, struct iovec *iovs, int count, size_t *written)
{
    size_t total = 0;
    int first = 0;
    *written = 0;
    while (first < count) {
        ssize_t rc = SysWriteVec(fd, iovs + first, count - first);
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            *written = total;
            return false;
        }
        if (rc == 0) {
            errno = EIO; // 非空批次无写入进度，停止采集而非无限重试
            *written = total;
            return false;
        }

        size_t advanced = (size_t)rc;
        total += advanced;
        while (first < count && advanced >= iovs[first].iov_len) {
            advanced -= iovs[first].iov_len;
            first++;
        }
        if (first < count && advanced > 0) {
            iovs[first].iov_base = (uint8_t *)iovs[first].iov_base + advanced;
            iovs[first].iov_len -= advanced;
        }
    }
    *written = total;
    return true;
}

static void DumpCloseFile(DumpMgr *mgr, DumpDirection dir)
{
    if (mgr->fileFd[dir] >= 0) {
        (void)SysClose(mgr->fileFd[dir]);
        mgr->fileFd[dir] = -1;
    }
    mgr->fileBytes[dir] = 0;
}

/* 进入 R03 全局停采：关闭新增数据dump记录入口并仅首次告警（含方向、路径、操作、errno、
 * 确认写入与未写出量）。故障不代表 DumpStop，资源保留至 HLC 停机统一回收。 */
static void DumpEnterFault(DumpMgr *mgr, DumpDirection dir, const char *op, const char *filePath,
    int err, uint64_t confirmed)
{
    atomic_store_explicit(&g_dumpEnable, false, memory_order_relaxed);
    if (atomic_exchange_explicit(&mgr->faulted, 1, memory_order_relaxed) != 0) {
        return; // 已告警过，避免日志刷屏
    }
    const char *name = (dir == DUMP_DIRECTION_TX) ? DUMP_NAME_TX : DUMP_NAME_RX;
    /* tail已按完整记录更新；文件字节含PCAP头，不能从缓冲区字节数中直接扣减。 */
    uint64_t pending = DumpRingAvail(&mgr->rings[dir]);
    if (filePath == NULL) {
        filePath = mgr->path;
    }
    HLC_LOG_ERROR("Dump: storage fault, direction=%s, op=%s, file=%s, errno=%d, "
        "confirmedBytes=%llu, pendingBytes=%llu, diagnosis stopped, collection interrupted.",
        name, op, filePath, err, (unsigned long long)confirmed, (unsigned long long)pending);
}

/* 写 PCAP 全局头（24B），仅在文件创建/滚动打开时写一次；失败按存储故障处理 */
static bool DumpWriteGlobalHeader(DumpMgr *mgr, int fd)
{
    UNREFERENCE_PARAM(mgr);
    uint8_t hdr[PCAP_GLOBAL_HDR_LEN];
    DumpPcapWts32(hdr + 0, PCAP_MAGIC);
    DumpPcapWts16(hdr + 4, PCAP_VERSION_MAJOR);
    DumpPcapWts16(hdr + 6, PCAP_VERSION_MINOR);
    DumpPcapWts32(hdr + 8, 0);                         /* thiszone */
    DumpPcapWts32(hdr + 12, 0);                        /* sigfigs */
    DumpPcapWts32(hdr + 16, PCAP_SNAPLEN);
    DumpPcapWts32(hdr + 20, PCAP_LINKTYPE_RAW);
    if (!WriteAll(fd, hdr, sizeof(hdr), NULL)) {
        HLC_LOG_ERROR("Dump: write pcap global header failed, errno=%d.", errno);
        return false;
    }
    return true;
}

static bool DumpOpenNewFile(DumpMgr *mgr, DumpDirection dir)
{
    const char *name = (dir == DUMP_DIRECTION_TX) ? DUMP_NAME_TX : DUMP_NAME_RX;
    uint32_t eexistRetry = 0;
    for (;;) {
        if (mgr->fileSeq[dir] == UINT32_MAX) {
            // 序号耗尽：禁止回绕复用旧名称，按 R03 停采并告警
            DumpEnterFault(mgr, dir, "file_seq_exhausted", NULL, EEXIST, 0);
            return false;
        }
        char fileName[MAX_FILE_PATH_LEN] = {0};
        char filePath[MAX_FILE_PATH_LEN] = {0};
        if (snprintf(fileName, sizeof(fileName), DUMP_FILE_NAME_FMT, name, mgr->pid, mgr->fileSeq[dir]) < 0 ||
            snprintf(filePath, sizeof(filePath), DUMP_FILE_FMT, mgr->path, name, mgr->pid, mgr->fileSeq[dir]) < 0) {
            HLC_LOG_ERROR("Dump: format dump file path failed, dir=%d.", (int)dir);
            DumpEnterFault(mgr, dir, "format", NULL, EINVAL, 0);
            return false;
        }
        /* 只把文件名交给 openat(dirFd, ...)：目录在初始化时已固定，路径中的中间组件
         * 不再参与解析，攻击者无法通过替换目录/符号链接把文件引到别处。 */
        int fd = SysOpenAt(mgr->dirFd, fileName);
        if (fd >= 0) {
            if (!DumpWriteGlobalHeader(mgr, fd)) {
                (void)SysClose(fd);
                DumpEnterFault(mgr, dir, "global_header", filePath, EIO, 0);
                return false;
            }
            DumpCloseFile(mgr, dir);
            mgr->fileFd[dir] = fd;
            mgr->fileBytes[dir] = PCAP_GLOBAL_HDR_LEN; // 全局头占用计入滚动阈值
            mgr->fileSeq[dir]++;
            (void)strncpy_s(mgr->activePath[dir], sizeof(mgr->activePath[dir]),
                filePath, MAX_FILE_PATH_LEN - 1);
            HLC_LOG_INFO("Dump: open dump file %s, fd=%d.", filePath, fd);
            return true;
        }
        if (errno == EEXIST) {
            // 候选名已被占用：递增序号重选，不覆盖历史文件（R05），属正常命名冲突而非故障。
            // 但 pid/seq 可预测，目录被攻击者预置同名文件时序号会被无界推高，故限制重试次数。
            mgr->fileSeq[dir]++;
            if (++eexistRetry >= DUMP_OPEN_EEXIST_MAX_RETRY) {
                HLC_LOG_ERROR("Dump: too many existing candidate files, dir=%d, retry=%u.",
                    (int)dir, eexistRetry);
                DumpEnterFault(mgr, dir, "open_eexist_churn", filePath, EEXIST, 0);
                return false;
            }
            continue;
        }
        // 其他不可继续的创建错误：按 R03 停采并告警
        DumpEnterFault(mgr, dir, "open", filePath, errno, 0);
        return false;
    }
}

/* 从环上偏移 tail 处读取 4B 长度前缀（可能跨末端） */
static uint32_t DumpRingReadLen(const DumpRing *ring, uint64_t tail)
{
    uint8_t tmp[4];
    for (int i = 0; i < 4; i++) {
        tmp[i] = ring->buf[(size_t)((tail + (uint64_t)i) & ring->mask)];
    }
    uint32_t v = 0;
    if (memcpy_s(&v, sizeof(v), tmp, sizeof(v)) != 0) {
        return 0;
    }
    return v;
}

static uint_fast64_t DumpAppendWriteBatchRecord(DumpRing *ring, DumpWriteBatch *batch,
    uint_fast64_t tail, uint32_t recLen, size_t offset, size_t first, uint32_t tsSec, uint32_t tsUsec)
{
    uint8_t *recHdr = batch->recHeaders[batch->records];
    DumpPcapWts32(recHdr + 0, tsSec);
    DumpPcapWts32(recHdr + 4, tsUsec);
    DumpPcapWts32(recHdr + 8, recLen);
    DumpPcapWts32(recHdr + 12, recLen);
    batch->iovs[batch->iovCount++] = (struct iovec){recHdr, PCAP_REC_HDR_LEN};
    batch->iovs[batch->iovCount++] = (struct iovec){ring->buf + offset, first};
    if (first < recLen) {
        batch->iovs[batch->iovCount++] = (struct iovec){ring->buf, (size_t)recLen - first};
    }

    uint_fast64_t nextTail = tail + (uint_fast64_t)recLen + sizeof(uint32_t);
    batch->bytes += (size_t)PCAP_REC_HDR_LEN + (size_t)recLen;
    batch->ringEnds[batch->records] = nextTail;
    batch->fileEnds[batch->records] = batch->bytes;
    batch->records++;
    return nextTail;
}

/* 组织一批完整PCAP记录；同一批次不会跨文件，长度前缀不进入文件。 */
static bool DumpBuildWriteBatch(DumpMgr *mgr, DumpDirection dir, DumpWriteBatch *batch,
    uint_fast64_t head, uint_fast64_t tail, uint32_t tsSec, uint32_t tsUsec)
{
    DumpRing *ring = &mgr->rings[dir];
    uint_fast64_t readPos = tail;
    batch->bytes = 0;
    batch->records = 0;
    batch->iovCount = 0;

    while (head - readPos >= sizeof(uint32_t) && batch->records < DUMP_WRITE_BATCH_RECORDS) {
        uint32_t recLen = DumpRingReadLen(ring, readPos);
        if (recLen == 0 || recLen > ring->size - sizeof(uint32_t)) {
            if (batch->records > 0) {
                break; // 先写出前面的有效记录，下一批再报告损坏记录
            }
            DumpEnterFault(mgr, dir, "record_len", mgr->activePath[dir], EIO, 0);
            return false;
        }
        uint_fast64_t need = (uint_fast64_t)recLen + sizeof(uint32_t);
        if (head - readPos < need) {
            break;
        }

        size_t offset = (size_t)((readPos + sizeof(uint32_t)) & ring->mask);
        size_t first = ring->size - offset;
        if (first > recLen) {
            first = recLen;
        }
        int neededIovs = (first < recLen) ? 3 : 2; // 记录头＋报文体的一段或两段
        if (batch->iovCount + neededIovs > mgr->writeIovLimit) {
            break;
        }
        if (mgr->fileFd[dir] < 0 && !DumpOpenNewFile(mgr, dir)) {
            return false;
        }

        size_t recBytes = (size_t)PCAP_REC_HDR_LEN + (size_t)recLen;
        uint64_t occupied = mgr->fileBytes[dir] + (uint64_t)batch->bytes;
        bool fits = occupied <= mgr->maxFileBytes &&
            (uint64_t)recBytes <= mgr->maxFileBytes - occupied;
        if (!fits && occupied > PCAP_GLOBAL_HDR_LEN) {
            if (batch->records > 0) {
                break; // 本批先写到当前文件，下一批再滚动
            }
            DumpCloseFile(mgr, dir);
            if (!DumpOpenNewFile(mgr, dir)) {
                return false;
            }
        }
        /* 单条记录大于文件阈值时，允许独占一个超阈值文件，不截断、不拆文件。 */

        readPos = DumpAppendWriteBatchRecord(ring, batch, readPos, recLen, offset, first, tsSec, tsUsec);
    }
    return true;
}

static void DumpDrain(DumpMgr *mgr, DumpWriteBatch *batch)
{
    if (atomic_load_explicit(&mgr->faulted, memory_order_relaxed) != 0) {
        return;
    }
    /* 保持原时间戳策略：本轮TX/RX记录使用同一个后台采样时间。 */
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        ts.tv_sec = 0;
        ts.tv_nsec = 0;
    }
    uint32_t tsSec = (uint32_t)ts.tv_sec;
    uint32_t tsUsec = (uint32_t)(ts.tv_nsec / 1000);

    for (DumpDirection dir = DUMP_DIRECTION_TX; dir < DUMP_DIRECTION_NUM; dir++) {
        if (atomic_load_explicit(&mgr->faulted, memory_order_relaxed) != 0) {
            break;
        }
        DumpRing *ring = &mgr->rings[dir];
        uint_fast64_t head = atomic_load_explicit(&ring->head, memory_order_acquire);
        uint_fast64_t tail = atomic_load_explicit(&ring->tail, memory_order_relaxed);

        while (head - tail >= sizeof(uint32_t)) {
            if (!DumpBuildWriteBatch(mgr, dir, batch, head, tail, tsSec, tsUsec)) {
                return;
            }
            if (batch->records == 0) {
                break;
            }

            size_t confirmed = 0;
            bool ok = WriteVecAll(mgr->fileFd[dir], batch->iovs, batch->iovCount, &confirmed);
            int writeErr = ok ? 0 : errno;

            /* 即使本批后半段失败，前面完整写出的记录也只提交一次，不重放。 */
            size_t completed = 0;
            while (completed < batch->records && batch->fileEnds[completed] <= confirmed) {
                completed++;
            }
            mgr->fileBytes[dir] += (uint64_t)confirmed;
            if (completed > 0) {
                tail = batch->ringEnds[completed - 1];
                atomic_store_explicit(&ring->tail, tail, memory_order_release);
            }
            if (!ok) {
                DumpEnterFault(mgr, dir, "writev", mgr->activePath[dir], writeErr,
                    (uint64_t)confirmed);
                return;
            }
        }
    }
}

static void DumpCloseAllFiles(DumpMgr *mgr)
{
    for (DumpDirection dir = DUMP_DIRECTION_TX; dir < DUMP_DIRECTION_NUM; dir++) {
        DumpCloseFile(mgr, dir);
    }
}

static void *DumpThreadMain(void *args)
{
    UNREFERENCE_PARAM(args);
    DumpMgr *mgr = &g_dumpMgr;
    DumpWriteBatch batch; // 后台线程私有，生命周期覆盖所有writev调用
    for (;;) {
        uint64_t wakeup = 0;
        ssize_t rc = (ssize_t)syscall(SYS_read, mgr->eventFd, &wakeup, sizeof(wakeup));
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            HLC_LOG_ERROR("Dump: eventfd read failed, errno=%d.", errno);
            break;
        }
        if (atomic_load_explicit(&mgr->faulted, memory_order_relaxed) != 0) {
            // 故障态：不自动重试同批数据，仅等待正常停止通知
            if (atomic_load_explicit(&mgr->stopFlag, memory_order_relaxed) != 0) {
                break;
            }
            continue;
        }
        DumpDrain(mgr, &batch);
        if (atomic_load_explicit(&mgr->stopFlag, memory_order_relaxed) != 0) {
            break;
        }
    }
    /* 退出前：未故障时最终尝试写出剩余数据；故障态不再尝试故障数据写出 */
    if (atomic_load_explicit(&mgr->faulted, memory_order_relaxed) == 0) {
        DumpDrain(mgr, &batch);
    }
    DumpCloseAllFiles(mgr);
    return NULL;
}

static void *DumpFlushCallback(void *args)
{
    UNREFERENCE_PARAM(args);
    DumpMgr *mgr = &g_dumpMgr;
    if (atomic_load_explicit(&mgr->faulted, memory_order_relaxed) != 0) {
        return NULL; // 故障停采后不再因积压反复发送写文件通知（R03）
    }
    uint64_t total = 0;
    for (DumpDirection dir = DUMP_DIRECTION_TX; dir < DUMP_DIRECTION_NUM; dir++) {
        total += DumpRingAvail(&mgr->rings[dir]);
    }
    if (total == 0) {
        return NULL;
    }
    uint64_t one = 1;
    (void)SysWrite(mgr->eventFd, &one, sizeof(one));
    return NULL;
}

static void InitDumpCpuSet(cpu_set_t *cpuset)
{
    if (cpuset == NULL) {
        return;
    }
    CPU_ZERO(cpuset);
    if (g_hlcConfig == NULL || g_hlcConfig->dumpCpuCores.arraySize == 0) {
        return;
    }
    for (uint32_t i = 0; i < g_hlcConfig->dumpCpuCores.arraySize; i++) {
        uint32_t core = g_hlcConfig->dumpCpuCores.arrayList.intArray[i];
        if (core >= CPU_SETSIZE) {
            continue; // 配置解析阶段已校验，此处仅防御
        }
        CPU_SET(core, cpuset);
    }
}

/* 失败时撤销已准备的数据dump资源并保持数据dump关闭，不阻止 HLC 业务启动 */
static DumpRetCode DumpInitFail(DumpMgr *mgr)
{
    atomic_store_explicit(&g_dumpEnable, false, memory_order_relaxed);
    if (mgr->eventFd >= 0) {
        (void)SysClose(mgr->eventFd);
        mgr->eventFd = -1;
    }
    if (mgr->dirFd >= 0) {
        (void)SysClose(mgr->dirFd);
        mgr->dirFd = -1;
    }
    DumpRingDestroy(&mgr->rings[DUMP_DIRECTION_TX]);
    DumpRingDestroy(&mgr->rings[DUMP_DIRECTION_RX]);
    atomic_store_explicit(&mgr->running, false, memory_order_release);
    return DUMP_ERROR;
}

/* 校验配置项并把与本次会话相关的参数快照到 g_dumpMgr */
static DumpRetCode CheckDumpConfig(void)
{
    if (strncpy_s(g_dumpMgr.path, sizeof(g_dumpMgr.path), g_hlcConfig->dumpPath,
        MAX_FILE_PATH_LEN - 1) != 0) {
        HLC_LOG_ERROR("Dump: copy dump path failed.");
        return DUMP_ERROR;
    }
    if (g_hlcConfig->dumpFlushIntervalUs == 0) {
        HLC_LOG_ERROR("Dump: flush interval must be positive.");
        return DUMP_ERROR;
    }
    if (g_hlcConfig->dumpMaxFileBytes < DUMP_FILE_MIN_MAX) {
        HLC_LOG_ERROR("Dump: dump_max_file_bytes(%u) less than min %d.",
            g_hlcConfig->dumpMaxFileBytes, DUMP_FILE_MIN_MAX);
        return DUMP_ERROR;
    }
    long iovLimit = sysconf(_SC_IOV_MAX);
    if (iovLimit < 0) {
        iovLimit = 16; // Linux/ POSIX最低保障，查询不可用时保守使用
    }
    if (iovLimit < 3) {
        HLC_LOG_ERROR("Dump: insufficient iov limit %ld.", iovLimit);
        return DUMP_ERROR;
    }
    g_dumpMgr.writeIovLimit = (iovLimit < DUMP_WRITE_BATCH_IOVS) ?
        (int)iovLimit : DUMP_WRITE_BATCH_IOVS;
    g_dumpMgr.flushIntervalUs = g_hlcConfig->dumpFlushIntervalUs;
    g_dumpMgr.maxFileBytes = (uint64_t)g_hlcConfig->dumpMaxFileBytes;
    g_dumpMgr.pid = (int)getpid();
    return DUMP_OK;
}

/* 一次性打开目录并常驻：后续所有文件创建都相对该 fd 进行，路径不再被重复解析，
 * 消除 access(path) 与 openat 之间的 TOCTOU，也拒绝最终组件为符号链接。 */
static DumpRetCode OpenDumpDir(void)
{
    g_dumpMgr.dirFd = SysOpenDir(g_dumpMgr.path);
    if (g_dumpMgr.dirFd < 0) {
        HLC_LOG_ERROR("Dump: open dump path %s failed, errno=%d.", g_dumpMgr.path, errno);
        return DUMP_ERROR;
    }
    if (!SysDirWritable(g_dumpMgr.dirFd)) {
        HLC_LOG_ERROR("Dump: dump path %s not writable, errno=%d.", g_dumpMgr.path, errno);
        (void)SysClose(g_dumpMgr.dirFd);
        g_dumpMgr.dirFd = -1;
        return DUMP_ERROR;
    }
    return DUMP_OK;
}

static DumpRetCode PrepareDumpResources(void)
{
    /* 启用时的资源条件检查与准备：任一失败则撤销此前已准备资源并返回 DUMP_ERROR */
    if (CheckDumpConfig() != DUMP_OK || OpenDumpDir() != DUMP_OK) {
        return DUMP_ERROR;
    }
    if (DumpRingInit(&g_dumpMgr.rings[DUMP_DIRECTION_TX], DUMP_BUFFER_SIZE_BYTES) != DUMP_OK ||
        DumpRingInit(&g_dumpMgr.rings[DUMP_DIRECTION_RX], DUMP_BUFFER_SIZE_BYTES) != DUMP_OK) {
        HLC_LOG_ERROR("Dump: alloc ring buf failed.");
        return DumpInitFail(&g_dumpMgr);
    }
    g_dumpMgr.eventFd = (int)syscall(SYS_eventfd2, 0, EFD_CLOEXEC);
    if (g_dumpMgr.eventFd < 0) {
        HLC_LOG_ERROR("Dump: create eventfd failed, errno=%d.", errno);
        return DumpInitFail(&g_dumpMgr);
    }
    return DUMP_OK;
}

static DumpRetCode StartDumpWorker(void)
{
    pthread_attr_t attr;
    if (pthread_attr_init(&attr) != 0) {
        HLC_LOG_ERROR("Dump: pthread attr init failed.");
        return DumpInitFail(&g_dumpMgr);
    }
    if (g_hlcConfig->dumpCpuCores.arraySize > 0) {
        cpu_set_t cpuset;
        InitDumpCpuSet(&cpuset);
        if (pthread_attr_setaffinity_np(&attr, sizeof(cpu_set_t), &cpuset) != 0) {
            HLC_LOG_ERROR("Dump: pthread attr set affinity failed, errno=%d.", errno);
            (void)pthread_attr_destroy(&attr);
            return DumpInitFail(&g_dumpMgr);
        }
    }
    int rc = pthread_create(&g_dumpMgr.thread, &attr, DumpThreadMain, NULL);
    (void)pthread_attr_destroy(&attr);
    if (rc != 0) {
        HLC_LOG_ERROR("Dump: create dump thread failed, rc=%d.", rc);
        return DumpInitFail(&g_dumpMgr);
    }
    (void)pthread_setname_np(g_dumpMgr.thread, DUMP_THREAD_NAME);
    g_dumpMgr.threadPid = getpid();

    uint64_t flushNs = (uint64_t)g_dumpMgr.flushIntervalUs * USEC_TO_NSEC;
    struct itimerspec flushTimer = {
        .it_interval = {.tv_sec = (time_t)(flushNs / SEC_TO_NSEC), .tv_nsec = (long)(flushNs % SEC_TO_NSEC)},
        .it_value = {.tv_sec = (time_t)(flushNs / SEC_TO_NSEC), .tv_nsec = (long)(flushNs % SEC_TO_NSEC)}
    };
    g_dumpMgr.flushTimerFd = TimerStart(&flushTimer, DumpFlushCallback, NULL, NULL);
    if (g_dumpMgr.flushTimerFd < 0) {
        HLC_LOG_ERROR("Dump: start flush timer failed.");
        atomic_store_explicit(&g_dumpMgr.stopFlag, 1, memory_order_relaxed);
        uint64_t one = 1;
        (void)SysWrite(g_dumpMgr.eventFd, &one, sizeof(one));
        (void)pthread_join(g_dumpMgr.thread, NULL);
        return DumpInitFail(&g_dumpMgr);
    }
    return DUMP_OK;
}

DumpRetCode DumpInit(void)
{
    if (g_hlcConfig == NULL) {
        HLC_LOG_ERROR("Dump init failed, hlc config is not ready.");
        return DUMP_ERROR;
    }
    if (atomic_load_explicit(&g_dumpMgr.running, memory_order_acquire)) {
        HLC_LOG_WARN("Dump has been initialized.");
        return DUMP_OK;
    }
    (void)memset_s(&g_dumpMgr, sizeof(g_dumpMgr), 0, sizeof(g_dumpMgr));
    atomic_init(&g_dumpMgr.running, false);
    atomic_init(&g_dumpMgr.stopping, false);
    g_dumpMgr.eventFd = -1;
    g_dumpMgr.dirFd = -1;
    g_dumpMgr.thread = 0;
    g_dumpMgr.threadPid = 0;
    g_dumpMgr.flushTimerFd = -1;
    for (DumpDirection dir = DUMP_DIRECTION_TX; dir < DUMP_DIRECTION_NUM; dir++) {
        g_dumpMgr.fileFd[dir] = -1;
    }
    /* 合成序号/ID：每次初始化归零，供拦截点原子自增 */
    atomic_init(&g_dumpMgr.ipId, 0);
    atomic_init(&g_dumpMgr.tcpSeq[DUMP_DIRECTION_TX], 0);
    atomic_init(&g_dumpMgr.tcpSeq[DUMP_DIRECTION_RX], 0);
    /* 配置非法（含旧键）：不钳制不替换，告警已由配置解析阶段输出，返回 DUMP_ERROR（R07） */
    if (g_hlcConfig->dumpConfigValid != 1) {
        HLC_LOG_ERROR("Dump disabled, invalid dump config.");
        return DUMP_ERROR;
    }
    if (g_hlcConfig->dumpEnable != 1) { // 按配置正常关闭，不创建数据dump资源
        HLC_LOG_INFO("Dump is disabled by config.");
        return DUMP_OK;
    }

    DumpRetCode ret = PrepareDumpResources();
    if (ret != DUMP_OK) {
        return ret;
    }
    ret = StartDumpWorker();
    if (ret != DUMP_OK) {
        return ret;
    }

    atomic_store_explicit(&g_dumpMgr.running, true, memory_order_release);
    atomic_store_explicit(&g_dumpEnable, true, memory_order_relaxed);
    HLC_LOG_INFO("Dump enabled, pid=%d, path=%s, bufferSize=%zu, flushIntervalUs=%u, "
        "maxFileBytes=%llu, batchRecords=%u, writeIovLimit=%d.",
        g_dumpMgr.pid, g_dumpMgr.path, (size_t)DUMP_BUFFER_SIZE_BYTES, g_dumpMgr.flushIntervalUs,
        (unsigned long long)g_dumpMgr.maxFileBytes, (unsigned)DUMP_WRITE_BATCH_RECORDS,
        g_dumpMgr.writeIovLimit);
    return DUMP_OK;
}

static void DumpLogStopSummary(DumpMgr *mgr)
{
    uint64_t pending = 0;
    for (DumpDirection dir = DUMP_DIRECTION_TX; dir < DUMP_DIRECTION_NUM; dir++) {
        DumpRing *ring = &mgr->rings[dir];
        uint64_t directionPending = DumpRingAvail(ring);
        pending += directionPending;
        HLC_LOG_INFO("Dump summary: direction=%s, dropped=%llu, lockBusyDropped=%llu, "
            "pendingBytes=%llu, faulted=%u.",
            (dir == DUMP_DIRECTION_TX) ? DUMP_NAME_TX : DUMP_NAME_RX,
            (unsigned long long)atomic_load_explicit(&ring->dropped, memory_order_relaxed),
            (unsigned long long)atomic_load_explicit(&ring->lockBusyDropped, memory_order_relaxed),
            (unsigned long long)directionPending,
            (unsigned)atomic_load_explicit(&mgr->faulted, memory_order_relaxed));
    }
    if (atomic_load_explicit(&mgr->faulted, memory_order_relaxed) != 0) {
        HLC_LOG_ERROR("Dump stopped with prior storage fault, pendingBytes=%llu not written.",
            (unsigned long long)pending);
    } else if (pending > 0) {
        HLC_LOG_WARN("Dump stopped with pendingBytes=%llu not written.", (unsigned long long)pending);
    }
}

void DumpStop(void)
{
    DumpMgr *mgr = &g_dumpMgr;
    if (!atomic_load_explicit(&mgr->running, memory_order_acquire)) {
        return;
    }

    /* 只允许一个线程执行停机，资源回收完成后再清除 running。 */
    bool expected = false;
    if (!atomic_compare_exchange_strong_explicit(&mgr->stopping, &expected, true,
        memory_order_acq_rel, memory_order_acquire)) {
        return;
    }

    /* 关闭采集，再唤醒落盘线程执行退出流程。 */
    atomic_store_explicit(&g_dumpEnable, false, memory_order_relaxed);
    atomic_store_explicit(&mgr->stopFlag, 1, memory_order_relaxed);
    if (mgr->eventFd >= 0) {
        uint64_t one = 1;
        (void)SysWrite(mgr->eventFd, &one, sizeof(one));
    }
    /* fork 后子进程只保留调用线程，mgr->thread 仍是父进程的线程 ID，子进程内没有对应线程会
     * 退出并清零，join 会永久等待。仅当线程由当前进程创建时才 join。 */
    if (mgr->thread != 0 && mgr->threadPid == getpid()) {
        (void)pthread_join(mgr->thread, NULL);
    } else if (mgr->thread != 0) {
        HLC_LOG_INFO("Dump: skip joining thread inherited from parent pid=%d, current pid=%d.",
            (int)mgr->threadPid, (int)getpid());
    }
    mgr->thread = 0;
    mgr->threadPid = 0;
    if (mgr->flushTimerFd >= 0) {
        DeleteTimerSafe((uint32_t)mgr->flushTimerFd);
        mgr->flushTimerFd = -1;
    }

    DumpLogStopSummary(mgr);
    if (mgr->eventFd >= 0) {
        (void)SysClose(mgr->eventFd);
        mgr->eventFd = -1;
    }
    /* 落盘线程已退出，此时才可关闭常驻目录 fd */
    if (mgr->dirFd >= 0) {
        (void)SysClose(mgr->dirFd);
        mgr->dirFd = -1;
    }

    /* 等待持锁的生产者完成写入，再持锁销毁环形缓冲区。 */
    for (DumpDirection dir = DUMP_DIRECTION_TX; dir < DUMP_DIRECTION_NUM; dir++) {
        DumpRing *ring = &mgr->rings[dir];
        if (ring->buf == NULL) {
            continue;
        }
        (void)pthread_spin_lock(&ring->wlock);
        DumpRingDestroy(ring);
        (void)pthread_spin_unlock(&ring->wlock);
    }
    atomic_store_explicit(&mgr->running, false, memory_order_release);
    HLC_LOG_INFO("Dump stopped.");
}

/* atfork child handler 中调用：仅重置继承自父进程的线程/定时器标识，不做资源重建。
   fork 后子进程只保留调用线程，父进程的落盘线程已不存在；flush 定时器 fd 将由
   TimerReinitAfterFork 统一回收，这里先清空避免后续误删被复用的 fd 号。 */
void DumpNotifyForkChild(void)
{
    /* dump 未按配置启用（或初始化失败）时没有任何线程/定时器需要处理。 */
    if (!atomic_load_explicit(&g_dumpMgr.running, memory_order_acquire)) {
        return;
    }
    g_dumpMgr.thread = 0;
    g_dumpMgr.threadPid = 0;
    g_dumpMgr.flushTimerFd = -1;
    /* fork 瞬间父进程生产者可能持有 wlock，子进程未重建 dump 时若走到 DumpStop 会自旋死锁，
     * 这里重置为未持有状态（子进程内无并发持有者）。 */
    for (DumpDirection dir = DUMP_DIRECTION_TX; dir < DUMP_DIRECTION_NUM; dir++) {
        if (g_dumpMgr.rings[dir].buf != NULL) {
            (void)pthread_spin_init(&g_dumpMgr.rings[dir].wlock, PTHREAD_PROCESS_PRIVATE);
        }
    }
}

/* 在子进程中重建 dump 落盘线程（fork 后父进程的落盘线程已丢失）。
   必须丢弃父进程遗留的待落盘数据与文件 fd：
   1. 继承的 ring 数据属于父进程，写入子进程文件会重复记录；
   2. 继承的文件 fd 与父进程共享同一打开文件描述（共享文件偏移），继续写会互相覆盖；
   3. 文件名含 PID，更新为子进程 PID 后与父进程文件天然隔离；
   4. 继承的 eventfd/timer fd 只关闭子进程引用，不影响父进程。
   线程/文件均属于进程私有资源，重建不会与父进程冲突。 */
void DumpReinitAfterFork(void)
{
    DumpMgr *mgr = &g_dumpMgr;
    if (!atomic_load_explicit(&mgr->running, memory_order_acquire)) {
        return;
    }

    /* 重建期间先关闭子进程采集入口，避免生产者写入正在重置的 ring。 */
    atomic_store_explicit(&g_dumpEnable, false, memory_order_relaxed);
    atomic_store_explicit(&mgr->stopping, false, memory_order_relaxed);
    atomic_store_explicit(&mgr->stopFlag, 0, memory_order_relaxed);
    atomic_store_explicit(&mgr->faulted, 0, memory_order_relaxed);

    for (DumpDirection dir = DUMP_DIRECTION_TX; dir < DUMP_DIRECTION_NUM; dir++) {
        DumpRing *ring = &mgr->rings[dir];
        /* fork 瞬间父进程其它线程可能持有 wlock，子进程内必须重新初始化。 */
        if (ring->buf != NULL) {
            (void)pthread_spin_init(&ring->wlock, PTHREAD_PROCESS_PRIVATE);
        }
        atomic_store_explicit(&ring->head, 0, memory_order_relaxed);
        atomic_store_explicit(&ring->tail, 0, memory_order_relaxed);
        atomic_store_explicit(&ring->dropped, 0, memory_order_relaxed);
        atomic_store_explicit(&ring->lockBusyDropped, 0, memory_order_relaxed);
        DumpCloseFile(mgr, dir);
        mgr->fileSeq[dir] = 0;
        (void)memset_s(mgr->activePath[dir], sizeof(mgr->activePath[dir]), 0,
            sizeof(mgr->activePath[dir]));
    }
    atomic_store_explicit(&mgr->ipId, 0, memory_order_relaxed);
    atomic_store_explicit(&mgr->tcpSeq[DUMP_DIRECTION_TX], 0, memory_order_relaxed);
    atomic_store_explicit(&mgr->tcpSeq[DUMP_DIRECTION_RX], 0, memory_order_relaxed);

    if (mgr->eventFd >= 0) {
        (void)SysClose(mgr->eventFd);
        mgr->eventFd = -1;
    }
    mgr->eventFd = (int)syscall(SYS_eventfd2, 0, EFD_CLOEXEC);
    if (mgr->eventFd < 0) {
        HLC_LOG_ERROR("Dump: recreate eventfd after fork failed, errno=%d.", errno);
        (void)DumpInitFail(mgr);
        return;
    }

    mgr->thread = 0;
    mgr->threadPid = 0;
    mgr->flushTimerFd = -1; // 继承的 flush 定时器 fd 由 timer 模块重建过程回收
    mgr->pid = (int)getpid();

    if (StartDumpWorker() != DUMP_OK) {
        HLC_LOG_ERROR("Dump: restart worker after fork failed, diagnosis disabled in child.");
        return;
    }
    atomic_store_explicit(&mgr->running, true, memory_order_release);
    atomic_store_explicit(&g_dumpEnable, true, memory_order_relaxed);
    HLC_LOG_INFO("Dump: reinit after fork success, pid=%d, path=%s.", mgr->pid, mgr->path);
}
