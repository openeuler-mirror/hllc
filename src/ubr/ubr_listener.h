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

#ifndef UBR_LISTENER_H_
#define UBR_LISTENER_H_

#include <stdint.h>
#include <pthread.h>
#include "common.h"
#include "ubr_trx.h"
#include "shm_def.h"
#include "ubr_msg.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UBR_LISTENER_DATA_LEN sizeof(UbrListenerData)
#define SERVER_LISTENER_NAME_SUFFIX "LISTENER"
/* listenerShm 尾部填充区存放 fork 共享引用计数（语义同 trx 侧 UBR_TRX_FORK_REF_OFFSET，见 ubr_mgr.h
 * UbrTrxForkBumpLiveTcpTrxs 说明）：0=单进程普通 listener；每次成功 fork 0→2、N→N+1；close 时由
 * UbrListenerForkIsLast 原子递减，最后一个持有者才 ShmLocalFree 命名对象，避免先退出的一代销毁仍被
 * 其它代使用的 _LISTENER 对象（对应 keep-mode 重映射 ret=6050 竞态）。 */
#define UBR_LISTENER_FORK_REF_OFFSET (SHM_ALLOC_SIZE - (uint32_t)sizeof(AtomicInt))

typedef struct __attribute__((aligned(64))) TagUbrListenerData {
    char name[SHM_MAX_NAME_BUFF_LEN];
    size_t len; // shm长度
    UbrMsgHdrFlag flag;
    uint32_t connectTimeout; // connect建链超时时间
} UbrListenerData;

typedef struct TagUbrListener {
    SHM listenerShm;
    uint32_t listenerMgrIndex;
    uint32_t readListenCurPos;
    uint32_t epListenerBits;
    /* 与 trx 完全同构：每进程对 fork 共享计数只决策一次（UNDECIDED/DECIDING/NOT_LAST/LAST），
     * 由 UbrListenerForkIsLast 原子发布终态，避免重复 destroy/重试重复递减。 */
    AtomicInt forkCloseState;
    pthread_mutex_t listenerLock;
    uint32_t isListenerLockInited;
} UbrListener;

#define LISTENER_LOCK_OFFSET __builtin_offsetof(UbrListener, listenerLock)

/**
 * @description: 申请Listener的共享内存并完成映射, 并将创建的Listener添加到ubrMgr中
 * @param *listenerName [in] 创建ListenQ的共享内存
 * @return 创建成功返回UbrListener*，创建失败返回NULL
 */
UbrListener *UbrListenerCreate(const char *listenerName, const uint32_t fd);

/**
 * @description: 释放Listener申请的共享内存资源
 * @param *listener [in] 待销毁的listener
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE UbrListenerDestroy(UbrListener *listener);

/**
 * @description: 接收client端建链请求
 * @param *listener [in] 检查该listener上是否有建链请求
 * @param **ubrTrxPtr [out] 建链成功后，用于消息收发的trx
 * @param UbrTrxType [in] 传入trx的type
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE UbrListenerAccept(UbrListener *listener, uint32_t fd, UbrTrx **ubrTrxPtr, const UbrTrxType type);

/**
 * @description: 检查该listener上是否有建链请求
 * @param *listener [in] 待检查的listener
 * @return RETURN_CODE 成功返回0，失败返回对应错误码
 */
RETURN_CODE IsUbrListenerNeedProcess(UbrListener *listener, uint32_t epEvent);


#ifdef __cplusplus
}
#endif
#endif // UBR_LISTENER_H_