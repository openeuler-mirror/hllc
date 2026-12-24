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

#ifndef UBR_TRX_H_
#define UBR_TRX_H_

#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <sys/uio.h>
#include "shm_def.h"
#include "common.h"
#include "thread_lock.h"
#include "ubr_msg.h"

#ifdef __cplusplus
extern "C" {
#endif

/* +----------------------------------------------------------------------------+
   │                            UbrTrx Data shm                                 │
   +-------------+-------------+-------------+---------------+------------------+
   │  TxEventQ   │  RxEventQ   │ DataStatusQ │ zero(44Bytes) |     DataQ        │
   +-------------+-------------+-------------+---------------+------------------+ */

/* +----------------------------------------------------------------------------+
   │                            UbrTrx Meta shm                                 │
   +---------------------+----------------------+-------------------------------+
   │   MetaStatusQ       │        zero          |             MetaQ             │
   +---------------------+----------------------+-------------------------------+ */

#define UBR_EVENTQ_LEN sizeof(UbrEventQMsg)
#define UBR_DATASTATUSQ_LEN sizeof(UbrDataStatusQMsg)
#define UBR_METASTATUSQ_LEN sizeof(UbrDataStatusQMsg)

#define TX_EVENTQ_ADDR_OFFSET 0
#define RX_EVENTQ_ADDR_OFFSET UBR_EVENTQ_LEN
#define DATASTATUSQ_ADDR_OFFSET ((UBR_EVENTQ_LEN) << 1)
#define DATAQ_ADDR_OFFSET (DATASTATUSQ_ADDR_OFFSET + UBR_DATASTATUSQ_LEN)

/* fork 共享引用计数槽：本端 Data shm 的 Tx/RxEventQ+DataStatusQ 之后、DataQ（64B 对齐起点）之前
 * 存在一段两端均不读写的填充区 [DATAQ_ADDR_OFFSET, 64)。此处取其中 4 字节对齐位置存放 AtomicInt
 * 计数；父子进程经 fork 继承 + keep-mode 重映射指向同一物理内存，从而共享同一计数。 */
#define UBR_TRX_FORK_REF_OFFSET (((DATAQ_ADDR_OFFSET) + 3U) & ~3U)  // 4字节对齐（实际=28），不越出64B填充区
#define UBR_TRX_FORK_REF_REGION_END 64  // DataQ 对齐起点，即填充区上界

#define METASTATUSQ_ADDR_OFFSET 0
#define METAQ_ADDR_OFFSET (METASTATUSQ_ADDR_OFFSET + UBR_METASTATUSQ_LEN)

#define UBR_META_UPDATE_INTERVAL 128 // 每x次复制写入一次部分完成, 根据测试128性能最佳

#define MB_TO_BYTE (1024 * 1024)
#define MAX_CLOSE_COUNT 2
/* 进程内 fork 共享引用计数决策状态：保证每条 trx 只决策一次，且决策先于异步 unmap。 */
#define UBR_FORK_CLOSE_UNDECIDED 0
#define UBR_FORK_CLOSE_DECIDING 1
#define UBR_FORK_CLOSE_NOT_LAST 2
#define UBR_FORK_CLOSE_LAST 3
#define SHM_ALLOC_SIZE (4 * 1024 * 1024) // 4MB 最小粒度

#define SHM_NAME_PREFIX "HLC"
#define SHM_NAME_PREFIX_LENGTH 4 // "HLC_"
#define SERVER_SHM_NAME_SUFFIX "S"
#define CLIENT_SHM_NAME_SUFFIX "C"

#ifdef UT
#define LOCK_FILE_DIR_PATH ROOT_PATH "/hlc/tmp"
#else
#define LOCK_FILE_DIR_PATH "/opt/hlc/tmp"
#endif
#define LOCK_FILE_DIR_MODE 02775
#define LOCK_FILE_MODE 0664
#define LOCK_FILE_NAME_SUFFIX ".lock"
#define LOCK_FILE_PATH_LEN 128

extern AtomicInt g_ubrAsyncClearNum;    // 用于进程退出时，等待所有socket资源清理定时器执行完成

typedef enum {
    UBR_STATE_NONE,
    UBR_STATE_CONNECTED,
    UBR_STATE_SHUTDOWN,
    UBR_STATE_CLOSING,
    UBR_STATE_CLOSED
} EventQState;

typedef enum {
    UBR_NOT_CLOSE,
    UBR_SEND_SHUTDOWN,
    UBR_SEND_CLOSE,
    UBR_CALL_BACK_CLOSE
} UbrCloseType;

typedef enum {
    UBR_CLOSE_FIRST,
    UBR_CLOSE_SECOND,
    UBR_CLOSE_END
} UbrCloseCount;

typedef enum {
    UDP_TRX,
    UDP_QUICK_TRX,
    TCP_TRX,
    UBR_TRX
} UbrTrxType;

typedef enum {
    UBR_TASK_CONNECT_MAP_FRONT,
    UBR_TASK_CONNECT_MAP_AFTER,
    UBR_TASK_ACCEPT_MAP_FRONT,
    UBR_TASK_ACCEPT_MAP_AFTER,
    UBR_TASK_CLOSE,
    UBR_TASK_STEP_NUM
} UbrTaskStep;

typedef struct TagUbrDataStatusQMsg {
    uint32_t tail;
    uint32_t timeout;
    uint8_t heartBeat;
} UbrDataStatusQMsg;

typedef struct __attribute__((aligned(8))) TagUbrEventQMsg {
    EventQState flag;
} UbrEventQMsg;

typedef struct TagUbrAddrInfo {
    uint8_t *addr;  // shm地址
    size_t len;   // shm长度
} UbrAddrInfo;

typedef struct TagUbrTx {
    UbrAddrInfo remoteDataQ;
    UbrAddrInfo remoteRxEventQ;
    UbrAddrInfo localDataStatusQ;
    UbrAddrInfo localTxEventQ;
    UbrAddrInfo remoteMetaQ;        // Meta共享内存(对端)
    UbrAddrInfo localMetaStatusQ;   // Meta状态队列(本端)
    uint32_t writePos;
    uint32_t metaWritePos;          // Meta写入位置
    uint32_t capacity;
    uint32_t metaCapacity;          // Meta容量
    UbrMsgFormat localMsgSpace;
    uint32_t epLastCap;  // epoll ET模式下指向上一次可写的capacity大小
    uint32_t hbRetryCnt;
    uint8_t hbSeq;       // 心跳发送序号：进程私有的单调递增计数，仅用于盲写对端 heartBeat（只写不读远端），fork 后父子各自递增
    uint8_t hbLastSeen;  // 心跳序号感知：记录上次读到的对端心跳序号，序号变化即视为对端存活。进程私有（fork 后父子各自保留），
                         // 对端以盲写序号感知存活，使完整 fork（父子共享同一连接）下多进程可并行维持心跳而不再争抢读-清标志
    volatile EventQState trxState;  // 异常断链场景下不能访问共享内存（会触发新的故障），使用私有内存作为状态标志
} UbrTx;

typedef struct TagUbrRx {
    UbrAddrInfo localDataQ;
    UbrAddrInfo localRxEventQ;
    UbrAddrInfo remoteDataStatusQ;
    UbrAddrInfo remoteTxEventQ;
    UbrAddrInfo localMetaQ;         // Meta共享内存(本端)
    UbrAddrInfo remoteMetaStatusQ;  // Meta状态队列(对端)
    uint32_t readPos;
    uint32_t metaReadPos;           // Meta读取位置
    uint32_t capacity;
    uint32_t metaCapacity;          // Meta容量
    uint32_t dealMsgNum;
    uint32_t dealMsgMaxCnt;
    uint32_t epEofPos; // 记录对端发送数据的index，epoll et模式使用
    volatile EventQState trxState;   // 异常断链场景下不能访问共享内存（会触发新的故障），使用私有内存作为状态标志
    uint32_t handledChunkCnt;       // 已读取的块数量
    uint32_t chunkMsgPos;           // Chunk内已读偏移
    uint64_t recvEndNs;             // 阻塞收包超时截止时间(纳秒), 0表示无超时, 仅在阻塞接收前由socket层设置
} UbrRx;

typedef struct TagUbrTrx {
    UbrTx ubrTx;
    UbrRx ubrRx;
    uint64_t ubrId;
    uint32_t trxMgrIndex;
    UbrTrxType type;
    SHM localShm;
    SHM remoteShm;
    SHM localMetaShm;   // Meta本端共享内存
    SHM remoteMetaShm;  // Meta对端共享内存
    int timerFd;
    int hbTimerFd;  // 心跳定时器fd
    int clearTimerFd;
    void *callbackArgs;
    AtomicInt closeCnt;
    AtomicInt closeState;
    AtomicInt forkCloseState;
    /* 0=未排清理，1=已排：保证 UbrAsynClearCallback 对同一 trx 只执行一次。
     * 关闭回调与 UbrTrxClose 可能先后都走到 ClearTrxResource，重复排清理会对已释放的
     * trx 槽再执行一次 unmap/Release（UAF / double free）。 */
    AtomicInt clearScheduled;
    /* 生命周期引用计数：>0 表示仍有回调/销毁流程可能访问本 trx，此期间禁止 munmap 本端 shm
     * 以及把槽位回收到管理器。初始为 1（管理器持有），仅在“已停止全部定时器且排空在途回调”
     * 后清零，清零前绝不释放资源。 */
    AtomicInt refCnt;
    /* 1=已进入销毁：拒绝新的回调引用，避免回调在 unmap 之后才开始访问。 */
    AtomicInt destroying;
    /* 被动断链类型（PASSIVE_DISC_TYPE），供异步销毁线程选择 remote shm 的释放方式。 */
    int passiveDiscType;
    uint32_t isLocal;
} UbrTrx;

typedef struct TagFileLock {
    int lockFd;
    char* lockPath;
} FileLock;

typedef struct TagUbrLinkLock {
    int fileLockNum;
    FileLock* fileLock;
} UbrLinkLock;

typedef enum {
    UBR_UB_EVENT,
    UBR_HEARTBEAT,
}PASSIVE_DISC_TYPE;

typedef struct TagListenerMutexNode {
    char mutexName[SHM_MAX_NAME_BUFF_LEN];
    pthread_mutex_t mutex;
    struct TagListenerMutexNode *next;
} ListenerMutexNode;

extern uint32_t g_sleepTime[UBR_TASK_STEP_NUM];

/**
 * @description: 根据listenerName在锁链表获取锁,锁不存在则创建锁并加入链表
 * @param *listenerMutexName [in] 建链时需要映射锁名
 * @return pthread_mutex_t* 成功返回锁，失败返回NULL
 */
pthread_mutex_t *GetListenerMutex(const char *listenerMutexName);
 
/**
 * @description: 从锁链表清理所有锁
 */
void ListenerMutexListFree(void);
void UbrTrxResetLockAfterFork(void);

/**
 * @description: 校验共享内存名格式（HLC_ 前缀 + 字符白名单 + 分隔符数量），
 *               用于阻断对端可控名称造成的命名空间污染/路径拼接风险
 * @param *name [in] 待校验的共享内存名
 * @return RETURN_CODE 合法返回 HLC_OK，否则返回 HLC_ERR
 */
RETURN_CODE CheckShmNameFormat(const char *name);

/**
 * @description: 为trx映射本端共享内存和对端共享内存
 * @param *trx [in/out] 待映射的trx
 * @param *localShm [in] 本端共享内存
 * @param *remoteShm [in] 对端共享内存
 * @return
 */
RETURN_CODE UbrTrxMapShm(UbrTrx *trx, SHM *localShm, SHM *remoteShm);

/**
 * @description: 为trx映射Meta共享内存
 * @param *trx [in/out] 待映射的trx
 * @param *localMetaShm [in] 本端Meta共享内存
 * @param *remoteMetaShm [in] 对端Meta共享内存
 * @return
 */
RETURN_CODE UbrTrxMapMetaShm(UbrTrx *trx, SHM *localMetaShm, SHM *remoteMetaShm);

/**
 * @description: 发起ubr建链，创建用于通信的trx
 * @param *remoteName [in] 映射listener端的共享内存信息
 * @param *localName [in] 创建并映射本端的共享内存
 * @param **ubrTrx [in/out] 建链成功后，用于消息收发的trx
 * @param UbrTrxType [in] 指定建链后trx的type
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE UbrTrxConnect(const char *listenerName, const char *localName, const uint32_t fd, UbrTrx **ubrTrxPtr,
    const UbrTrxType type, uint32_t isLocal);

RETURN_CODE AcquireFileLock(const char* listenerName, int* lockFd, mode_t mode);

void ReleaseFileLock(int lockFd);

/**
 * @description: 发起ubr断链，回收trx的资源
 * @param *trx [in] 待关闭的trx
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE UbrTrxClose(UbrTrx *trx);

/**
 * @description: fork 后父进程对“仅本进程持有”的继承连接做本地清理断链：不向对端写
 *               CLOSING/CLOSED、不做关闭握手、不等对端回收；仅 CAS closeCnt 防重复
 *               关闭后，把本进程 SHM 引用释放（unmap + trx 槽）推迟到异步清理回调执行
 * @param *trx [in] 待本地清理的trx
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE UbrTrxCloseLocal(UbrTrx *trx);

/**
 * @description: 本地发起 close 时的 fork 共享引用递减决策（TCP_TRX / UDP_TRX 参与，与
 *               UbrTrxForkBumpLiveTcpTrxs 的递增对称）。计数语义：
 *               0=单进程普通连接（未 fork）；N(N>=2)=fork 后共享该连接的持有进程数。
 *               - 非 TCP/UDP / 本端shm未映射 / 计数<=0 → 返回 true（视为最后一个持有者，走完整断链
 *                 TCP：UbrTrxClose 与对端握手并写 CLOSED；UDP：UdpClose 完整 teardown，保持改前行为）
 *               - 否则原子递减计数：递减后为 0 → 返回 true（本进程是最后一个持有者，承担完整断链）
 *               - 递减后仍 >0 → 返回 false（仍有进程持有，本进程仅做本地清理 UbrTrxCloseLocal）
 * @param *trx [in] 待 close 的 trx
 * @return bool true=本 close 为最后一个持有者（完整断链），false=仅本地清理
 */
bool UbrTrxForkCloseIsLast(UbrTrx *trx);

RETURN_CODE UbrTrxShutdown(UbrTrx *trx, int how);

RETURN_CODE UbrAddCloseTimer(UbrTrx *trx);

RETURN_CODE UbrAddTimer(UbrTrx *trx);

void *UbrTrxCloseCallback(void *args);

RETURN_CODE UbrAddHBTimer(UbrTrx *trx);

void *UbrTrxHBCallback(void *args);

RETURN_CODE UbrPassiveClearTrx(UbrTrx *trx, int fd, PASSIVE_DISC_TYPE type);

RETURN_CODE UbrAddAsynClearTimer(UbrTrx *trx);

void *UbrAsynClearCallback(void *args);

/* 生命周期引用计数接口：回调在访问 trx 前 TryRefGet，结束时 RefPut；
 * 销毁流程必须确保 refCnt 清零后才能 munmap/回收槽位。 */
void UbrTrxRefGet(UbrTrx *trx);
bool UbrTrxTryRefGet(UbrTrx *trx);
void UbrTrxRefPut(UbrTrx *trx);

/* 停止本 trx 的全部定时器（安全版本，会等待在途回调返回），并把 fd 置 -1。 */
void UbrTrxStopTimers(UbrTrx *trx);

/**
 * @description: 将buf数据写入到tx的remoteDataQ中
 * @param *trx [in] 通信的trx
 * @param *buf [in] 待发送的数据
 * @param bufLen [in] 数据长度
 * @return int 成功返回发送了的字节数，失败返回-1
 */
int UbrTrxSend(UbrTrx *trx, const void *buf, uint32_t bufLen);
int UbrTrxSendInline(UbrTrx *trx, const void *buf, uint32_t bufLen);
int UbrTrxSendMultiBlock(UbrTrx *trx, const void *buf, uint32_t bufLen);

/**
 * @description: 从rx的localDataQ中读取数据到buf中
 * @param *trx [in] 通信的trx
 * @param *buf [in/out] 接收数据的buf
 * @param bufLen [in] buf长度
 * @return int 成功返回发送了的字节数，失败返回-1
 */
int UbrTrxRecv(UbrTrx *trx, void *buf, uint32_t bufLen);

/**
 * @description: BlockMode模式从rx的localDataQ中读取数据到buf中
 * @param *trx [in] 通信的trx
 * @param *buf [in/out] 接收数据的buf
 * @param bufLen [in] buf长度
 * @return int 成功返回发送了的字节数，失败返回-1
 */
int UbrTrxRecvBlockMode(UbrTrx *trx, uint8_t *buf, uint32_t bufLen);
int UbrTrxRecvBlockModeInline(UbrTrx *trx, uint8_t *buf, uint32_t bufLen);
int UbrTrxRecvBlockModeMultiBlock(UbrTrx *trx, uint8_t *buf, uint32_t bufLen);

ssize_t UbrTrxWritev(UbrTrx *trx, const struct iovec *iov, int iovcnt);
ssize_t UbrTrxWritevInline(UbrTrx *trx, const struct iovec *iov, int iovcnt, size_t bufLen);
ssize_t UbrTrxWritevMultiBlock(UbrTrx *trx, const struct iovec *iov, int iovcnt, size_t bufLen);

ssize_t UbrTrxReadv(UbrTrx *trx, const struct iovec *iov, int iovcnt);
ssize_t UbrTrxReadvBlockMode(UbrTrx *trx, const struct iovec *iov, int iovcnt);
ssize_t UbrTrxReadvBlockModeInline(UbrTrx *trx, const struct iovec *iov, int iovcnt);
ssize_t UbrTrxReadvBlockModeMultiBlock(UbrTrx *trx, const struct iovec *iov, int iovcnt);

/**
 * @description: 判断当前trx是否有可读数据
 * @param *trx [in] 通信的trx
 * @param epEvent [in] epoll事件信息
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE IsUbrTrxReadable(UbrTrx *trx, uint32_t epEvent);

/**
 * @description: 判断当前trx是否有空间可写
 * @param *trx [in] 通信的trx
 * @param epEvent [in] epoll事件信息
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE IsUbrTrxWriteable(UbrTrx *trx, uint32_t epEvent);

/**
 * @description: RCU 读侧临界区。数据面（poll/recv）在解引用 UbrTrx 及其 shm 前进入，
 *               退出后该 trx 才允许被 teardown 解映射/回收。热路径仅两次无竞争原子操作。
 */
void UbrRcuReadLock(void);
void UbrRcuReadUnlock(void);
/* fork 后子进程只有 fork 线程存活，父进程遗留的读计数必须清零，否则回收会永久等待。 */
void UbrRcuResetAfterFork(void);
/* 摘链后把数据面仍可能读取的容器（如 UDP component->trxlist）延迟到 RCU grace 结束后再 free。 */
void UbrRcuRetireFree(void *ptr);

RETURN_CODE UbrSetTimeout(UbrTaskStep taskType, int timeout);

static inline void UbrSetSleepTask(UbrTaskStep taskType)
{
    if (taskType >= UBR_TASK_STEP_NUM || taskType < 0) {
        return;
    }
    uint32_t type = (uint32_t)taskType;
    sleep(g_sleepTime[type]);
    return;
}

/**
 * @description: 解映射并释放创建的共享内存
 * @param *trx [in] 通信的trx
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE UbrTrxFreeShm(UbrTrx *trx);

ssize_t UbrTrxSendmsg(UbrTrx *trx, const struct iovec *iov, int iovcnt);
ssize_t UbrTrxRecvmsg(UbrTrx *trx, const struct iovec *iov, int iovcnt);
void PrewriteUbrTx(UbrTx *tx);
void PrewriteUbrRx(UbrRx *rx);
#ifdef __cplusplus
}
#endif
#endif // UBR_TRX_H_